#if defined(__VITA__)
#include "sgn/vita_race_view.hpp"
#include "vita_vertex_packet.hpp"
#include "vita_gpu_world.hpp"
#include "sgn/polygon_device_context.hpp"
#include "gl/vita_draw_list.hpp"
#include "vita_indexed_run.hpp"
#include "source_pmd_polygon_visibility.hpp"
#include "gl/vita_render_statistics.hpp"
#endif
#include "sgn/source_world_submission.hpp"
#if defined(SGN_VITA_SPLIT_TEST)
#include "../../test/race_sweep.hpp"
#endif
#include "sgn/host_presentation.hpp"
#include "sgn/retail_frontend_state.hpp"
#include "sgn/race_session.hpp"
#include "sgn/scene_resources.hpp"
#include "sgn/source_submission_strip_table.hpp"
#include "sgn/gpu_world.hpp" //NEW host rendering (gpu_world R19)
#include "sgn/source_bank_read_memo.hpp"
#include "sgn/host_profiler.hpp"
#include <cstring>
#include <limits>
#include <optional>
#include <array>
#include <utility>

extern "C" void sgn_source_submit_sky_4333e9(void *, const void *, const void *, const void *) noexcept;
extern "C" void sgn_source_submit_opaque_4335e8(void *, const void *, const void *, const void *) noexcept;
extern "C" void sgn_source_submit_specular_4337fc(void *, const void *, const void *, const void *) noexcept;
extern "C" void sgn_source_submit_multi_433dd3(void *, const void *, const void *, const void *) noexcept;
extern "C" void sgn_source_submit_alpha_433b07(void *, const void *, const void *, const void *, std::uint32_t,
                                               std::uint32_t) noexcept;

namespace sgn::retail
{
namespace
{
using W = std::uint32_t;
using Route = PolygonSubmissionRoute;
void require(bool condition, W site, const char *reason)
{
    if (!condition)
        throw SourceAllocationError(site, reason);
}
std::size_t sum(std::size_t a, std::size_t b)
{
    require(b <= std::numeric_limits<std::size_t>::max() - a, 0x433f40, "submission host size overflow");
    return a + b;
}
std::size_t product(std::size_t a, std::size_t b)
{
    require(a == 0 || b <= std::numeric_limits<std::size_t>::max() / a, 0x433f40, "submission host product overflow");
    return a * b;
}
// Only submission scratch grows. Retained words survive; appended undefined
// source scratch is initialized under the existing NEW HOST zero policy.
template <class T>
void grow(std::vector<T> &target, std::size_t needed, PolygonSubmissionState &state, PolygonSubmissionBudget budget)
{
    if (needed <= target.size())
        return;
    require(needed <= target.max_size(), 0x433f40, "source submission scratch exceeds host vector extent");
    const auto old = sum(product(sum(state.indexed_vertices.size(), state.alpha_vertices.size()), 40),
                         product(state.indices.size(), 2));
    const auto added = product(needed - target.size(), sizeof(T));
    require(sum(old, added) <= budget.retained_payload_bytes, 0x433f40,
            "source submission retained scratch budget exceeded");
    require(sum(old, product(needed, sizeof(T))) <= budget.transaction_payload_bytes, 0x433f40,
            "source submission scratch transaction budget exceeded");
    target.resize(needed);
}
class Invocation
{
    SourceWorldSubmissionContext &c_;
    std::shared_ptr<RaceSessionPlatform> platform_;
    WorldPolygonFrameTicket ticket_;
    RaceSessionState *state_{};
    SourceAllocationBank *bank_{};
    std::optional<std::uint64_t> material_generation_;
    std::size_t visits_{};
#if defined(__VITA__)
    // The local packet run holds the same lease until a renderer callback.
    // Never carry this validation through a callback or another invocation.
    bool lease_checked_{};
#if !SGN_SOURCE_PROVENANCE
    std::optional<SourceAllocationBank::PacketReader> reader_;
#endif
#endif
    // NEW host performance (perf_world R19). One Invocation is one synchronous
    // submission: it reads source packets/PMD/vertex payloads and issues sink
    // (renderer capture) calls only. Nothing allocates or releases bank storage
    // or stores opaque transport words, and address tokens are never recycled,
    // so a token decodes to the same location for the whole invocation and the
    // memo returns exactly what the uncached bank calls returned. Each memo
    // performs the full uncached admission the first time it is reached.
    std::optional<SourceBankReadMemo> memo_;
    struct Decoded
    {
        std::uint32_t token{};
        bool valid{};
#if SGN_SOURCE_PROVENANCE
        SourceAddressLocation location;
#else
        std::span<const std::uint8_t> payload;
#endif
    };
    std::array<Decoded, 64> decoded_{};
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
    // Index and header tokens normally change on every polygon. Keep the two
    // shared arrays out of that stream, still scoped to this synchronous pass.
    struct ArrayRows
    {
        W attribute_token{}, vertex_token{};
        detail::PmdPolygonRows<16> attributes;
        detail::PmdPolygonRows<32> vertices;
    } rows_;
#endif

  public:
#if defined(__VITA__)
    unsigned visible_world_polygons{};
#if !SGN_SOURCE_PROVENANCE
    vita::GeometryInput selected{};
    W previous_attrs{}, previous_verts{};
    bool previous_inside{}, previous_color{};
    vita::GeometryInput cached{};
    vita::GeometryInput geometry(W attrs, W verts, bool inside, bool color)
    {
        if (!vita::gpu_pass || (!inside && !color)) return {};
        if (previous_attrs == attrs && previous_verts == verts &&
            previous_inside == inside && previous_color == color) return cached;
        previous_attrs = attrs;
        previous_verts = verts;
        previous_inside = inside;
        previous_color = color;
        cached = {};
        // Clipped and inside faces can reference the same base-track token.
        // Generated clip intersections always consume the CPU clip-space rows.
        if (inside)
            cached.mesh = vita::gpu_pass->models.lookup(vertex_rows(verts).row(0));
        if (color && (!cached.mesh || !cached.mesh->track))
        {
            const auto *lights = vita::gpu_pass->lamps.lookup(attribute_rows(attrs).row(0));
            if (lights && lights->rows) cached.light = lights;
        }
        return cached;
    }
    void select(vita::GeometryInput next)
    {
        if (!vita::gpu_pass || (stream->current_geometry && selected == next)) return;
        auto &state = stream->world_states.emplace_back();
        state.view = vita::gpu_pass->view;
        if (next.mesh)
        {
            state.matrix = next.mesh->matrix;
            state.transformed = true;
            state.base_track = next.mesh->track;
        }
        if (next.light)
        {
            state.lights = next.light->data;
            state.lit = true;
        }
        stream->current_geometry = unsigned(stream->world_states.size());
        selected = next;
    }
    void account(std::size_t n) const noexcept
    {
        if (auto *pass = vita::gpu_pass)
        {
            pass->projected += n;
            if (selected.mesh)
                (selected.mesh->track ? pass->spatial : pass->objects) += n;
            if (selected.light) pass->lit += n;
        }
    }
    ~Invocation() { if (stream) stream->current_geometry = 0; }
#endif
    // Only during an immutable native submission. Addresses, never UV
    // values, are shared across material changes. Animation stays live.
    std::array<const void *, 256> motion_uv{};
    const std::array<W,5> *borrow_list(WorldPolygonPacketPointer::SourceRun &run, W count)
    {
        if (!stream || !count || visits_ > c_.budget.packet_visits ||
            count > c_.budget.packet_visits - visits_ || host_presentation::collection_enabled()) return nullptr;
        if (!lease_checked_)
        {
            validate_world_polygon_level(state().polygon_frame, ticket_);
            lease_checked_ = true;
        }
        run.require_source_platform(platform_);
        auto records = run.native_records(count);
        if (records.empty()) return nullptr;
        visits_ += count;
        return records.data();
    }
    vita::DrawList *stream{};
#endif
    explicit Invocation(SourceWorldSubmissionContext &c) : c_(c), platform_(c.frontend.shared_platform())
    {
        require(platform_ && platform_->source_construction_only_entry(), 0x433f40,
                "submission requires actual source platform");
        platform_->require_owner_thread();
        c_.frames.require_source_frontend(c_.frontend);
        state_ = &platform_->state();
        bank_ = &platform_->source_allocations();
        ticket_ = capture_world_polygon_level(state().polygon_frame);
        validate_world_polygon_level(state().polygon_frame, ticket_);
        memo_.emplace(*bank_);
#if defined(__VITA__)
        if (c.native_device) stream = c.native_device->vita_list();
#if !SGN_SOURCE_PROVENANCE
        if (vita::gpu_pass && !stream)
            throw std::runtime_error("Missing native GXM world stream");
        if (stream) reader_.emplace(*bank_);
#endif
#endif
    }
    SourceBankReadMemo &memo()
    {
        return *memo_;
    }
    // == platform_->source_allocations().decode_address(token); the reference
    // stays valid until the next decode() call.
    const Decoded &decode(W token)
    {
        auto &entry = decoded_[token & 63u];
        if (entry.valid && entry.token == token)
            return entry;
#if SGN_SOURCE_PROVENANCE
        entry.location = bank_->decode_address(token);
#else
#if defined(__VITA__)
        if (reader_) entry.payload = reader_->bytes(token);
        else
#endif
            entry.payload = bank_->address_bytes(token);
#endif
        entry.token = token;
        entry.valid = true;
        return entry;
    }
#if !SGN_SOURCE_PROVENANCE
    std::span<const std::uint8_t> remaining(W token)
    {
#if defined(__VITA__)
        // The bank has a direct cache of validated spans shared with
        // clipping. Skip the second per-invocation hash for native lists.
        if (reader_) return reader_->bytes(token);
#endif
        return decode(token).payload;
    }
#if defined(__VITA__)
    detail::PmdPolygonRows<16> attribute_rows(W token)
    {
        if (!token || token != rows_.attribute_token)
        {
            rows_.attributes = {remaining(token), 0};
            rows_.attribute_token = token;
        }
        return rows_.attributes;
    }
    detail::PmdPolygonRows<32> vertex_rows(W token)
    {
        if (!token || token != rows_.vertex_token)
        {
            rows_.vertices = {remaining(token), 0};
            rows_.vertex_token = token;
        }
        return rows_.vertices;
    }
#endif
#endif
    RaceSessionState &state()
    {
        return *state_;
    }
    const std::shared_ptr<RaceSessionPlatform> &platform() const
    {
        return platform_;
    }
    PolygonSubmissionState &scratch()
    {
        return c_.scratch;
    }
    PolygonSubmissionSink &sink()
    {
#if defined(__VITA__)
        if (stream) return *c_.native_device;
        lease_checked_ = false;
#endif
        return c_.sink;
    }
    void visit(WorldPolygonPacketPointer::SourceRun &p)
    {
        require(visits_ < c_.budget.packet_visits, 0x433f40, "source submission packet visit budget exceeded");
        ++visits_;
#if defined(__VITA__)
        if (!lease_checked_)
        {
            validate_world_polygon_level(state().polygon_frame, ticket_);
            lease_checked_ = true;
        }
#else
        validate_world_polygon_level(state().polygon_frame, ticket_);
#endif
        p.require_source_platform(platform_);
    }
    void check_scratch()
    {
        const auto frame = c_.frames.borrow_loading_frame();
        require(&frame.submission == &c_.scratch, 0x433f40, "source submission has foreign scratch owner");
    }
    const PolygonSubmissionMaterial &material(W id, W site)
    {
        // Both objects are immovable throughout the synchronous draw. Recheck
        // their binding on the first material and after a table reset. Records
        // themselves stay live across the sink's SetTexture callback.
        const auto &materials = c_.materials.names.materials;
        if (material_generation_ != materials.generation())
        {
            const auto frame = c_.frames.borrow_loading_frame();
            const auto actual = materials.active_materials();
            require(&frame.submission == &c_.scratch && frame.quads.materials.data() == actual.data() &&
                        frame.quads.materials.size() == actual.size(),
                    site, "source submission has foreign material/scratch owners");
            material_generation_ = materials.generation();
        }
        // Source indexes all255 physical records; it does not gate this read
        // on the loader cursor or6243BC. Record255 reaches adjacent globals.
        require(id < PhysicalMaterialStorage::capacity, site,
                "source material read reaches unrepresented adjacent globals");
        return c_.materials.names.materials.record(id);
    }
    W sky_base()
    {
        return c_.materials.names.sky_material_base;
    }
    W depth_capability()
    {
        return c_.frames.capabilities().depth;
    }
    W multitexture_capability()
    {
        return c_.frames.capabilities().multitexture;
    }
    const std::uint8_t *bytes(W token, std::uint64_t offset, std::size_t length, W site)
    {
#if SGN_SOURCE_PROVENANCE
        const auto &entry = decode(token);
        const auto size = memo().size(entry.location.allocation);
        const auto at = std::uint64_t(entry.location.offset) + offset;
        require(at <= size && length <= size - at, site, "source submission pointer leaves actual allocation");
        return memo().readable(entry.location.allocation, static_cast<W>(at), static_cast<W>(length), site).data();
#else
        const auto data = remaining(token);
        const auto size = data.size();
        require(offset <= size && length <= size - offset, site, "source submission pointer leaves actual allocation");
        return data.data() + offset;
#endif
    }
    template <class T> T read(W token, std::uint64_t offset, W site)
    {
        T value;
        std::memcpy(&value, bytes(token, offset, sizeof(T), site), sizeof(T));
        return value;
    }
    std::uint16_t index(W token, W ordinal, W site)
    {
        if (token == 0x6244a8)
        {
            const auto &values = state().polygon_frame.clip.sequential_indices;
            require(ordinal < values.size(), site, "source sequential index exceeds16-word owner");
            return values[ordinal];
        }
        return read<std::uint16_t>(token, std::uint64_t(ordinal) * 2, site);
    }
    PolygonSubmissionVertex &output(bool alpha, std::size_t at)
    {
        auto &target = alpha ? c_.scratch.alpha_vertices : c_.scratch.indexed_vertices;
        grow(target, sum(at, 1), c_.scratch, c_.budget);
        return target[at];
    }
    void append_fan(W first, W count, std::size_t &written)
    {
        if (count < 3)
            return;
        auto &indices = scratch().indices;
        const std::size_t words = (count - 2u) * 3u;
        auto *dest = written <= indices.size() && words <= indices.size() - written
                         ? indices.data() + written : nullptr;
#if defined(__VITA__)
        if (stream) dest = stream->indices(written,words);
#endif
        if (dest)
        {
            for (W corner = 2; corner < count; ++corner)
            {
                *dest++ = static_cast<std::uint16_t>(first);
                *dest++ = static_cast<std::uint16_t>(first + corner - 1u);
                *dest++ = static_cast<std::uint16_t>(first + corner);
            }
            written += words;
            return;
        }
        // On first growth, publish one WORD at a time so an exceeded budget
        // leaves exactly the source prefix of the triangle in scratch.
        for (W corner = 2; corner < count; ++corner)
            for (W value : {first, first + corner - 1u, first + corner})
            {
                grow(indices, sum(written, 1), c_.scratch, c_.budget);
                indices[written++] = static_cast<std::uint16_t>(value);
            }
    }
    void draw_indexed(std::size_t vertices, std::size_t indices, W site)
    {
#if defined(__VITA__)
        if (stream) {
#if !SGN_SOURCE_PROVENANCE
            account(vertices);
#endif
            c_.native_device->submit_vita_world(vertices,indices,false,state().viewport);
            return;
        }
#endif
        require(vertices <= c_.scratch.indexed_vertices.size() && indices <= c_.scratch.indices.size(), site,
                "submission scratch changed during source draw");
        sink().draw_indexed(4, 0x2c4, std::span(c_.scratch.indexed_vertices).first(vertices),
                             std::span(c_.scratch.indices).first(indices), 0x1c, state().viewport);
    }
    void draw_alpha(W count)
    {
#if defined(__VITA__)
        if (stream) {
#if !SGN_SOURCE_PROVENANCE
            account(count);
#endif
            c_.native_device->submit_vita_world(count,0,true,state().viewport);
            return;
        }
#endif
        require(count <= c_.scratch.alpha_vertices.size(), 0x433b7c, "source alpha scratch count outside owner");
        sink().draw(5, 0x2c4, std::span(c_.scratch.alpha_vertices).first(count), 0x1c, state().viewport);
    }
    void depth()
    {
        if (depth_capability() == 0)
            return;
        sink().set_render_state(23, 7);
        sink().set_render_state(7, 1);
        auto &s = scratch();
        s.depth_scale_bits = 0x43000000;
        s.depth_enabled = 1;
        s.depth_write = 1;
        s.depth_other = 0;
    }
    void specular(bool enabled)
    {
        if (state().view_quality.legacy_driver_restriction == 1)
            return;
        scratch().specular_enabled = enabled ? 1u : 0u;
        sink().set_render_state(29, enabled ? 1u : 0u);
        sink().set_render_state(24, enabled ? 1u : 160u);
    }
    void sky_begin()
    {
        const auto code = sink().set_render_state(23, 8);
        if (code != 0)
        {
            const char *description = c_.failure.describe_error_422690(code);
            c_.failure.exit_44e4a0(description);
        }
    }
};
// A native draw list has no external sink callbacks. Admit this contiguous
// packet range once, then consume its five-word records without rebuilding a
// checked pointer for each lane. The original cursor handles short ranges,
// diagnostic tags, observers and the non-native capture path.
class PacketCursor
{
    Invocation &in_;
    WorldPolygonPacketPointer::SourceRun checked_;
#if defined(__VITA__)
    const std::array<W,5> *row_;
#endif
public:
    PacketCursor(Invocation &in, WorldPolygonPacketPointer &p, W count)
        : in_(in), checked_(p)
#if defined(__VITA__)
        , row_(in.borrow_list(checked_, count))
#endif
    { (void)count; }
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
    const vita::IndexedPacket *native() const noexcept { return row_; }
#endif
    void visit()
    {
#if defined(__VITA__)
        if (row_) return;
#endif
        in_.visit(checked_);
    }
    W source_word(unsigned lane)
    {
#if defined(__VITA__)
        if (row_) return (*row_)[lane];
#endif
        return checked_.source_word(lane);
    }
    void advance()
    {
#if defined(__VITA__)
        if (row_) { ++row_; return; }
#endif
        checked_.advance();
    }
    const WorldPolygonPacketPointer &pointer() const noexcept { return checked_.pointer(); }
};

// Captured source pointer metadata, never a native TextureMotion record.
class Motion
{
    using Pointer = std::variant<SourcePmdLocation, SourceSceneStaticPointer>;
    std::optional<Pointer> track_;
    W offset_{}, sky_{};
    mutable const void *track_uv_{};

  public:
    static Motion sky(W index)
    {
        Motion p;
        p.sky_ = index;
        return p;
    }
    static Motion track(Invocation &in, W index)
    {
        Motion p;
        p.offset_ = index * 20u;
#if defined(__VITA__)
        if (in.stream && index < in.motion_uv.size())
        {
            p.track_uv_ = in.motion_uv[index];
            if (p.track_uv_) return p;
        }
#endif
        p.track_ = in.platform()->source_scene_resources().models().source_loading_state().track.texture_motion;
        return p;
    }
    const void *uv(Invocation &in, W site) const
    {
        if (track_uv_) return track_uv_;
        if (!track_)
        {
            const auto &sky = in.state().texture_animation.sky;
            if (sky_ < sky.size())
                return &sky[sky_].u;
            // 4333A1..4333A9 addresses 577660+20*(id-[583590]) with no bound; the
            // UV pair is read at +4/+8 (433402/43340D). Records past the two sky
            // records overlap the next retained owner, 577688 LevelCurveTables::
            // far_clip (256 floats). Read that same owner, as the original does.
            const auto &clip_table = in.state().curves.far_clip;
            const std::uint64_t byte = std::uint64_t(sky_) * 20u + 4u; // from 577660
            require(byte >= 0x28u && (byte - 0x28u) / 4u + 2u <= clip_table.size(), site,
                    "source sky UV read leaves the 577660/577688 owners");
            return &clip_table[static_cast<std::size_t>((byte - 0x28u) / 4u)];
        }
        const auto *p = std::get_if<SourcePmdLocation>(&*track_);
        require(p != nullptr, site, "source static624488 motion bytes are not represented");
        auto &bank = in.memo();
        const auto size = bank.size(p->allocation); //== allocation_size
        const auto at = std::uint64_t(p->offset) + offset_ + 4u;
        require(at <= size && 8u <= size - at, site, "source motion UV read leaves actual PMD allocation");
        // The material captures this address until the next texture change.
        // Retain the checked pointer so each corner reads the live UV values.
        track_uv_ = bank.readable(p->allocation, static_cast<W>(at), 8, site).data();
#if defined(__VITA__)
        if (in.stream && offset_ % 20u == 0 && offset_ / 20u < in.motion_uv.size())
            in.motion_uv[offset_ / 20u] = track_uv_;
#endif
        return track_uv_;
    }
};
struct CornerSites
{
    W index, vertex_index, attribute, vertex, motion;
};
CornerSites corner_sites(Route route)
{
    switch (route)
    {
    case Route::sky:
        return {0x4333cd, 0x4333e0, 0x433405, 0x4333e9, 0x433402};
    case Route::opaque:
        return {0x4335cc, 0x4335df, 0x4335e8, 0x4335ea, 0x433603};
    case Route::specular:
        return {0x4337e0, 0x4337f3, 0x4337fc, 0x4337fe, 0x433817};
    case Route::multitexture:
        return {0x433db7, 0x433dca, 0x433de7, 0x433dd3, 0};
    case Route::alpha:
        return {0x433aed, 0x433afe, 0x433b07, 0x433b09, 0x433b21};
    default:
        throw SourceAllocationError(0x433f40, "unknown source corner route");
    }
}
struct IndexedSites
{
    W material_id, count, primary, motion_index, flush, final_flush;
};
IndexedSites indexed_sites(Route route)
{
    switch (route)
    {
    case Route::sky:
        return {0x433305, 0x4333b7, 0x433382, 0, 0x433359, 0x4334a4};
    case Route::opaque:
        return {0x433509, 0x4335b8, 0x43358a, 0x43359a, 0x43355e, 0x4336ab};
    case Route::specular:
        return {0x43371b, 0x4337ca, 0x43379c, 0x4337ac, 0x433770, 0x4338c5};
    case Route::multitexture:
        return {0x433d07, 0x433da1, 0x433d84, 0, 0x433d5b, 0x433e9d};
    default:
        throw SourceAllocationError(0x433f40, "unknown source indexed route");
    }
}
// Each packet holds three stable input pointers throughout its corner loop.
struct PacketInput
{
    W token;
#if !SGN_SOURCE_PROVENANCE
    std::span<const std::uint8_t> payload{};
#endif
    const void *field(Invocation &in, W offset, W size, W site)
    {
#if SGN_SOURCE_PROVENANCE
        return in.bytes(token, offset, size, site);
#else
        if (!payload.data())
            payload = in.remaining(token);
        require(offset <= payload.size() && size <= payload.size() - offset, site,
                "source submission pointer leaves actual allocation");
        return payload.data() + offset;
#endif
    }
    std::uint16_t word(Invocation &in, W offset, W site)
    {
        std::uint16_t value;
        std::memcpy(&value, field(in, offset, sizeof(value), site), sizeof(value));
        return value;
    }
};

struct PacketCorners
{
    PacketInput attributes, vertices, indices;
};

// Select the writer once for the packet. Only input ordinals and source
// attributes vary between corners. A motion address is borrowed at its first
// source read and the writer still reads the live UV values at each corner.
template <Route route>
void write_corners(Invocation &in, PacketCorners &packet, W count, std::size_t base,
                   const Motion *motion, W mode = 0, W alpha = 0)
{
    const auto sites = corner_sites(route);
    const void *uv = nullptr;
    auto &target = route == Route::alpha ? in.scratch().alpha_vertices : in.scratch().indexed_vertices;
    auto *retained = base <= target.size() && count <= target.size() - base ? target.data() + base : nullptr;
#if defined(__VITA__)
    if (in.stream) retained = in.stream->vertices(base,count);
#endif
    const auto emit = [&](PolygonSubmissionVertex &destination, const void *attribute, const void *vertex) {
#if defined(__VITA__)
        if constexpr (route != Route::multitexture)
            if (!uv)
            {
                require(motion != nullptr, sites.motion, "source submission lacks its captured motion pointer");
                uv = motion->uv(in, sites.motion);
            }
#if !SGN_SOURCE_PROVENANCE
        if constexpr (route != Route::sky)
        {
            std::uint16_t index;
            std::memcpy(&index, static_cast<const std::uint8_t *>(attribute)+8, 2);
            in.selected.write<route>(destination.words.data(), attribute, vertex, index, uv, mode, alpha);
            return;
        }
#endif
        vita::packet::write<route>(destination.words.data(), attribute, vertex, uv, mode, alpha);
#else
        if constexpr (route == Route::multitexture)
            sgn_source_submit_multi_433dd3(&destination, attribute, vertex, nullptr);
        else
        {
            if (!uv)
            {
                require(motion != nullptr, sites.motion, "source submission lacks its captured motion pointer");
                uv = motion->uv(in, sites.motion);
            }
            if constexpr (route == Route::sky)
                sgn_source_submit_sky_4333e9(&destination, attribute, vertex, uv);
            else if constexpr (route == Route::opaque)
                sgn_source_submit_opaque_4335e8(&destination, attribute, vertex, uv);
            else if constexpr (route == Route::specular)
                sgn_source_submit_specular_4337fc(&destination, attribute, vertex, uv);
            else
                sgn_source_submit_alpha_433b07(&destination, attribute, vertex, uv, mode, alpha);
        }
#endif
    };
    W i = 0;
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
    // Complete rows can be read directly until the next sink call. A short
    // row resumes the field reader at that corner, after all preceding writes.
    if (retained && count && (route != Route::alpha || count < source_submission_detail::strip.size()))
    {
        const auto &sequential = in.state().polygon_frame.clip.sequential_indices;
        const auto indices = packet.indices.token == 0x6244a8
            ? std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t *>(sequential.data()),
                                            sequential.size() * sizeof(sequential[0]))
            : in.remaining(packet.indices.token);
        if (count <= indices.size() / sizeof(std::uint16_t))
        {
            const auto attributes = in.attribute_rows(packet.attributes.token);
            detail::PmdPolygonRows<32> vertices;
            for (; i < count; ++i)
            {
                const W ordinal = route == Route::alpha ? source_submission_detail::strip[count][i] : i;
                std::uint16_t attribute_index, vertex_index;
                std::memcpy(&attribute_index, indices.data() + ordinal * 2u, sizeof(attribute_index));
                const auto *a = attributes.row(attribute_index);
                if (!a)
                    break;
                std::memcpy(&vertex_index, a + 8, sizeof(vertex_index));
                if (i == 0)
                    vertices = in.vertex_rows(packet.vertices.token);
                const auto *v = vertices.row(vertex_index);
                if (!v)
                    break;
                emit(retained[i], a, v);
            }
        }
    }
#endif
    for (; i < count; ++i)
    {
        const W ordinal = route == Route::alpha ? source_submission_detail::strip_index(count, i) : i;
        const auto attribute_index = packet.indices.token == 0x6244a8
            ? in.index(packet.indices.token, ordinal, sites.index)
            : packet.indices.word(in, ordinal * 2u, sites.index);
        const W offset = W(attribute_index) * 16u;
        const auto vertex_index = packet.attributes.word(in, offset + 8, sites.vertex_index);
        const auto *a = packet.attributes.field(in, offset, route == Route::sky ? 8u : 16u, sites.attribute);
        const auto *v = packet.vertices.field(in, W(vertex_index) * 32u, 32, sites.vertex);
        auto &destination = retained ? retained[i] : in.output(route == Route::alpha, base + i);
        emit(destination, a, v);
    }
}
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
// Keep owner validation, motion capture and device calls here. The PMD
// loop has no dependency on the frontend, graphics API or desktop backend.
template<Route route> struct NativeIndexed
{
    Invocation &in;
    const IndexedSites sites;
    const bool inside;
    Motion captured{};

    const std::uint8_t *header(W token)
    {
        const auto bytes = in.remaining(token);
        require(bytes.size() >= 2, sites.material_id, "source submission pointer leaves actual allocation");
        return bytes.data();
    }
    auto corners(W token) { return in.remaining(token); }
    auto attribute_rows(W token) { return in.attribute_rows(token); }
    auto vertex_rows(W token) { return in.vertex_rows(token); }
    vita::GeometryInput geometry(W attrs, W verts)
    {
        if constexpr (route == Route::sky) return {};
        return in.geometry(attrs,verts,inside,route != Route::opaque);
    }
    auto selected() const { return in.selected; }
    void select(vita::GeometryInput g) { in.select(g); }
    auto *vertices(std::size_t offset, W count) { return in.stream->vertices(offset,count); }
    auto *indices(std::size_t offset, W count) { return in.stream->indices(offset,count); }
    void bind(W id)
    {
        // Native list recording never replaces the material bank. Read
        // motion after the bind, from the same checked physical record.
        const auto &material=in.material(id,sites.primary);
        in.sink().set_texture(0,material.primary_texture);
        if constexpr (route == Route::sky)
            captured=Motion::sky(id-in.sky_base());
        else if constexpr (route != Route::multitexture)
            captured=Motion::track(in,material.motion_index);
    }
    const void *motion() { return captured.uv(in,corner_sites(route).motion); }
    void draw(vita::FanBatch b, bool last)
    {
        in.draw_indexed(b.vertices,b.indices,last ? sites.final_flush : sites.flush);
    }
    void checked(const vita::IndexedPacket &p, W count, vita::FanBatch &b)
    {
        if (count)
        {
            PacketCorners packet{{p[2]}, {p[3]}, {p[1]}};
            write_corners<route>(in,packet,count,b.vertices,route == Route::multitexture ? nullptr : &captured);
            b.vertices += count;
        }
        in.append_fan(b.base,count,b.indices);
        b.base += count > 2 ? count : 2;
    }
};
#endif
// Instrumented, checked-list, sky and desktop submissions retain all
// callback-era reads (a callback may replace a packet or its material).
static void indexed_checked(Invocation &in, Route route, PacketCursor &run, W remaining,
                            bool track_inside, bool model_inside, IndexedSites sites)
{
    W material = 0xffffffffu, base = 0;
    std::size_t vertices_written = 0, indices_written = 0;
    std::optional<Motion> motion;
    // NEW host rendering (gpu_world R19): mode 1 draws the 42A090 track list
    // from static GPU buffers. Only corner() and the draw payload change; the
    // state calls, material runs and flush points below are the reference.
    std::optional<gpu_world::TrackRun> gpu;
#if !defined(__VITA__)
    if (track_inside && route == Route::opaque)
        gpu = gpu_world::TrackRun::open_inside_opaque(in.platform(), in.sink());
#else
    (void)track_inside;
    (void)model_inside;
    const bool collect_tags = host_presentation::collection_enabled();
#endif
    const auto flush = [&](W site) {
        if (!gpu)
        {
            in.draw_indexed(vertices_written, indices_written, site);
            return;
        }
        require(indices_written <= in.scratch().indices.size(), site, "submission scratch changed during source draw");
        const void *uv = vertices_written != 0 && motion ? motion->uv(in, corner_sites(route).motion) : nullptr;
        gpu->flush_indexed(std::span<const std::uint16_t>(in.scratch().indices).first(indices_written),
                           vertices_written, uv, in.state().viewport);
    };
    do
    {
        run.visit();
        const auto header = run.source_word(0);
        if (header != 0)
        {
#if defined(__VITA__)
            in.visible_world_polygons += (route != Route::sky);
#endif
            const auto attributes = run.source_word(2), vertices = run.source_word(3);
            if (gpu)
                gpu->admit_packet(attributes, vertices);
            W indices = 0;
            if (route == Route::sky || route == Route::multitexture)
                indices = run.source_word(1);
            const auto *const material_id = in.bytes(header, 1, 1, sites.material_id);
            const auto id = *material_id;
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
            const auto geo = in.geometry(attributes,vertices,track_inside || model_inside,
                                         route == Route::multitexture || route == Route::specular);
            const bool changed = id != material || geo != in.selected;
#else
            const bool changed = id != material;
#endif
            if (changed)
            {
                if (base != 0)
                    flush(sites.flush);
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
                in.select(geo);
#endif
                base = 0;
                vertices_written = 0;
                indices_written = 0;
                // A different model transform ends the draw but does not
                // change the original material or its captured UV motion.
                if (id != material)
                {
                    material = id;
                    const auto texture = in.material(id, sites.primary).primary_texture;
                    in.sink().set_texture(0, texture);
                    if (route == Route::sky)
                        motion = Motion::sky(W(id) - in.sky_base());
                    else if (route != Route::multitexture)
                    {
                        const auto index = in.material(id, sites.motion_index).motion_index; // AFTER SetTexture
                        motion = Motion::track(in, index); // fresh624488, captured until material changes
                    }
                }
            }
            // clang-format off: keep the trailing comment on one line (ReflowComments would split it)
            // A successful read at +1 admitted both bytes in a raw PMD
            // span. A sink call can replace the packet, so reload after it.
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
            const auto count = changed && !in.stream
                ? in.read<std::uint8_t>(run.source_word(0), 0, sites.count) : material_id[-1];
#else
            const auto count = in.read<std::uint8_t>(run.source_word(0), 0, sites.count);
#endif
            // clang-format on
            if (count != 0)
            {
                if (route == Route::opaque || route == Route::specular)
                    indices = run.source_word(1);
                PacketCorners corners{{attributes}, {vertices}, {indices}};
                const Motion *uv = motion ? &*motion : nullptr;
                if (gpu)
                    for (W i = 0; i < count; ++i)
                        gpu->corner(vertices_written + i, in.index(indices, i, corner_sites(route).index));
                else if (route == Route::opaque)
                    write_corners<Route::opaque>(in, corners, count, vertices_written, uv);
                else if (route == Route::specular)
                    write_corners<Route::specular>(in, corners, count, vertices_written, uv);
                else if (route == Route::sky)
                    write_corners<Route::sky>(in, corners, count, vertices_written, uv);
                else
                    write_corners<Route::multitexture>(in, corners, count, vertices_written, nullptr);
                vertices_written += count;
#if defined(__VITA__)
                if (collect_tags)
#endif
                    host_presentation::submitted_packet(run.pointer().offset().value_or(0), route == Route::sky, count,
                                                    header); // NEW R19 interp host tag (R28: header)
            }
            in.append_fan(base, count, indices_written);
            base += count > 2 ? count : 2u; // the source also advances two for empty/short fans
        }
        run.advance();
        --remaining;
    } while (remaining != 0);
    if (base != 0)
        flush(sites.final_flush); // source EAX/EBX gate, not vertex count
}

void indexed(Invocation &in, Route route, WorldPolygonPacketPointer packet, W remaining, bool track_inside = false, bool model_inside = false)
{
    if (remaining == 0)
        return;
    const auto sites = indexed_sites(route);
    if (route == Route::multitexture)
    {
        if (in.multitexture_capability() == 0)
        {
            indexed(in, Route::opaque, packet, remaining, false, model_inside);
            return;
        }
        const auto quality = in.state().view_quality.second;
        if (quality == 0)
        {
            indexed(in, Route::opaque, packet, remaining, false, model_inside);
            return;
        }
        if (quality == 1)
            in.specular(true);
        const auto texture = in.material(0, 0x433c8d).alternate_texture;
        in.sink().set_texture(1, texture);
        in.sink().set_texture_stage_state(1, 11, 1);
        in.sink().set_texture_stage_state(1, 1, 7);
    }
    else if (route == Route::sky)
        in.sky_begin();
    else if (route == Route::specular && in.state().view_quality.second == 1)
        in.specular(true);
    PacketCursor run(in, packet, remaining);
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
    if (run.native())
    {
        const auto submit = [&]<Route kind>() {
            NativeIndexed<kind> io{in,sites,track_inside || model_inside};
            const auto faces = vita::submit_fans<kind>({run.native(),remaining},io,io);
            if constexpr (kind != Route::sky) in.visible_world_polygons += faces;
        };
        if (route == Route::opaque) submit.operator()<Route::opaque>();
        else if (route == Route::specular) submit.operator()<Route::specular>();
        else if (route == Route::sky) submit.operator()<Route::sky>();
        else submit.operator()<Route::multitexture>();
    }
    else
#endif
        indexed_checked(in,route,run,remaining,track_inside,model_inside,sites);
    if (route == Route::multitexture)
        in.sink().set_texture_stage_state(1, 1, 1);
    if ((route == Route::specular || route == Route::multitexture) && in.state().view_quality.second == 1)
        in.specular(false);
    if (route == Route::sky)
        in.depth();
}
void alpha(Invocation &in, WorldPolygonPacketPointer packet, W remaining, bool inside_list = false)
{
    if (remaining == 0)
        return;
    W material = 0xffffffffu, previous_mode = 0xffffffffu;
#if defined(__VITA__)
    const bool collect_tags = host_presentation::collection_enabled();
    (void)inside_list;
#endif
    std::optional<Motion> motion;
    in.sink().set_render_state(14, 0);
    in.sink().set_render_state(27, 1);
    PacketCursor run(in, packet, remaining);
    do
    {
        run.visit();
        const auto header = run.source_word(0);
        if (header != 0)
        {
#if defined(__VITA__)
            ++in.visible_world_polygons;
#endif
            const auto attributes = run.source_word(2), vertices = run.source_word(3), indices = run.source_word(1);
            const auto *const mode_byte = in.bytes(header, 3, 1, 0x433940);
            const W mode = *mode_byte & 0x78u;
            if (mode != previous_mode)
            {
                previous_mode = mode;
                const auto blend = source_submission_detail::blend_for_mode(mode);
                in.sink().set_render_state(19, blend[0]);
                in.sink().set_render_state(20, blend[1]);
                in.sink().set_texture_stage_state(0, 2, 2);
            }
            // EBX retains the original header through blend and texture calls.
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
            // This route retains its original header across callbacks.
            const auto *const data = mode_byte - 3;
            const auto id = data[1];
#else
            const auto id = in.read<std::uint8_t>(header, 1, 0x433a79);
#endif
            if (id != material)
            {
                material = id;
                const auto texture = in.material(id, 0x433a96).primary_texture;
                in.sink().set_texture(0, texture);
                const auto index = in.material(id, 0x433aa6).motion_index;
                motion = Motion::track(in, index);
            }
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
            const W count = data[0];
            const W alpha_word = W(data[2]) << 24;
#else
            const W count = in.read<std::uint8_t>(header, 0, 0x433abe);
            const W alpha_word = W(in.read<std::uint8_t>(header, 2, 0x433ac0)) << 24;
#endif
            // NEW host rendering (gpu_world R19): 42A090 track packets of 6243DC.
            std::optional<gpu_world::TrackRun> gpu;
#if !defined(__VITA__)
            if (inside_list)
                gpu = gpu_world::TrackRun::open_inside_alpha(in.platform(), in.sink(), vertices);
#endif
            if (gpu)
                gpu->admit_packet(attributes, vertices);
            PacketCorners corners{{attributes}, {vertices}, {indices}};
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
            in.select(in.geometry(attributes,vertices,inside_list,false));
#endif
            if (gpu)
                for (W i = 0; i < count; ++i)
                {
                    const W ordinal = source_submission_detail::strip_index(count, i);
                    gpu->corner(i, in.index(indices, ordinal, corner_sites(Route::alpha).index));
                }
            else if (count)
                write_corners<Route::alpha>(in, corners, count, 0, motion ? &*motion : nullptr, mode, alpha_word);
#if defined(__VITA__)
            if (collect_tags)
#endif
                host_presentation::submitted_packet(run.pointer().offset().value_or(0), false, count,
                                                header); // NEW R19 interp host tag (R28: header)
            if (gpu)
                gpu->flush_alpha(count,
                                 count != 0 && motion ? motion->uv(in, corner_sites(Route::alpha).motion) : nullptr,
                                 mode, alpha_word, in.state().viewport);
            else
                in.draw_alpha(count); // also for count0
        }
        run.advance();
        --remaining;
    } while (remaining != 0);
    in.sink().set_render_state(19, 2);
    in.sink().set_render_state(20, 1);
    in.sink().set_texture_stage_state(0, 2, 2);
    in.sink().set_texture_stage_state(0, 3, 0);
    in.sink().set_render_state(27, 0);
    in.sink().set_render_state(14, 1);
    in.depth();
}
void route(Invocation &in, Route selected, WorldPolygonPacketPointer p, W count)
{
    switch (selected)
    {
    case Route::alpha:
        alpha(in, p, count);
        break;
    case Route::sky:
    case Route::opaque:
    case Route::specular:
    case Route::multitexture:
        indexed(in, selected, p, count);
        break;
    default:
        throw SourceAllocationError(0x433f40, "unknown source submission route");
    }
}
} // namespace
void submit_source_world_polygon_route(SourceWorldSubmissionContext &c, Route selected, WorldPolygonPacketPointer p,
                                       W count)
{
    Invocation in(c);
    in.check_scratch();
    try
    {
        route(in, selected, p, count);
    }
    catch (...)
    {
        detach_world_polygon_level(in.state().polygon_frame);
        throw;
    }
}
void submit_source_world_polygons_433f40(SourceWorldSubmissionContext &c)
{
#if defined(__VITA__)
    vita::RenderTimer time(vita::render_statistics.world_us);
#endif
    Invocation in(c);
    in.check_scratch();
    auto &frame = in.state().polygon_frame;
    const auto group = [&](Route selected, unsigned g, unsigned p) {
        const auto count = frame.groups[g][p].count;
        const auto first = frame.groups[g][p].first;
        host_presentation::SubmissionListScope presentation_list(p); // NEW R19 interp host tag: packets[p]
        // NEW host rendering (gpu_world R19): 6243E0 is the 42A090 track list.
        if (g == 1 && p == 2 && selected == Route::opaque)
        {
            indexed(in, selected, first, count, true);
            return;
        }
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
        if (p == 2 && vita::gpu_pass)
        {
            indexed(in, selected, first, count, false, true);
            return;
        }
#endif
        route(in, selected, first, count);
    };
    try
    {
        in.depth();
        in.sink().set_render_state(24, 160);
        {
            SGN_PROFILE_SCOPE("submission.opaque_groups");
            group(Route::sky, 0, 0);
            host_presentation::pass_yield_point(); // NEW HOST (R33): may present one interpolated frame, no source work
            group(Route::opaque, 1, 0);
            host_presentation::pass_yield_point(); // NEW HOST (R33): may present one interpolated frame, no source work
            group(Route::opaque, 1, 2);
            host_presentation::pass_yield_point(); // NEW HOST (R33): may present one interpolated frame, no source work
            const auto middle = in.state().view_quality.second == 1 ? Route::specular : Route::opaque;
            group(middle, 2, 0);
            host_presentation::pass_yield_point(); // NEW HOST (R33): may present one interpolated frame, no source work
            group(middle, 2, 2);
            host_presentation::pass_yield_point(); // NEW HOST (R33): may present one interpolated frame, no source work
            group(Route::multitexture, 3, 0);
            host_presentation::pass_yield_point(); // NEW HOST (R33): may present one interpolated frame, no source work
            group(Route::multitexture, 3, 2);
        }
        host_presentation::pass_yield_point(); // NEW HOST (R33): may present one interpolated frame, no source work
        in.sink().set_render_state(24, 1);
        {
            SGN_PROFILE_SCOPE("submission.alpha_lists");
            {
                const auto count = frame.totals[1];
                const auto first = frame.packets[1].base();
                host_presentation::SubmissionListScope presentation_list(1);
                alpha(in, first, count);
            } // NEW R19 interp host tag
            {
                const auto count = frame.totals[3];
                const auto first = frame.packets[3].base();
                host_presentation::SubmissionListScope presentation_list(3);
                alpha(in, first, count, true);
            } // NEW R19 interp host tag
        }
#if defined(__VITA__)
#if defined(SGN_VITA_SPLIT_TEST)
        vita::race_sweep::polygons(in.state(),in.visible_world_polygons);
#endif
        if (const auto *pass = vita::gpu_pass)
        {
            auto &stats = vita::render_statistics;
            stats.gpu_projected += pass->projected;
            stats.gpu_track += pass->spatial;
            stats.gpu_models += pass->objects;
            stats.gpu_lit += pass->lit;
        }
        auto &view = vita::RaceViewWindow::current;
        if (vita::RaceViewWindow::capturing && (!view.valid || in.visible_world_polygons > view.polygons))
        {
            const auto &state = in.state();
            const auto &axis = state.camera_presentation.at(state.controls.current).forward_axis;
            view.forward = {axis.x, axis.y, axis.z};
            view.polygons = in.visible_world_polygons;
            view.detail = state.impact_particles.rate_selector;
            view.valid = true;
        }
#endif
    }
    catch (...)
    {
        detach_world_polygon_level(frame);
        throw;
    }
}
} // namespace sgn::retail
