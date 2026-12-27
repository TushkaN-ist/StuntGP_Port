#include "source_projected_detail.hpp"
#include "source_pmd_polygon_visibility.hpp"
#include "sgn/source_world_frame_consumers.hpp"
#if defined(__VITA__)
#include "gl/vita_render_statistics.hpp"
#include "vita_gpu_world.hpp"
#endif
#include "sgn/host_presentation.hpp"
#include "sgn/host_profiler.hpp"
#include "sgn/host_wide_race_view.hpp"
#include "source_model_queue_pose.hpp"
#include "sgn/source_world_frame_orchestration.hpp"
#include "sgn/source_world_lighting.hpp"
#include "sgn/race_session.hpp"
#include "sgn/detail/world_polygon_emission.hpp"
#include "sgn/retail_world_model_visibility.hpp"
#include "sgn/source_bank_read_memo.hpp"
#include <bit>
#include <cstring>
#include <limits>
#include <optional>
#include <utility>

#include "sgn/detail/world_vertex_kernels.hpp"
#include "sgn/detail/pass_parallel.hpp"
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
#include "vita_model_rows.hpp"
#include "vita_model_packets.hpp"
#endif
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE && !defined(SGN_WORLD_X87_REFERENCE)
#include "vita_model_lighting.hpp"
#include "vita_model_basis.hpp"
#endif

#ifdef SGN_WORLD_X87_REFERENCE // NEW diagnostic build: original x87 leaves
extern "C" void sgn_source_part_vertex_clipped_429544(const float *, const void *, const float *, void *) noexcept;
extern "C" void sgn_source_part_vertex_inside_429673(const float *, const void *, const float *, void *) noexcept;
extern "C" std::uint32_t sgn_source_model_light_dot(const void *, const void *, std::uint32_t) noexcept;
extern "C" std::uint32_t sgn_source_model_light_ftol(std::uint32_t) noexcept;
extern "C" std::uint32_t sgn_source_model_light_point(const void *, const void *) noexcept;
#endif

extern "C" void sgn_source_model_light_basis_44efd0(float *, const float *, const float *) noexcept;
extern "C" void sgn_source_model_light_camera_42b406(const float *, float *) noexcept;
extern "C" void sgn_source_model_light_position_42b462(const void *, const void *, float *, std::uint32_t *) noexcept;
extern "C" void sgn_source_model_light_record_42b499(void *, void *, const float *, const float *,
                                                     std::uint32_t *) noexcept;
namespace
{
// Per-coordinate lighting leaves: plain C++ by default (detail header),
// original x87 leaves in the SGN_WORLD_X87_REFERENCE diagnostic build.
std::uint32_t light_dot(const void *prepared, const void *normal, std::uint32_t specular) noexcept
{
#ifdef SGN_WORLD_X87_REFERENCE
    return sgn_source_model_light_dot(prepared, normal, specular);
#else
    (void)specular; // operand order of the exact binary32 product X*X' only
    return sgn::retail::detail::world_light_dot(prepared, normal);
#endif
}
std::uint32_t light_ftol(std::uint32_t bits) noexcept
{
#ifdef SGN_WORLD_X87_REFERENCE
    return sgn_source_model_light_ftol(bits);
#else
    return sgn::retail::detail::world_light_ftol(bits);
#endif
}
std::uint32_t light_point(const void *light, const void *vertex) noexcept
{
#ifdef SGN_WORLD_X87_REFERENCE
    return sgn_source_model_light_point(light, vertex);
#else
    return sgn::retail::detail::world_light_point(light, vertex);
#endif
}
} // namespace

namespace sgn::retail
{
namespace
{
using W = std::uint32_t;
W add(W base, std::uint64_t delta)
{
    if (delta > std::numeric_limits<W>::max() - base)
        throw SourceAllocationError(0x42a260, "source offset overflow");
    return base + static_cast<W>(delta);
}
const SourceAllocationRef &null_allocation() noexcept
{
    static const SourceAllocationRef value{};
    return value;
}
struct PreparedModelLight
{
    std::span<std::uint8_t> prepared, record;
    W token;
};
using PreparedModelLights = std::array<PreparedModelLight, 16>;
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE && !defined(SGN_WORLD_X87_REFERENCE)
// 442500 draws the cameras in order with the same outer render counter.
// Only retain immutable relocation admissions and value-keyed diffuse
// samples. Never retain a view, a borrowed pointer, pose or projection.
struct SplitModels
{
    struct Admission
    {
        SourceAllocationRef owner;
        W offset{}, epoch{};
    };
    std::array<Admission, 256> parts{};
    detail::model_lighting::FrameLighting lighting;
    detail::VitaModelBasis basis;
    W counter{}, camera{}, epoch{};

    void begin_view(W frame, W view) noexcept
    {
        if (!epoch || frame != counter || view <= camera)
        {
            if (!++epoch)
            {
                for (auto &entry : parts) entry.epoch = 0;
                basis.reset();
                ++epoch;
            }
            lighting.begin_frame();
        }
        camera = view;
        counter = frame;
    }
};
thread_local SplitModels *split_models{};
struct SplitModelsScope
{
    SplitModels *previous = split_models;
    explicit SplitModelsScope(bool enabled, W frame, W view) noexcept
    {
        split_models = nullptr;
        if (enabled && !previous)
        {
            static thread_local SplitModels models;
            models.begin_view(frame, view);
            split_models = &models;
        }
    }
    ~SplitModelsScope() { split_models = previous; }
};
#endif
// NEW host performance (perf_world R19). One Context is one synchronous
// producer invocation (42AF30/42AF90/42AD30/42ADD0/42A260 or the42B040 prefix).
// Within it nothing allocates or releases bank storage or stores an opaque
// transport word: reached stores are write_known (which only removes opaque
// metadata), raw kernel/light/packet payload stores and token encodes. The
// memos below therefore return exactly what the uncached calls returned; each
// performs the full uncached admission the first time it is reached.
struct Context
{
    const SceneResources &scene;
    const WorldModelDrawState &draws;
    const SourceSpritePacketStorage &sprites;
    std::shared_ptr<RaceSessionPlatform> platform;
    SourceAllocationBank &bank;
    mutable SourceBankReadMemo memo{bank};
    // decode_address(token) memo: tokens are never recycled and the reached
    // allocations are neither released nor reallocated in this invocation.
    mutable std::array<std::pair<W, SourceAddressLocation>, 8> decoded{};
    mutable unsigned decoded_used{}, decoded_next{};
    // Bindings already admitted by transformed()/prepared_bytes(). The frame
    // and light-buffer binding objects are not reassigned in this invocation.
    mutable const SourceWorldBufferBinding *admitted_transformed{};
    mutable const SourceWorldBufferBinding *admitted_prepared{};
    // source_light_record(source_light_pointer_from_token(token)) memo.
    mutable std::array<std::pair<W, std::span<std::uint8_t>>, 16> lights{};
    mutable unsigned lights_used{};
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
    // The chosen lights and destination binding do not change inside one
    // model producer. Cache only the checked locations, never the light
    // values. Each camera, producer and frame starts with no admissions.
    mutable PreparedModelLights selected_lights;
    mutable W selected_lights_admitted{};
#if !defined(SGN_WORLD_X87_REFERENCE)
    SplitModels *const split = split_models;
#endif
#endif
    static SourceAllocationBank &admit(const SceneResources &scene, const WorldModelDrawState &draws,
                                       const SourceSpritePacketStorage &sprites)
    {
        scene.require_owner_thread();
        scene.require_sprite_binding(draws, sprites);
        const auto &binding = sprites.source_descriptor.source_binding();
        if (binding.platform.expired() || !binding.bank)
            throw SourceAllocationError(0x42af30, "expired source scene binding");
        return *binding.bank;
    }
    Context(const SceneResources &s, const WorldModelDrawState &d, const SourceSpritePacketStorage &p)
        : scene(s), draws(d), sprites(p), platform(p.source_descriptor.source_binding().platform.lock()),
          bank(admit(s, d, p))
    {
    }
    Context(const Context &) = delete;
    Context &operator=(const Context &) = delete;
    std::span<std::uint8_t> bytes(const SourceAllocationRef &allocation, W offset, W count) const
    {
        return memo.readable(allocation, offset, count, 0x42a260); //== bank.readable_bytes(...,0x42a260)
    }
    std::span<std::uint8_t> bytes(const SourcePmdLocation &at, W count) const
    {
        return bytes(at.allocation, at.offset, count);
    }
    template <class T> T read_at(const SourceAllocationRef &allocation, W offset) const
    {
        const auto b = bytes(allocation, offset, static_cast<W>(sizeof(T)));
        T v;
        std::memcpy(&v, b.data(), sizeof(T));
        return v;
    }
    template <class T> T read(const SourcePmdLocation &at, W offset = 0) const
    {
        return read_at<T>(at.allocation, add(at.offset, offset));
    }
    template <class T> void write_at(const SourceAllocationRef &allocation, W offset, T v) const
    {
        bank.write_known(allocation, offset, {reinterpret_cast<const std::uint8_t *>(&v), sizeof(T)}, 0x42a260);
    }
    template <class T> void write(const SourcePmdLocation &at, W offset, T v) const
    {
        write_at(at.allocation, add(at.offset, offset), v);
    }
    // == bank.decode_address(token); the reference is valid until the next decode().
    const SourceAddressLocation &decode(W token) const
    {
        for (unsigned i = 0; i < decoded_used; ++i)
            if (decoded[i].first == token)
                return decoded[i].second;
        auto location = bank.decode_address(token);
        auto &entry =
            decoded_used < decoded.size() ? decoded[decoded_used++] : decoded[(decoded_next++) % decoded.size()];
        entry.first = token;
        entry.second = std::move(location);
        return entry.second;
    }
    // == former transformed(): 61C510 capture after one binding admission.
    W transformed_offset(const WorldTransformedVertexCursor &cursor, const SourceAllocationRef *&allocation) const
    {
        const auto &b = cursor.allocation.source_binding();
        if (&b != admitted_transformed)
        {
            if (b.bank != &bank || b.platform.lock() != platform)
                throw SourceAllocationError(0x429520, "foreign source transformed owner");
            admitted_transformed = &b;
        }
        allocation = &b.allocation;
        return add(b.byte_offset, std::uint64_t(cursor.count) * 32);
    }
    // == source_light_record(platform,source_light_pointer_from_token(platform,token)).
    std::span<std::uint8_t> light(W token) const
    {
        for (unsigned i = 0; i < lights_used; ++i)
            if (lights[i].first == token)
                return lights[i].second;
        const auto record = source_light_record(platform, source_light_pointer_from_token(platform, token));
        if (lights_used < lights.size())
            lights[lights_used++] = {token, record};
        return record;
    }
};
// Source PMD fields use normalized file offsets; generated fields use the
// existing allocation token codec. Decode only when the pointer is reached.
// NEW host performance: the PMD allocation identity is borrowed from the
// owning Model (which outlives every Pointer made from it) instead of being
// copied into each pointer value.
struct Pointer
{
    const Context *context{};
    const SourceAllocationRef *relative_file{};
    W raw{}, delta{};
    bool relative() const noexcept
    {
        return relative_file && static_cast<bool>(*relative_file);
    }
    Pointer plus(std::uint64_t n) const
    {
        auto p = *this;
        p.delta = add(p.delta, n);
        return p;
    }
    // Calls f(allocation,offset) with exactly the former location() result.
    template <class F> decltype(auto) at(F &&f) const
    {
        if (relative())
            return raw ? f(*relative_file, add(raw, delta)) : f(null_allocation(), delta);
        const auto &decoded = context->decode(raw);
        return f(decoded.allocation, add(decoded.offset, delta));
    }
    SourcePmdLocation location() const
    {
        return at(
            [](const SourceAllocationRef &allocation, W offset) { return SourcePmdLocation{allocation, offset}; });
    }
    template <class T> T read() const
    {
        if (!relative() && raw == 0x570ad8)
        {
            const auto &normals = context->platform->state().strip.normals;
            if (delta > sizeof(normals) || sizeof(T) > sizeof(normals) - delta)
                throw SourceAllocationError(0x429b70, "static strip normal extent");
            T value;
            std::memcpy(&value, reinterpret_cast<const std::uint8_t *>(normals.data()) + delta, sizeof(T));
            return value;
        }
        // 434090's sole static normal and bounds table are actual mutable owners.
        if (!relative() && raw == 0x4788b0)
        {
            if (delta > sizeof(context->draws.sprite_source.normals) ||
                sizeof(T) > sizeof(context->draws.sprite_source.normals) - delta)
                throw SourceAllocationError(0x429b70, "static sprite normal extent");
            T v;
            std::memcpy(&v, reinterpret_cast<const std::uint8_t *>(context->draws.sprite_source.normals.data()) + delta,
                        sizeof(T));
            return v;
        }
        return at(
            [&](const SourceAllocationRef &allocation, W offset) { return context->read_at<T>(allocation, offset); });
    }
    std::span<std::uint8_t> bytes(W count) const
    { //== context->bytes(location(),count)
        return at(
            [&](const SourceAllocationRef &allocation, W offset) { return context->bytes(allocation, offset, count); });
    }
    template <class T> void write(W offset, T value) const
    { //== context->write(location(),offset,value)
        at([&](const SourceAllocationRef &allocation, W base) {
            context->write_at(allocation, add(base, offset), value);
        });
    }
    W token() const
    {
        return at([&](const SourceAllocationRef &allocation, W offset) {
            return context->bank.encode_address(allocation, offset);
        });
    }
};
// Pointer/extent projection only. Each numeric read checks exactly the reached
// field; neither a PMD snapshot nor a fabricated 80-byte native transform.
struct TransformFields
{
    const Context *context{};
    SourcePmdLocation location;
    std::span<const std::uint8_t> static_owner;
    std::span<const std::uint8_t> bytes(W offset, W size) const
    {
        if (context)
            return context->bytes(location.allocation, add(location.offset, offset), size);
        if (offset > static_owner.size() || size > static_owner.size() - offset)
            throw SourceAllocationError(0x42b2a0, "static transform field extent");
        return static_owner.subspan(offset, size);
    }
    template <class T> T read(W offset) const
    {
        T out;
        const auto b = bytes(offset, static_cast<W>(sizeof(T)));
        std::memcpy(&out, b.data(), sizeof(T));
        return out;
    }
    Vec3 xyz(W offset) const
    {
        return {read<float>(offset), read<float>(offset + 4), read<float>(offset + 8)};
    }
    W tail(unsigned i) const
    {
        return read<W>(0x40u + i * 4u);
    }
};
// Keep the admitted relocation view for this one iteration. Its transform
// pointer is still read only when the flags/visibility branch reaches it.
struct CheckedPart
{
    SourcePmdLocation location;
    std::optional<SourcePmdPartView> pmd;
};
struct Model
{
    const Context &context;
    std::optional<SourcePmdModelView> pmd;
    std::optional<SourcePmdByteView> captured_pmd_descriptor;
    SourcePmdLocation descriptor;
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
    mutable detail::VitaModelRows rows;
#endif
    bool source_strip{};
    // NEW host performance: SourcePmdModelView::check() admits model metadata
    // lifetime and the actual allocation, both invariant in one invocation.
    mutable bool checked{};
    explicit Model(const Context &c) : context(c)
    {
        const auto &b = c.sprites.source_descriptor.source_binding();
        descriptor = {b.allocation, b.byte_offset};
    }
    Model(const Context &c, W token) : context(c), source_strip(true)
    {
        const auto captured = c.bank.decode_address(token);
        descriptor = {captured.allocation, captured.offset};
        // The token is the queue's actual captured descriptor, not current571314
        // or a later registry replacement. Bank generation protects old leases.
    }
    Model(const Context &c, SourcePmdModelView m)
        : context(c), pmd(m), captured_pmd_descriptor(m.descriptor()), descriptor(captured_pmd_descriptor->location())
    {
        (void)c.bank.allocation_size(descriptor.allocation); // actual same-bank identity admission
    }
    Model(const Context &c, const SourceTrackModelPointer &captured)
        : context(c), pmd(captured.source_model_owner()), captured_pmd_descriptor(captured.source_descriptor()),
          descriptor(captured_pmd_descriptor->location())
    {
        (void)c.bank.allocation_size(descriptor.allocation);
    }
    void check() const
    {
        if (pmd && !checked)
        {
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
            // allocation() includes the same file lifetime/extent check as
            // check(). All relative record reads below belong to this model.
            if (pmd->allocation() == descriptor.allocation)
                rows.file = context.memo.whole(descriptor.allocation);
#else
            pmd->check();
#endif
            checked = true;
        }
    }
    // Called with this model's descriptor or a part returned by part().
    // Generated and provenance-bearing records retain their field reader.
    template <class T> T field(const SourcePmdLocation &record, W offset = 0) const
    {
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
        T value;
        if (rows.field(record.offset, offset, value))
            return value;
#endif
        return context.read<T>(record, offset);
    }
    template <class T> T read(W field) const
    {
        check();
        return this->field<T>(descriptor, field);
    }
    template <class T> void write(W field, T v) const
    {
        check();
        context.write(descriptor, field, v);
    }
    Pointer pointer(W raw) const
    {
        return {&context, pmd ? &descriptor.allocation : nullptr, raw, 0};
    }
    Pointer field_pointer(W field) const
    {
        return pointer(read<W>(field));
    }
    CheckedPart part(Pointer captured) const
    {
        check();
        const auto at = captured.location();
        if (pmd)
        {
            if (at.allocation != descriptor.allocation)
                throw SourceAllocationError(0x42a280, "foreign PMD part");
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE && !defined(SGN_WORLD_X87_REFERENCE)
            if (auto *frame = context.split; frame && !rows.file.empty())
            {
                // relocated_parts is populated once by 42ECA0. check() has
                // already admitted the current owner. Check exact bank,
                // generation and offset even on a hit. Part bytes, flags and
                // the transform pointer are still read live on every view.
                const W hash = W(reinterpret_cast<std::uintptr_t>(rows.file.data())) * 2654435761u;
                auto &slot = frame->parts[((hash >> 24) + (at.offset >> 6)) & 255u];
                if (slot.epoch == frame->epoch && slot.offset == at.offset && slot.owner == at.allocation)
                    return {at, std::nullopt};
                auto admitted = pmd->captured_base_part_42b055(at.offset);
                slot = {at.allocation, at.offset, frame->epoch};
                return {at, std::move(admitted)};
            }
#endif
            return {at, pmd->captured_base_part_42b055(at.offset)};
        }
        else if (source_strip)
        {
            (void)context.bytes(at, 64); // actual bank part; never a native strip span
        }
        else
        {
            const auto &b = context.sprites.source_part.source_binding();
            if (at.allocation != b.allocation || at.offset != b.byte_offset)
                throw SourceAllocationError(0x42a280, "generated sprite part leaves its actual single allocation");
            (void)context.bytes(at, 64);
        }
        return {at, std::nullopt};
    }
    TransformFields transform(const CheckedPart &checked_part) const
    {
        check();
        if (pmd)
        {
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
            const auto payload = rows.transform(checked_part.location.offset);
            if (!payload.empty())
                return {nullptr, {}, payload};
            if (!checked_part.pmd)
                return {&context, pmd->captured_base_part_42b055(checked_part.location.offset).transform().location(), {}};
#endif
            return {&context, checked_part.pmd->transform().location(), {}};
        }
        const auto &part = checked_part.location;
        if (source_strip)
        {
            if (context.read<W>(part, 8) != 0x474820)
                throw SourceAllocationError(0x42b2a0, "unbound source strip transform");
            return {nullptr,
                    {},
                    {reinterpret_cast<const std::uint8_t *>(&context.platform->state().strip.part_transform), 80}};
        }
        if (context.read<W>(part, 8) != 0x4788c0)
            throw SourceAllocationError(0x42b2a0, "unbound generated part transform");
        return {nullptr, {}, {reinterpret_cast<const std::uint8_t *>(&context.draws.sprite_part_transform), 80}};
    }
    const ModelTransform &outer() const
    {
        return resolve_source_draw_pose(context.draws, read<W>(0xc));
    }
    W selected() const
    {
        const W selector = read<W>(0x5c);
        if (selector >= 4)
            throw SourceAllocationError(0x42a26e, "source descriptor selector outside four slots");
        return read<W>(0x48 + selector * 4);
    }
};
CameraVector vector(Vec3 v)
{
    return {v.x, v.y, v.z, 0};
}
// Between local-camera and model-view preparation the only writes are to
// local_camera and normalized_camera, neither of which owns PMD or pose data.
// The bounds-only path below has no such predecessor and resolves its own inputs.
struct LocalCameraInputs
{
    const ModelTransform &outer;
    TransformFields transform;
    Vec3 position, pivot;
    W count;
};
LocalCameraInputs local_camera(const Model &model, const CheckedPart &checked, const CameraState &camera,
                               const ViewMatrixArena &arena, const CameraMatrix &identity,
                               WorldModelViewScratch &scratch)
{
    const auto reference = model.read<W>(0xc);
    const auto count = model.read<W>(0x24);
    const auto &outer = resolve_source_draw_pose(model.context.draws, reference);
    const auto &inverse_outer = resolve_model_matrix(arena, identity, outer.tail[2]);
    const auto transform = model.transform(checked);
    const auto position = transform.xyz(0);
    Vec3 pivot{};
    const CameraMatrix *inverse_part = nullptr;
    if (count > 1)
    {
        const auto &part = checked.location;
        pivot = {model.field<float>(part, 0x10), model.field<float>(part, 0x14),
                 model.field<float>(part, 0x18)};
        inverse_part = &resolve_model_matrix(arena, identity, transform.tail(1));
    }
    world_model_local_camera(scratch.local_camera, scratch.normalized_camera,
                             {camera.position.x, camera.position.y, camera.position.z}, outer.position, inverse_outer,
                             position, pivot, inverse_part, count);
    return {outer, transform, position, pivot, count};
}
void model_view(const Model &model, const CheckedPart *checked, const CameraState &camera,
                const ViewMatrixArena &arena, const CameraMatrix &identity, CameraMatrix &destination,
                const LocalCameraInputs *local = nullptr)
{
    const auto reference = local ? 0u : model.read<W>(0xc);
    if (&destination == &identity)
        throw FormatError("source model-view destination aliases shared identity");
    initialize_model_matrix_identity(destination); // 44FBE6 before count/part admission
    const auto count = local ? local->count : model.read<W>(0x24);
    std::optional<CameraModelTransform> part_view;
    if (count > 1 && checked)
    {
        const auto t = local ? local->transform : model.transform(*checked);
        const float sz = t.read<float>(0x18), sy = t.read<float>(0x14), sx = t.read<float>(0x10);
        const auto &part = checked->location;
        const float z = local ? local->pivot.z : model.field<float>(part, 0x18);
        const float y = local ? local->pivot.y : model.field<float>(part, 0x14);
        const float x = local ? local->pivot.x : model.field<float>(part, 0x10);
        const Vec3 scale{sx, sy, sz};
        const auto &rotation = resolve_model_matrix(arena, identity, t.tail(0));
        const float pz = local ? local->position.z : t.read<float>(8);
        const float py = local ? local->position.y : t.read<float>(4);
        const float px = local ? local->position.x : t.read<float>(0);
        part_view = CameraModelTransform{{px, py, pz, 0}, vector(scale), {x, y, z, 0}, rotation};
    }
    const auto &outer = local ? local->outer : resolve_source_draw_pose(model.context.draws, reference);
    const float z = model.read<float>(0x18), y = model.read<float>(0x14), x = model.read<float>(0x10);
    const CameraModelTransform outer_view{vector(outer.position),
                                          vector(outer.scale),
                                          {x, y, z, 0},
                                          resolve_model_matrix(arena, identity, outer.tail[1])};
    // The arena remains authoritative after a cursor reset. An exact match
    // lets the common path use the current camera without copying its entire
    // control, projection and integrator state for every part.
    const auto &rotation = resolve_model_matrix(arena, identity, camera.world_to_camera_reference);
    const auto *selected = part_view ? &*part_view : nullptr;
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE && !defined(SGN_WORLD_X87_REFERENCE)
    if (auto *frame = model.context.split; frame && checked && !model.rows.file.empty())
    {
        const W hash = W(reinterpret_cast<std::uintptr_t>(model.rows.file.data())) * 2654435761u;
        const W part = (hash >> 24) + (checked->location.offset >> 6);
        destination = frame->basis.view(frame->epoch, part, outer_view, selected, camera.position, rotation);
        return;
    }
#endif
    if (std::memcmp(camera.world_to_camera_rotation.data(), rotation.data(), sizeof(CameraMatrix)) == 0)
        destination = camera_model_view(camera, outer_view, count, selected);
    else
    {
        auto bound_camera = camera;
        bound_camera.world_to_camera_rotation = rotation;
        destination = camera_model_view(bound_camera, outer_view, count, selected);
    }
}
Pointer bound_pointer(const Model &model, W table, W index)
{
    if (model.source_strip && table == 0x5712d8)
    {
        if (index != 0)
            throw SourceAllocationError(0x427b6b, "strip bound pointer table outside sole5712D8");
        const auto bound = model.context.platform->state().strip.bound_index;
        if (bound && *bound != 0)
            throw SourceAllocationError(0x427b6b, "strip bound pointer leaves5712E0 owner");
        return model.pointer(bound ? 0x5712e0u : 0u);
    }
    if (!model.pmd && table == 0x4788a8)
    {
        const auto &a = model.context.draws.sprite_source.bound_indices;
        if (index >= a.size())
            throw SourceAllocationError(0x427b6b, "sprite bound pointer table extent");
        const auto entry = a[index];
        return model.pointer(entry ? add(0x5da220, std::uint64_t(*entry) * 16) : 0);
    }
    return model.pointer(model.pointer(table).plus(std::uint64_t(index) * 4).read<W>());
}
float bound_component(const Model &model, Pointer p, W lane)
{
    if (model.source_strip && p.raw == 0x5712e0)
    {
        const auto at = add(p.delta, lane);
        const auto &strip = model.context.platform->state().strip;
        if (at % 4 || at > 12)
            throw SourceAllocationError(0x427b72, "strip bound vertex outside16-byte owner");
        return std::bit_cast<float>(at == 12 ? strip.retained_bound_tail : strip.texture_names[at / 4]);
    }
    if (!model.pmd && p.raw >= 0x5da220 && p.raw < 0x5da230)
    {
        const auto at = add(p.raw - 0x5da220, add(p.delta, lane));
        const auto &b = model.context.draws.sprite_source.bound_vertices;
        if (at > sizeof(b) || sizeof(float) > sizeof(b) - at)
            throw SourceAllocationError(0x427b72, "sprite bound vertex extent");
        float v;
        std::memcpy(&v, reinterpret_cast<const std::uint8_t *>(b.data()) + at, 4);
        return v;
    }
    return p.plus(lane).read<float>();
}
W classify_whole(const Model &model, const CameraState &camera, const CameraPresentationState &presentation,
                 const CameraLifecycle &lifecycle, const ViewMatrixArena &arena, const CameraMatrix &identity,
                 const ProjectionParameters &projection, CameraMatrix &bound, std::optional<W> part_index = {})
{
    auto selected = model.pointer(model.selected()); // 42804F: capture without part dereference
    std::optional<CheckedPart> selected_part;
    if (part_index)
    {
        selected = selected.plus(std::uint64_t(*part_index) * 64);
        selected_part = model.part(selected);
    }
    const auto bounds = [&](W lane) {
        return selected_part ? model.field<std::uint16_t>(selected_part->location, 0x20 + lane)
                             : model.read<std::uint16_t>(0x20 + lane);
    };
    const auto radius = bounds(0);
    if (radius)
    {
        const auto center_index = bounds(2);
        const auto table = model.read<W>(0x40);
        const auto outer_reference = model.read<W>(0xc);
        const auto center_pointer = bound_pointer(model, table, center_index); // whole branch never reads XYZ
        const auto &outer = resolve_source_draw_pose(model.context.draws, outer_reference);
        if (!selected_part)
            selected_part.emplace(model.part(selected));
        const auto &part = selected_part->location;
        const auto t = model.transform(*selected_part);
        VehicleVector center{};
        Vec3 pivot{};
        const CameraMatrix *rotation = &identity;
        if (part_index)
        {
            pivot = {model.field<float>(part, 0x10), model.field<float>(part, 0x14),
                     model.field<float>(part, 0x18)};
            rotation = &resolve_model_matrix(arena, identity, t.tail(0));
            center = {bound_component(model, center_pointer, 0), bound_component(model, center_pointer, 4),
                      bound_component(model, center_pointer, 8), 0};
        }
        const WorldModelRadiusPartRead fields{&t, [](const void *owner, unsigned offset) {
                                                  return static_cast<const TransformFields *>(owner)->read<float>(
                                                      offset);
                                              }};
        return classify_world_model_radius_fields(radius, center, !part_index, outer, fields, pivot, *rotation,
                                                  {camera.position.x, camera.position.y, camera.position.z},
                                                  presentation.forward_axis, presentation.planes, lifecycle.clip_far);
    }
    if (bounds(2) == 0)
        return 2;
    model_view(model, selected_part ? &*selected_part : nullptr, camera, arena, identity, bound);
    const auto table = model.read<W>(0x40);
    const auto index = bounds(2);
    // PMD bounds hold file-relative pointers. Borrow the table only for this
    // test: a later model or a reused allocation can have different bounds.
#if !SGN_SOURCE_PROVENANCE
    const auto file = model.pmd && table ? model.context.memo.whole(model.descriptor.allocation)
                                         : std::span<std::uint8_t>{};
    const detail::PmdPolygonRows<4> point_offsets(file, table);
#endif
    const auto read_point = [&](W ordinal) -> Vec3 {
#if !SGN_SOURCE_PROVENANCE
        if (const auto *row = point_offsets.row(ordinal))
        {
            W offset;
            std::memcpy(&offset, row, sizeof(offset));
            Vec3 xyz;
            static_assert(sizeof(xyz) == 3 * sizeof(float));
            if (offset && offset <= file.size() && sizeof(xyz) <= file.size() - offset)
            {
                std::memcpy(&xyz, file.data() + offset, sizeof(xyz));
                return xyz;
            }
        }
#endif
        const auto point = bound_pointer(model, table, ordinal);
        const float y = bound_component(model, point, 4), z = bound_component(model, point, 8);
        return {bound_component(model, point, 0), y, z};
    };
    W common = 63, any = 0;
    for (W i = 0; i < 8; ++i)
    {
        const auto point = read_point(add(index, i));
        const auto component = [&](unsigned c) {
            const double yz = double(point.y) * bound[c + 4] + double(point.z) * bound[c + 8];
            return (yz + double(point.x) * bound[c]) + bound[c + 12];
        };
        const double z = component(2), x = component(0) * projection.x;
        const float y = static_cast<float>(component(1) * projection.y);
        const double projected_z = double(projection.z) * z + projection.offset_z;
        const float negative_z = static_cast<float>(-z);
        W mask = 63;
        if (!(projected_z > lifecycle.clip_near))
            mask = 62;
        if (projected_z >= lifecycle.clip_far)
            mask &= ~2u;
        if (!(x > negative_z))
            mask &= ~4u;
        if (x >= z)
            mask &= ~8u;
        if (!(y > negative_z))
            mask &= ~16u;
        if (y >= z)
            mask &= ~32u;
        if (mask == 63 && common != mask)
            return 2;
        any |= mask;
        common &= mask;
    }
    return common == 63 ? 0u : any == 63 ? 2u : 1u;
}
// NEW R20 HOST (wide_3d): 428040 with the ORIGINAL 4:3 planes/projection when
//  a race view is widened. A model rejected by it (1) is visible only because of
//  Hor+; the caller then leaves the PMD LOD words +5C/+64 (428380) untouched so
//  every word the tick reads stays as in the 4:3 original. Reads only (plus the
//  same bound scratch the preceding classification already wrote).
bool visible_only_widened(const Model &model, const CameraState &camera, const CameraPresentationState &presentation,
                          const CameraLifecycle &lifecycle, const ViewMatrixArena &arena, const CameraMatrix &identity,
                          const ProjectionParameters &projection, CameraMatrix &bound)
{
    const auto *original = host_wide::race_original_camera();
    if (!original || !original->planes)
        return false;
    auto original_presentation = presentation;
    original_presentation.planes = *original->planes;
    auto original_projection = projection;
    original_projection.x = original->projection_x;
    original_projection.y = original->projection_y;
    return classify_whole(model, camera, original_presentation, lifecycle, arena, identity, original_projection,
                          bound) == 1;
}
void select_detail(const Model &model, const CameraState &camera, const CameraPresentationState &presentation,
                   const W &rate)
{
    const auto &outer = model.outer();
    const double x = double(outer.position.x) - camera.position.x, y = double(outer.position.y) - camera.position.y,
                 z = double(outer.position.z) - camera.position.z;
    const auto &axis = presentation.forward_axis;
    const W selected = detail::projected_detail(x,y,z,axis.x,axis.y,axis.z,camera.lens);
    // Keep each original store, including the previous-LOD publication.
    model.write(0x64, model.read<W>(0x5c));
    model.write(0x5c, selected);
    if (const W bias = detail::detail_bias(rate))
        model.write(0x5c, model.read<W>(0x5c) + bias);
    if (model.read<W>(0x5c) > 3)
        model.write(0x5c, 3u);
}
void transform_vertices(const Model &model, const SourcePmdLocation &part, const ProjectionParameters &projection,
                        bool clipped, const WorldModelViewScratch &scratch, WorldTransformedVertexCursor &cursor)
{
    const auto source = model.pointer(model.field<W>(part, 0x30));
    const auto count = model.field<std::uint16_t>(part, 0x28);
    const SourceAllocationRef *destination_allocation{};
    const auto destination =
        model.context.transformed_offset(cursor, destination_allocation); // captured61C510, including count0
#ifdef SGN_WORLD_X87_REFERENCE
    const std::array<float, 5> values{projection.x, projection.y, projection.z, projection.offset_z,
                                      projection.clip_near};
#else
    const detail::WorldVertexProjection values{projection.x, projection.y, projection.z, projection.offset_z,
                                               projection.clip_near};
    if (count == 0)
        return;
    std::span<std::uint8_t> input, output_bytes;
    try
    {
        // Positions have a 16-byte stride. Only XYZ is read from the final record.
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
        input = model.rows.xyz(source.raw, count);
        if (input.empty())
#endif
            input = source.bytes((W(count) - 1u) * 16u + 12u);
        output_bytes = model.context.bytes(*destination_allocation, destination, W(count) * 32u);
    }
    catch (const SourceAllocationError &)
    {
        // A short span or opaque padding still permits an initial run of valid vertices.
        // The scalar loop below performs the original writes up to the first failing field.
    }
    if (!output_bytes.empty())
    {
#if defined(__VITA__)
        // Inside parts are culled against original PMD coordinates. The
        // deferred record also owns the corresponding 429A40 projection.
        if (!clipped && model.pmd &&
            !detail::pass_ranges_overlap(input.data(), input.size(), output_bytes.data(), output_bytes.size()) &&
            vita::defer_model(input, output_bytes, scratch.model_view.data(), projection.x, projection.y))
            return;
        // The scratch matrix and projection are fixed until this synchronous
        // part returns. Vertex reads / writes keep their original order even
        // for overlapping spans on the serial path.
        const detail::WorldVertexBatch batch(scratch.model_view.data(), values, clipped);
        const auto *matrix = batch.matrix;
        const auto &constants = batch.projection;
#else
        const auto *matrix = scratch.model_view.data();
        const auto &constants = values;
#endif
        const auto transform = [&](W first, W last) noexcept {
            if (clipped)
                for (W i = first; i < last; ++i)
                    detail::world_part_vertex_clipped_429544(matrix, input.data() + i * 16u, constants,
                                                             output_bytes.data() + i * 32u);
            else
                for (W i = first; i < last; ++i)
                    detail::world_part_vertex_inside_429673(matrix, input.data() + i * 16u, constants,
                                                            output_bytes.data() + i * 32u);
        };
        if (count < detail::pass_parallel_minimum ||
            detail::pass_ranges_overlap(input.data(), input.size(), output_bytes.data(), output_bytes.size()))
            transform(0, count);
        else
        {
            SGN_PROFILE_SCOPE(clipped ? "models.transform_clipped_429544_parallel"
                                      : "models.transform_inside_429673_parallel");
            if (sgn::host_profile::enabled())
                sgn::host_profile::sample(clipped ? "models.transform_clipped_429544_elements"
                                                  : "models.transform_inside_429673_elements", count);
            detail::pass_parallel_for(count, transform);
        }
        return;
    }
#endif
    for (W i = 0; i < count; ++i)
    {
        const auto xyz = source.plus(std::uint64_t(i) * 16).bytes(12);
        auto output = model.context.bytes(*destination_allocation, add(destination, std::uint64_t(i) * 32), 32);
#ifdef SGN_WORLD_X87_REFERENCE
        if (clipped)
            sgn_source_part_vertex_clipped_429544(scratch.model_view.data(), xyz.data(), values.data(), output.data());
        else
            sgn_source_part_vertex_inside_429673(scratch.model_view.data(), xyz.data(), values.data(), output.data());
#else
        // Plain C++ of429544 /429673 (see detail/world_vertex_kernels.hpp).
        if (clipped)
            detail::world_part_vertex_clipped_429544(scratch.model_view.data(), xyz.data(), values, output.data());
        else
            detail::world_part_vertex_inside_429673(scratch.model_view.data(), xyz.data(), values, output.data());
#endif
    }
}
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
using ModelPackets = detail::VitaModelPackets<SourceAllocationRef>;
thread_local ModelPackets model_packet_tokens{};
#endif
void emit_part(const Model &model, const SourcePmdLocation &part, const WorldModelViewScratch &scratch,
               WorldTransformedVertexCursor &cursor, bool clipped, WorldPolygonProducerList &opaque,
               WorldPolygonProducerList &alpha)
{
    W forced = 0;
    if (model.read<std::uint8_t>(2) & 8u)
    {
        const auto flags = model.field<std::uint16_t>(part, 2);
        if (flags & 0x80u)
            forced = W(flags) >> 8;
    }
    const auto normals = model.field_pointer(0x28), indices = model.field_pointer(0x38);
    Pointer headers, vertices, attributes;
    std::uint16_t count;
    // The clipped and inside leaves capture their fields in different orders.
    if (clipped)
    {
        headers = model.pointer(model.field<W>(part, 0x34));
        vertices = model.pointer(model.field<W>(part, 0x30));
        count = model.field<std::uint16_t>(part, 0x24);
    }
    else
    {
        vertices = model.pointer(model.field<W>(part, 0x30));
        attributes = model.pointer(model.field<W>(part, 0x2c));
        count = model.field<std::uint16_t>(part, 0x24);
    }
    detail::PacketEmissionCursors cursors(opaque, alpha, nullptr);
    // NEW host performance: checked record runs over the two local registers.
    WorldPolygonPacketPointer::SourceRun opaque_run(cursors.opaque), alpha_run(cursors.alpha);
    if (clipped)
        attributes = model.pointer(model.field<W>(part, 0x2c));
    else
        headers = model.pointer(model.field<W>(part, 0x34));
    const SourceAllocationRef *transformed_allocation{};
    std::optional<W> output_offset, vertices_token, attributes_token;
    // No callback here changes the transformed binding or cursor. Admit it
    // at its first source read, which differs between inside and clipped parts.
    const auto transformed = [&]() {
        if (!output_offset)
            output_offset = model.context.transformed_offset(cursor, transformed_allocation);
        return *output_offset;
    };
    bool opaque_checked{}, alpha_checked{};
#if !SGN_SOURCE_PROVENANCE
    std::span<const std::uint8_t> file_bytes;
#endif
    const auto xyz = [&](const Pointer &p, bool reverse) {
        std::array<float, 3> value;
#if !SGN_SOURCE_PROVENANCE
        // All relative pointers of this model share its live PMD allocation.
        // Short fields, nulls and generated/static records take their ordered
        // scalar path, preserving the first failing field and source offset.
        constexpr auto last = std::numeric_limits<W>::max() - 8u;
        if (p.relative() && p.raw && p.delta <= last && p.raw <= last - p.delta)
        {
            if (!file_bytes.data())
                file_bytes = model.context.memo.whole(*p.relative_file);
            const W at = p.raw + p.delta;
            if (at <= file_bytes.size() && sizeof(value) <= file_bytes.size() - at)
            {
                std::memcpy(value.data(), file_bytes.data() + at, sizeof(value));
                return value;
            }
        }
#endif
        if (reverse)
        {
            value[2] = p.plus(8).read<float>();
            value[1] = p.plus(4).read<float>();
            value[0] = p.read<float>();
        }
        else
        {
            value[0] = p.read<float>();
            value[1] = p.plus(4).read<float>();
            value[2] = p.plus(8).read<float>();
        }
        return value;
    };
    const auto classify_scalar = [&](const Pointer &header, Pointer &corner_base, W &common, W &flags) {
        corner_base = indices.plus(std::uint64_t(header.plus(6).read<std::uint16_t>()) * 2);
        Pointer last;
        if (clipped)
        {
            const W corners = header.read<W>() & 255u;
            if (!corners)
                return false;
            W any = 0;
            for (W corner = 0; corner < corners; ++corner)
            {
                const auto attribute = corner_base.plus(std::uint64_t(corner) * 2).read<std::uint16_t>();
                const auto output = transformed();
                last = attributes.plus(std::uint64_t(attribute) * 16);
                const auto vertex = last.plus(8).read<std::uint16_t>();
                const auto mask =
                    model.context.read_at<std::uint16_t>(*transformed_allocation, add(output, add(W(vertex) * 32, 16)));
                any |= mask;
                common &= mask;
            }
            if (any != 63)
                return false;
        }
        else
            last = attributes.plus(std::uint64_t(corner_base.read<std::uint16_t>()) * 16);
        const auto vertex = last.plus(8).read<std::uint16_t>(); // clipped rereads last corner
        const auto point = vertices.plus(std::uint64_t(vertex) * 16);
        const auto position = xyz(point, false);
        const double dx = double(position[0]) - scratch.local_camera.x;
        const double dy = double(position[1]) - scratch.local_camera.y;
        const double dz = double(position[2]) - scratch.local_camera.z;
        flags = header.read<W>();
        if (!(flags & 0x80000000u))
        {
            const auto normal = normals.plus(std::uint64_t(header.plus(4).read<std::uint16_t>()) * 16);
            const auto direction = xyz(normal, true);
            const double z = dz * direction[2], y = dy * direction[1];
            const double zy = z + y;
            const double x = dx * direction[0];
            if (zy + x >= 0.0)
                return false;
        }
        if (!clipped && !forced)
            flags = header.read<W>(); // 429E2F rereads the header
        return true;
    };
#if !SGN_SOURCE_PROVENANCE
    std::optional<detail::PmdPolygonArrays> arrays;
    if (count && model.pmd && headers.raw && indices.raw && attributes.raw && vertices.raw && normals.raw)
    {
        file_bytes = model.context.memo.whole(model.descriptor.allocation);
        arrays.emplace(detail::PmdPolygonArrays{{file_bytes, headers.raw}, {file_bytes, indices.raw},
                        {file_bytes, attributes.raw}, {file_bytes, vertices.raw}, {file_bytes, normals.raw}});
    }
#if defined(__VITA__)
    const W salt = (W(reinterpret_cast<std::uintptr_t>(file_bytes.data())) * 2654435761u) >> 26;
    ModelPackets::Run packet_cache{arrays ? &model_packet_tokens : nullptr, model.descriptor.allocation, salt};
#endif
    std::optional<detail::PmdPolygonRows<32>> mask_rows;
    const auto masks = [&]() -> const detail::PmdPolygonRows<32> & {
        if (!mask_rows)
        {
            const auto output = transformed();
            mask_rows.emplace(model.context.memo.whole(*transformed_allocation), output);
        }
        return *mask_rows;
    };
#endif
    for (W i = 0; i < count; ++i)
    {
        const auto header = headers.plus(std::uint64_t(i) * 8);
        Pointer corner_base;
        W common = 63, flags{};
#if !SGN_SOURCE_PROVENANCE
        const auto decision = !arrays ? detail::PmdPolygonVisibility{} :
            clipped ? arrays->classify<true>(i, scratch.local_camera, masks) :
                      arrays->classify<false>(i, scratch.local_camera, masks);
        if (decision.status == detail::PmdPolygonVisibility::culled)
            continue;
        if (decision.status == detail::PmdPolygonVisibility::visible)
        {
            corner_base = indices.plus(W(decision.first_corner) * 2u);
            flags = decision.flags;
            common = decision.common;
        }
        else
#endif
        if (!classify_scalar(header, corner_base, common, flags))
            continue;
        const bool translucent = forced != 0 || (flags & 0x40000000u) != 0;
        auto &current = translucent ? alpha_run : opaque_run;
        auto &checked = translucent ? alpha_checked : opaque_checked;
        const auto store = [&](unsigned lane, W word) {
            if (!checked)
            {
                current.require_source_platform(model.context.platform);
                checked = true;
            }
            current.store_source_word(lane, word);
        };
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
        ModelPackets::Record *tokens = nullptr;
        W corner_offset{};
        if (decision.status == detail::PmdPolygonVisibility::visible)
        {
            tokens = &packet_cache.lookup(headers.raw + i * 8u);
            corner_offset = indices.raw + W(decision.first_corner) * 2u;
        }
        // A hit on both addresses in this PMD and both part bases means
        // there are no new bank reads. Validate one live record, preserving
        // the unused mask for a fully-inside part.
        if (checked && vertices_token && attributes_token && tokens &&
            tokens->header_token && tokens->corner_token && tokens->corner_offset == corner_offset)
        {
            auto &out = current.native_records(1).front();
            out[0] = tokens->header_token;
            out[1] = tokens->corner_token;
            out[2] = *attributes_token;
            out[3] = *vertices_token;
            if (clipped) out[4] = common;
            current.advance();
            continue;
        }
        const auto header_address = [&]() {
            if (!tokens) return header.token();
            if (!tokens->header_token) tokens->header_token = header.token();
            return tokens->header_token;
        };
        const auto corner_address = [&]() {
            if (!tokens) return corner_base.token();
            if (!tokens->corner_token || tokens->corner_offset != corner_offset)
            {
                tokens->corner_token = corner_base.token();
                tokens->corner_offset = corner_offset;
            }
            return tokens->corner_token;
        };
#else
        const auto header_address = [&]() { return header.token(); };
        const auto corner_address = [&]() { return corner_base.token(); };
#endif
        W output;
        if (clipped)
        {
            store(0, header_address());
            output = transformed();
            store(1, corner_address());
        }
        else
        {
            store(1, corner_address());
            output = transformed();
            store(0, header_address());
        }
        if (!vertices_token)
            vertices_token = model.context.bank.encode_address(*transformed_allocation, output);
        store(3, *vertices_token);
        if (!attributes_token)
            attributes_token = attributes.token();
        store(2, *attributes_token);
        if (clipped)
            store(4, common);
        current.advance();
    }
    cursors.publish(clipped ? detail::PacketEmissionPath::part_clipped : detail::PacketEmissionPath::part_inside,
                    count == 0);
}
// Actual source42B400/42A320/42A570, sharing the same bank/descriptor
// accessors as transform/emission. These helpers never use native light indices.
TransformFields transform_fields(const Model &model, const SourcePmdLocation &part)
{
    const auto raw = model.field<W>(part, 8);
    if (model.pmd)
    {
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
        // Same live allocation already admitted for this part. Keep null
        // and short transforms on the ordered field reader for error sites.
        const auto file = model.rows.file;
        if (raw && raw <= file.size() && 80u <= file.size() - raw)
            return {nullptr, {}, file.subspan(raw, 80)};
#endif
        return {&model.context, model.pointer(raw).location(), {}};
    }
    if (model.source_strip)
    {
        if (raw != 0x474820)
            throw SourceAllocationError(0x42b445, "unrepresented strip lighting transform");
        return {nullptr,
                {},
                {reinterpret_cast<const std::uint8_t *>(&model.context.platform->state().strip.part_transform), 80}};
    }
    if (raw != 0x4788c0)
        throw SourceAllocationError(0x42b445, "unrepresented generated lighting transform");
    return {nullptr, {}, {reinterpret_cast<const std::uint8_t *>(&model.context.draws.sprite_part_transform), 80}};
}
W raw_word(std::span<const std::uint8_t> bytes, W offset)
{
    if (offset > bytes.size() || 4 > bytes.size() - offset)
        throw SourceAllocationError(0x42b400, "source lighting field extent");
    W value;
    std::memcpy(&value, bytes.data() + offset, 4);
    return value;
}
std::span<std::uint8_t> prepared_bytes(const Context &context, const SourceWorldBufferBinding &owner, W offset, W size)
{
    if (&owner != context.admitted_prepared)
    { // NEW host performance: invariant owner admission once
        if (owner.bank != &context.bank || owner.platform.lock() != context.platform)
            throw SourceAllocationError(0x42b478, "source prepared lights belong to another platform");
        context.admitted_prepared = &owner;
    }
    return context.bytes(owner.allocation, add(owner.byte_offset, offset), size);
}
std::span<const std::uint8_t> normal_bytes(const Model &model, const Pointer &pointer)
{
    if (!pointer.relative() && pointer.raw == 0x570ad8)
    {
        const auto &values = model.context.platform->state().strip.normals;
        if (pointer.delta > sizeof(values) || 12 > sizeof(values) - pointer.delta)
            throw SourceAllocationError(0x42a413, "static strip normal outside owner");
        return {reinterpret_cast<const std::uint8_t *>(values.data()) + pointer.delta, 12};
    }
    if (!pointer.relative() && pointer.raw == 0x4788b0)
    {
        const auto &values = model.context.draws.sprite_source.normals;
        if (pointer.delta > sizeof(values) || 12 > sizeof(values) - pointer.delta)
            throw SourceAllocationError(0x42a413, "static source normal outside owner");
        return {reinterpret_cast<const std::uint8_t *>(values.data()) + pointer.delta, 12};
    }
    return pointer.bytes(12);
}
void prepare_model_lights(const Model &model, const SourcePmdLocation &part, const ViewMatrixArena &matrices,
                          const CameraMatrix &identity, const WorldModelViewScratch &scratch, PreparedModelLights &lights)
{
    auto &state = model.context.platform->state();
    std::array<float, 6> pose; // original local scaled camera and position spills
    sgn_source_model_light_camera_42b406(&scratch.normalized_camera.x, pose.data());
    const auto count = model.read<W>(0x24), outer_reference = model.read<W>(0xc);
    const auto &outer = resolve_source_draw_pose(model.context.draws, outer_reference);
    const auto rotation_reference = outer.tail[2]; // 42B42E captures a pointer without dereferencing it
    const CameraMatrix *rotation = nullptr;
    CameraMatrix multiplied{}; // only nine initialized/consumed entries below
    // The basis computation only stores to the local matrix. The same
    // transform is still current for the position read at 42B457.
    const auto transform = transform_fields(model, part);
    if (count > 1)
    {
        const auto inverse_reference = transform.read<W>(0x44);
        const auto &inverse = resolve_model_matrix(matrices, identity, inverse_reference);
        const auto &outer_matrix = resolve_model_matrix(matrices, identity, rotation_reference);
        sgn_source_model_light_basis_44efd0(multiplied.data(), outer_matrix.data(), inverse.data());
        rotation = &multiplied;
    }
    const auto selected_count = state.light_selection.active_count;    // one42B45A capture
    const auto &prepared_base = state.light_vertices.source_binding(); // borrowed in place, unchanged in this call
    // No destination-buffer read on the count0 path. Actual624574 is reset
    // between the Y and Z position spills, exactly at42B482.
    sgn_source_model_light_position_42b462(transform.bytes(0, 12).data(), &outer.position.x, pose.data() + 3,
                                           &state.light_vertex_offset);
    W offset = 0;
    for (W i = 0; i < selected_count; ++i)
    {
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
        if (i < model.context.selected_lights_admitted)
        {
            const auto &entry = lights[i];
            const auto &basis = rotation ? *rotation : resolve_model_matrix(matrices, identity, rotation_reference);
            sgn_source_model_light_record_42b499(entry.record.data(), entry.prepared.data(), basis.data(),
                                                 pose.data(), &state.light_vertex_offset);
            std::memcpy(entry.prepared.data() + 0x20, &entry.token, 4);
            offset += 36;
            continue;
        }
#endif
        const auto pointer = state.light_selection.ordered.source_at(i);
        auto light = source_light_record(model.context.platform, pointer);
        auto prepared = prepared_bytes(model.context, prepared_base, offset, 36);
        // The single-part, count0 route never dereferences42B42E's matrix.
        const auto &basis = rotation ? *rotation : resolve_model_matrix(matrices, identity, rotation_reference);
        sgn_source_model_light_record_42b499(light.data(), prepared.data(), basis.data(), pose.data(),
                                             &state.light_vertex_offset);
        const auto token = source_light_pointer_token(model.context.platform, pointer);
        std::memcpy(prepared.data() + 0x20, &token, 4); // 42B56A, after all source float stores
        lights[i] = {prepared, light, token}; // source_at(i) admitted this slot of the 16-entry list
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
        model.context.selected_lights_admitted = i + 1;
#endif
        offset = add(offset, 36);
    }
}
std::array<W, 3> ambient_color(const Model &model)
{
    const auto &actual = model.context.platform->state().ambient_light.packed;
    const auto blue = actual[2], red = actual[0], green = actual[1];
    const auto multiplier = model.read<std::uint16_t>(4);
    std::array<W, 3> result{red, green, blue};
    if (multiplier > 1)
        for (auto &value : result)
            value = (value * W(multiplier)) >> 8;
    return result;
}
void shade_model(const Model &model, const SourcePmdLocation &part, const ViewMatrixArena &matrices,
                 const CameraMatrix &identity, const WorldModelViewScratch &scratch, bool specular)
{
    auto &state = model.context.platform->state();
    if (&scratch != &state.polygon_frame.model_view || &matrices != &state.view_matrices ||
        &identity != &state.shared_model_identity)
        throw SourceAllocationError(0x42a320, "source lighting requires this platform's actual frame/matrix owners");
    auto base = specular ? std::array<W, 3>{} : ambient_color(model);
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
    auto &lights = model.context.selected_lights;
#else
    PreparedModelLights lights;
#endif
    prepare_model_lights(model, part, matrices, identity, scratch, lights); // 42A37A vs42A57D
    if (specular)
        base = ambient_color(model);
    W shift = 0;
    Pointer vertices, normals, coordinates;
    W stride;
    if (specular)
    {
        shift = 8u + (model.field<std::uint8_t>(part, 2) & 3u);
        normals = model.field_pointer(0x28);
        vertices = model.pointer(model.field<W>(part, 0x30));
        coordinates = model.pointer(model.field<W>(part, 0x2c));
        stride = state.polygon_frame.lighting_stride;
    }
    else
    {
        vertices = model.pointer(model.field<W>(part, 0x30));
        stride = state.polygon_frame.lighting_stride;
        normals = model.field_pointer(0x28);
        coordinates = model.pointer(model.field<W>(part, 0x2c));
    }
    W ordinal = (stride - 1u) & state.polygon_frame.frame_stamp;
    const auto count = model.field<std::uint16_t>(part, 0x26);
    auto coordinate = coordinates.plus(std::uint64_t(ordinal) * 16);
    std::span<std::uint8_t> coordinate_rows;
    detail::PmdPolygonRows<16> normal_rows, vertex_rows;
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
    if (ordinal < count && model.pmd && coordinates.raw)
    {
        const auto file = model.context.memo.whole(model.descriptor.allocation);
        if (coordinates.raw <= file.size() && W(count) * 16u <= file.size() - coordinates.raw)
            coordinate_rows = file.subspan(coordinates.raw, W(count) * 16u);
        if (normals.raw)
            normal_rows = {file, normals.raw};
        if (vertices.raw)
            vertex_rows = {file, vertices.raw};
#if !defined(SGN_WORLD_X87_REFERENCE)
        if (!coordinate_rows.empty())
        {
            // Full admitted rows only. A partial final normal or an alias
            // resumes at the first unprocessed row in the field reader below.
            const auto table = normals.raw && normals.raw < file.size() ? file.subspan(normals.raw)
                                                                        : std::span<std::uint8_t>{};
            const auto active = state.light_selection.active_count;
            const auto &gamma = state.color_tables.raster_gamma;
            vita::record_lighting(coordinate_rows, table, stride, lights, active, base, specular, shift);
            using detail::model_lighting::directional_rows;
            static thread_local detail::model_lighting::NormalScratch scratch_colors;
            auto *frame = model.context.split ? &model.context.split->lighting : nullptr;
            ordinal = specular ? directional_rows<true>(coordinate_rows, table, ordinal, stride, lights, active,
                                                        base, shift, gamma, scratch_colors, frame)
                               : directional_rows<false>(coordinate_rows, table, ordinal, stride, lights, active,
                                                         base, shift, gamma, scratch_colors, frame);
            if (ordinal >= count)
                return;
            coordinate = coordinates.plus(std::uint64_t(ordinal) * 16);
        }
#endif
    }
#endif
    while (ordinal < count)
    {
        auto *row = coordinate_rows.empty() ? nullptr : coordinate_rows.data() + ordinal * 16u;
        const auto index_at = [&](W offset) {
            std::uint16_t index;
            if (row)
                std::memcpy(&index, row + offset, sizeof(index));
            else
                index = coordinate.plus(offset).read<std::uint16_t>();
            return index;
        };
        const auto vertex = index_at(8), normal = index_at(10);
        auto color = base;
        W highlight = 0;
        const auto active = state.light_selection.active_count;
        for (W j = 0; j < active; ++j)
        {
            const auto &entry = lights[j];
            const auto prepared = entry.prepared;
            const auto token = raw_word(prepared, 0x20);
            // The borrowed records stay live through this synchronous loop. A
            // coordinate store aliasing the token still selects its new light.
            const auto light = token == entry.token ? entry.record : model.context.light(token);
            const auto kind = raw_word(light, 4);
            if (kind > 1)
                continue;
            auto *normal_xyz = normal_rows.row(normal);
            if (!normal_xyz)
                normal_xyz = normal_bytes(model, normals.plus(W(normal) * 16u)).data();
            const auto incidence = light_dot(prepared.data(), normal_xyz, specular ? 1u : 0u);
            if (!(incidence & 0x80000000u))
                continue; // including negative zero, no floating comparison
            if (kind == 0)
            {
                const auto intensity = light_ftol(incidence);
                for (W lane = 0; lane < 3; ++lane)
                    color[lane] -= raw_word(light, 0x78 + lane * 4) * intensity;
                if (specular)
                {
                    const auto reflected = light_dot(prepared.data() + 0x10, normal_xyz, 0);
                    if (reflected & 0x80000000u)
                        highlight -= light_ftol(reflected);
                }
            }
            else
            {
                auto *point = vertex_rows.row(vertex);
                if (!point)
                    point = vertices.plus(W(vertex) * 16u).bytes(12).data();
                const auto intensity = light_point(light.data(), point);
                for (W lane = 0; lane < 3; ++lane)
                    color[lane] += raw_word(light, 0x78 + lane * 4) * intensity;
            }
        }
        W gamma = 0;
        if (specular)
        {
            const auto shifted = std::bit_cast<std::int32_t>(highlight) >> shift;
            const auto index = shifted < 0 ? 0u : shifted > 255 ? 255u : static_cast<W>(shifted);
            gamma = state.color_tables.raster_gamma[index]; // actual62457C, before RGB clamp
        }
        for (auto &value : color)
            if (value > 0xff00u)
                value = 0xff00;
        const W packed = specular ? ((((gamma & 0xffffff00u) << 8) | (color[2] & 0xff00u)) << 8) | (color[0] >> 8) |
                                        (color[1] & 0xff00u)
                                  : (((color[2] & 0xff00u) | 0x10000u) << 8) | (color[1] & 0xff00u) | (color[0] >> 8);
        stride = state.polygon_frame.lighting_stride; // live read before the coordinate store
        if (row)
            std::memcpy(row + 12, &packed, sizeof(packed));
        else
            coordinate.write(0xc, packed);
        if (!stride)
            throw SourceAllocationError(specular ? 0x42a80du : 0x42a54fu,
                                        "source zero lighting stride would not terminate");
        coordinate = coordinate.plus(std::uint64_t(stride) * 16);
        ordinal += stride;
    }
}
void produce(const Model &model, const CameraState &camera, const ViewMatrixArena &arena, const CameraMatrix &identity,
             const ProjectionParameters &projection, bool clipped, WorldModelViewScratch &scratch,
             WorldTransformedVertexCursor &cursor, WorldPolygonProducerList &opaque, WorldPolygonProducerList &alpha,
             unsigned lighting_route = 0, const W *split_setting = nullptr, W *lighting_stride = nullptr)
{
    auto captured = model.pointer(model.selected());
    if (model.read<W>(0x24) == 0)
        return;
    W ordinal = 0;
    do
    {
        const auto checked = model.part(captured);
        const auto &part = checked.location;
        if (model.field<std::uint16_t>(part) == 1)
        {
            const auto local = local_camera(model, checked, camera, arena, identity, scratch);
            model_view(model, &checked, camera, arena, identity, scratch.model_view, &local);
            transform_vertices(model, part, projection, clipped, scratch, cursor);
            emit_part(model, part, scratch, cursor, clipped, opaque, alpha);
            if (lighting_route && (model.field<std::uint8_t>(part, 2) & 4u))
            {
                if (!split_setting || !lighting_stride)
                    throw SourceAllocationError(0x42a870, "source lighting scalar owners absent");
                if (*split_setting)
                    *lighting_stride = 1;
                else
                {
                    const auto current = model.read<W>(0x5c), previous = model.read<W>(0x64);
                    if (current != previous)
                        *lighting_stride = 1;
                    else
                    {
                        const auto word = model.field<std::uint16_t>(part, 4);
                        // 42A8A9 writes1 before42A8B5 writes4 for values>5.
                        if (word >= 2)
                            *lighting_stride = 1;
                        if (word < 2 || word > 5)
                            *lighting_stride = 4;
                    }
                }
                const bool specular = lighting_route == 2 && (model.field<std::uint8_t>(part, 2) & 3u);
                SGN_PROFILE_SCOPE("models.shade_42a320");
                shade_model(model, part, arena, identity, scratch, specular);
            }
            const auto current = cursor.count;
            const auto count = model.field<std::uint16_t>(part, 0x28);
            cursor.count = current + W(count); // 42A2F5 pointer-only publication, no capacity scan
        }
        const auto count = model.read<W>(0x24); // 42A2FB reload before increment
        captured = captured.plus(64);
        ++ordinal;
        if (ordinal >= count)
            break;
    } while (true);
}
W require_queue(const Context &context, std::span<const ModelDrawCommand> commands)
{
    if (const auto first = detail::first_queue_pose(context.draws, commands))
        return *first;
    throw SourceAllocationError(0x42af30, "source command span is not borrowed from this scene queue");
}
Model queued_model(const Context &, W);

// Same walk in both PC routines. The regular queue alone selects a
// lighting route using the updated LOD. Capture its light switch before
// the first queue word, but read rate/stride and model fields live.
void produce_model_queue(const Context &context, std::span<const ModelDrawCommand> commands,
                         const CameraState &camera, const CameraPresentationState &presentation,
                         const CameraLifecycle &lifecycle, const ViewMatrixArena &arena,
                         const CameraMatrix &identity, ProjectionParameters projection,
                         WorldPolygonFrame &frame, const W &rate, const SourceWorldFrameProduction *regular)
{
    auto pose = require_queue(context, commands);
    const bool enabled = regular && regular->lighting_enabled != 0;
    projection.clip_near = lifecycle.clip_near;
    for (const auto &command : commands)
    {
        const auto id = command.model_identity;
        if (!id)
            return;
        host_presentation::ModelPacketScope presentation_tag(frame, id);
        const auto model = queued_model(context, id);
        model.write(0xc, pose); // 42AF43 / 42AFCB, including rejected models
        pose += sizeof(ModelDrawCommand);
        W visibility;
        {
            SGN_PROFILE_SCOPE(regular ? "regular.classify_428040" : "background.classify_428040");
            visibility = classify_whole(model, camera, presentation, lifecycle, arena, identity, projection,
                                        frame.bound_matrix);
        }
        if (visibility == 1)
            continue;
        if (model.read<W>(0x58) && !visible_only_widened(model, camera, presentation, lifecycle, arena, identity,
                                                         projection, frame.bound_matrix))
            select_detail(model, camera, presentation, rate);
        unsigned route = 0;
        if (regular)
        {
            const auto slot = model.read<W>(0x5c); // 42AFE8 even with lighting disabled
            if (enabled && slot < 2)
                route = slot == 1 ? 1u : 2u;
        }
        const auto pair = visibility ? 0u : 2u;
        SGN_PROFILE_SCOPE(regular ? "regular.produce_42a260" : "background.produce_42a260");
        produce(model, camera, arena, identity, projection, visibility != 0, frame.model_view, frame.transformed,
                frame.packets[pair], frame.packets[pair + 1], route, regular ? &regular->split_setting : nullptr,
                regular ? &frame.lighting_stride : nullptr);
        ++frame.accepted_models;
    }
    if (regular)
        throw SourceAllocationError(0x42b020, "source regular queue has no reached terminator");
    throw SourceAllocationError(0x42af84, "source command queue has no reached terminator");
}
} // namespace
void produce_source_world_background_models_42af30(std::span<const ModelDrawCommand> commands,
                                                   const SceneResources &scene, const WorldModelDrawState &draws,
                                                   const SourceSpritePacketStorage &sprites, const CameraState &camera,
                                                   const CameraPresentationState &presentation,
                                                   const CameraLifecycle &lifecycle, const ViewMatrixArena &arena,
                                                   const CameraMatrix &identity, const ProjectionParameters &projection,
                                                   WorldPolygonFrame &frame, const W &rate)
{
    const Context context(scene, draws, sprites);
    produce_model_queue(context, commands, camera, presentation, lifecycle, arena, identity, projection,
                        frame, rate, nullptr);
}
void produce_source_world_sprite_unlit_42a260(const SceneResources &scene, const WorldModelDrawState &draws,
                                              const SourceSpritePacketStorage &sprites, const CameraState &camera,
                                              const ViewMatrixArena &arena, const CameraMatrix &identity,
                                              const ProjectionParameters &projection, bool clipped,
                                              WorldModelViewScratch &scratch, WorldTransformedVertexCursor &cursor,
                                              WorldPolygonProducerList &opaque, WorldPolygonProducerList &alpha)
{
    const Context context(scene, draws, sprites);
    const Model model(context);
    produce(model, camera, arena, identity, projection, clipped, scratch, cursor, opaque, alpha);
}

namespace
{
Model queued_model(const Context &context, W identity)
{
    if (identity == strip_model_identity)
    {
        const auto *binding = std::get_if<SceneStripBinding>(&context.scene.source_records()[1].descriptor);
        if (!binding || binding->owner != &context.platform->state().strip)
            throw SourceAllocationError(0x42af30, "source strip registry identity names another or native owner");
        return Model(context, context.bank.encode_address(binding->source_descriptor, 0));
    }
    if (identity == sprite_model_identity)
        return Model(context);
    if (identity >= 0x80000000u)
    {
        if (context.scene.models().size() >= 0x80000000ull)
            throw SourceAllocationError(0x42af30, "source model ids overlap generated allocation tokens");
        return Model(context, identity);
    }
    const auto handle = context.scene.models().resolve(identity);
    if (!handle)
        throw SourceAllocationError(0x42af90, "source queue model identity absent");
    return Model(context, context.scene.models().source_at(*handle));
}
void initialize_track_shading(const Context &context, SourceWorldFrameProduction w)
{
    if (w.lighting_enabled == 1 || w.frame.low_quality_initialized == 1)
        return;
    const auto incoming = w.frame.active_track; // 42AD89 before stores, no dereference
    w.frame.low_quality_initialized = 1;
    w.frame.lighting_stride = 1;
    const Model model(context, incoming);
    auto captured = model.field_pointer(0x48).plus(64);
    W ordinal = 1;
    if (model.read<W>(0x24) <= ordinal)
        return;
    do
    {
        const auto part = model.part(captured).location;
        if (model.field<std::uint8_t>(part, 2) & 4u)
            shade_model(model, part, w.matrices, w.identity, w.frame.model_view, false);
        const auto count = model.read<W>(0x24);
        captured = captured.plus(64);
        ++ordinal;
        if (ordinal >= count)
            break;
    } while (true);
}
} // namespace
void produce_source_world_sky_42ad30(const ModelDrawCommand &command, SourceWorldFrameProduction w)
{
    const Context context(w.scene, w.draws, w.sprites);
    const auto pose = require_queue(context, {&command, 1});
    const auto captured = command.model_identity;
    w.lifecycle.clip_far = std::bit_cast<float>(0x4a989680u); // before model+0C, even bad pointer
    const auto model = queued_model(context, captured);
    model.write(0xc, pose);
    begin_world_polygon_group(w.frame, 0);
    auto projection = w.projection;
    projection.clip_near = w.lifecycle.clip_near;
    produce(model, w.camera, w.matrices, w.identity, projection, true, w.frame.model_view, w.frame.transformed,
            w.frame.packets[0], w.frame.packets[1]);
    finish_world_polygon_group(w.frame, 0);
}
void produce_source_world_track_parts_42add0(SourceWorldFrameProduction w)
{
    const Context context(w.scene, w.draws, w.sprites);
    initialize_track_shading(context, w);
    const Model model(context, w.frame.active_track); // independent61C52C capture
    const auto enabled = w.lighting_enabled;
    auto captured = model.field_pointer(0x48).plus(64); // base LOD0, not current5C
    bool shading = false, specular = false;
    if (enabled == 1 && w.rate == 100)
    {
        if (w.split_setting)
            w.frame.lighting_stride = 1;
        else
        {
            const auto current = model.read<W>(0x5c), previous = model.read<W>(0x64);
            w.frame.lighting_stride = current == previous ? 4u : 1u;
        }
        shading = true;
        specular = w.quality == 1;
    }
    else
        w.quality = 0;
    W ordinal = 1;
    const auto initial_count = model.read<W>(0x24);
    model.write(0xc, 0x4864e8u); // 42AE39 even count0/1
    if (initial_count <= ordinal)
        return;
    auto projection = w.projection;
    projection.clip_near = w.lifecycle.clip_near;
    do
    {
        const auto checked = model.part(captured);
        const auto &part = checked.location;
        if (model.field<std::uint16_t>(part) == 1)
        {
            // 428040 deliberately reads current5C's corresponding part.
            const auto visibility = classify_whole(model, w.camera, w.presentation, w.lifecycle, w.matrices, w.identity,
                                                   projection, w.frame.bound_matrix, ordinal);
            if (visibility == 1)
            {
                const auto flags = model.field<std::uint8_t>(part, 2);
                context.write(part, 2, static_cast<std::uint8_t>(flags | 0x10u));
            }
            else
            {
                const auto flags = model.field<std::uint16_t>(part, 2);
                context.write(part, 2, static_cast<std::uint16_t>(flags & 0xffefu));
                const auto local = local_camera(model, checked, w.camera, w.matrices, w.identity, w.frame.model_view);
                model_view(model, &checked, w.camera, w.matrices, w.identity, w.frame.model_view.model_view, &local);
                const bool clipped = visibility != 0;
                const auto pair = clipped ? 0u : 2u;
                transform_vertices(model, part, projection, clipped, w.frame.model_view, w.frame.transformed);
                emit_part(model, part, w.frame.model_view, w.frame.transformed, clipped, w.frame.packets[pair],
                          w.frame.packets[pair + 1]);
                if (shading)
                {
                    const auto live_flags = model.field<std::uint16_t>(part, 2);
                    if (live_flags & 4u)
                        shade_model(model, part, w.matrices, w.identity, w.frame.model_view,
                                    specular && (live_flags & 3u));
                }
                const auto current = w.frame.transformed.count;
                const auto vertices = model.field<std::uint16_t>(part, 0x28);
                const auto accepted = w.frame.accepted_models + 1u;
                w.frame.transformed.count = current + W(vertices);
                w.frame.accepted_models = accepted;
            }
        }
        const auto count = model.read<W>(0x24);
        captured = captured.plus(64);
        ++ordinal;
        if (ordinal >= count)
            break;
    } while (true);
}
void produce_source_world_regular_models_42af90(std::span<const ModelDrawCommand> commands,
                                                SourceWorldFrameProduction w)
{
    const Context context(w.scene, w.draws, w.sprites);
    produce_model_queue(context, commands, w.camera, w.presentation, w.lifecycle, w.matrices, w.identity,
                        w.projection, w.frame, w.rate, &w);
}
void produce_source_world_frame_42b040(SourceWorldFrameProduction w)
{
    if (&w.scene.models() != &w.models)
        throw SourceAllocationError(0x42b040, "source world frame belongs to another Models owner");
    const auto ticket = capture_world_polygon_level(w.frame);
    validate_world_polygon_level(w.frame, ticket);
    const Context context(w.scene, w.draws, w.sprites);
    const auto &vertices = w.frame.transformed.allocation.source_binding();
    if (vertices.bank != &context.bank || vertices.platform.lock() != context.platform)
        throw SourceAllocationError(0x42b040, "source frame vertices belong to another Session platform");
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE && !defined(SGN_WORLD_X87_REFERENCE)
    const auto &state = context.platform->state();
    SplitModelsScope views(w.split_setting == 3 || w.split_setting == 4, state.outer.render_counter,
                            state.controls.current);
#endif
    try
    {
        SourceWorldTrackContext track(w.scene, w.draws, w.sprites);
        auto &frame = w.frame;
        auto &background = w.draws.background.records;
        prepare_source_track_initial_view(track, w.camera, w.matrices, w.identity, w.frame_world_view,
                                          frame.accepted_models);
        reset_world_polygon_groups(frame);
        begin_world_polygon_group(frame, 1);
        // 42B06C's queue input is independent of636448 used for the initial view
        // and base part. Preserve this source distinction; NULL rejects at its write.
        const auto incoming = queued_model(context, background[0].model_identity);
        incoming.write(0xc, source_draw_pose_reference(w.draws, background[0].pose));
        if (!incoming.pmd)
            throw SourceAllocationError(0x42ac70, "track producer requires actual PMD metadata");
        const auto input = SourceTrackModelPointer::captured_source(*incoming.pmd, *incoming.captured_pmd_descriptor);
        auto projection = w.projection;
        projection.clip_near = w.lifecycle.clip_near;
        {
#if defined(__VITA__)
            vita::RenderTimer base_timer(vita::render_statistics.base_us);
#endif
            SGN_PROFILE_SCOPE("world.track_base_42ac70");
            track.produce_base_prefix_42ac70(input, w.camera, w.lifecycle, w.matrices, w.identity,
                                             w.presentation.planes, projection, frame, w.animations);
        }
        host_presentation::pass_yield_point(); // NEW HOST (R33): may present one interpolated frame, no source work
        finish_world_polygon_group(frame, 1);
        frame.remaining_first = frame.transformed.count;
        {
            SGN_PROFILE_SCOPE("world.sky_42ad30");
            produce_source_world_sky_42ad30(background[1], w);
        }
        w.lifecycle.clip_far = std::bit_cast<float>(0x48f42400u);
        begin_world_polygon_group(frame, 2);
        {
#if defined(__VITA__)
            vita::RenderTimer background_timer(vita::render_statistics.background_us);
#endif
            SGN_PROFILE_SCOPE("world.background_models_42af30");
            produce_source_world_background_models_42af30(std::span(background).subspan(2), w.scene, w.draws, w.sprites,
                                                          w.camera, w.presentation, w.lifecycle, w.matrices, w.identity,
                                                          projection, frame, w.rate);
        }
        {
#if defined(__VITA__)
            vita::RenderTimer parts_timer(vita::render_statistics.parts_us);
#endif
            SGN_PROFILE_SCOPE("world.track_parts_42add0");
            if (w.rate >= 25)
                produce_source_world_track_parts_42add0(w);
        }
        host_presentation::pass_yield_point(); // NEW HOST (R33): may present one interpolated frame, no source work
        finish_world_polygon_group(frame, 2);
        begin_world_polygon_group(frame, 3);
        {
#if defined(__VITA__)
            vita::RenderTimer models_timer(vita::render_statistics.models_us);
#endif
            SGN_PROFILE_SCOPE("world.regular_models_42af90");
            produce_source_world_regular_models_42af90(w.draws.regular.records, w);
        }
        host_presentation::pass_yield_point(); // NEW HOST (R33): may present one interpolated frame, no source work
        finish_world_polygon_group(frame, 3);
        const auto track_handle = w.scene.model_handle(3), sky_handle = w.scene.model_handle(2);
        if (!track_handle || !sky_handle)
            throw SourceAllocationError(0x42b740, "source seed model registry incomplete");
        {
            SGN_PROFILE_SCOPE("world.seed_models");
            seed_world_model_draws(w.draws, w.models, *track_handle, *sky_handle, w.sprites, w.ground_level,
                                   w.scene_mode, w.matrices, &w.scene);
        }
        publish_world_polygon_totals(frame);
    }
    catch (...)
    {
        detach_world_polygon_level(w.frame);
        throw;
    }
}
} // namespace sgn::retail
