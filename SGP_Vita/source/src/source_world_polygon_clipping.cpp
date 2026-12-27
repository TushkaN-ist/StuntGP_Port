#include "sgn/source_world_polygon_clipping.hpp"
#include "sgn/source_clip_packet_codec.hpp"
#include "sgn/detail/world_polygon_clip_kernel.hpp"
#include "sgn/race_session.hpp"
#include "sgn/host_wide_race_view.hpp"
#if defined(__VITA__)
#include "sgn/detail/pass_parallel.hpp"
#include "vita_world_projection.hpp"
#if !SGN_SOURCE_PROVENANCE
#include "vita_world_clip_list.hpp"
#endif
#endif
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <optional>

namespace sgn::retail
{
namespace
{
void admit(const std::shared_ptr<RaceSessionPlatform> &platform, std::uint32_t site)
{
    if (!platform || !platform->source_construction_only_entry())
        throw SourceAllocationError(site, "source polygon stage requires its actual source platform");
    platform->require_owner_thread();
}
CameraLifecycle &current_camera(RaceSessionState &state)
{
    const auto current = state.controls.current;
    if (current >= state.controls.controllers.size() || current >= state.camera_lifecycle.size())
        throw SourceAllocationError(0x4277df, "current source camera is outside its platform");
    return state.camera_lifecycle[current];
}
// Resolve at the first reached write. A complete run must fit both the
// allocation view (operator[]) and the current pointer's own slice (advanced).
template <class T, class Packet>
std::span<T> corner_destination(const SourceWorldSpan<T> &owner, const SourceClipCurrentPointer &cursor,
                                std::size_t count, Packet &packet)
{
    const auto first = cursor.count_from(owner);
    const auto view = [&] {
        if constexpr (requires { packet.output_view(owner); })
            return packet.output_view(owner);
        else
            return owner.view();
    }();
    if (!cursor.source_bound() || first > view.size() || count > view.size() - first)
        return {};
    const auto &p = cursor.source_pointer();
    const auto remaining = p.byte_count == std::numeric_limits<std::uint32_t>::max()
                               ? p.bytes - p.byte_offset : p.byte_count;
    if (count > remaining / sizeof(T))
        return {};
    return view.subspan(first, count);
}
template <class Packet> struct SourceClipAccess
{
    static constexpr bool source = true;
    Packet &packet;
    RaceSessionState &state;
    std::optional<std::uint32_t> list_mask{};
    std::uint32_t indices{};
    // The gather writes only to local scratch. The source rewrites packet
    // lanes only after the gather, once every input corner has been copied.
    WorldPolygonAttributeView input_attributes{};
    std::span<const WorldPolygonVertex> input_vertices{};
    std::span<const std::uint16_t> input_indices{};
    WorldPolygonHeaderRef capture_header()
    {
        indices = packet.capture_indices_427543(); // pointer word only, before427549/427555
        return packet.header();                    // borrow original pointer, never its byte snapshot
    }
    std::uint16_t index(unsigned i)
    {
        if (i < input_indices.size())
            return input_indices[i];
        const auto value = packet.index_at_427576(indices, i);
        if (i == 0)
            input_indices = packet.indices();
        return value;
    }
    WorldPolygonAttribute attribute(unsigned i)
    {
        if (!input_attributes.size())
            input_attributes = packet.attributes();
        if (i >= input_attributes.size())
            throw SourceAllocationError(0x427584, "source corner attribute outside owner");
        return input_attributes.value(i);
    }
    WorldPolygonVertex vertex(unsigned i)
    {
        if (input_vertices.empty())
            input_vertices = packet.vertices();
        if (i >= input_vertices.size())
            throw SourceAllocationError(0x4275b2, "source corner vertex outside owner");
        return input_vertices[i];
    }
    // Optional provenance APIs are meaningful but are never reached by this
    // source entry: it passes no audit or fabricated input mirror.
    std::size_t attribute_size() const
    {
        return packet.attributes().size();
    }
    std::size_t vertex_size() const
    {
        return packet.vertices().size();
    }
    std::uint32_t mask() const
    {
        // The gather only reads packet and allocation bytes. A standalone
        // 427530 call still loads the mask at its original point.
        return list_mask ? *list_mask : packet.mask();
    }
    float near_distance() const
    {
        return current_camera(state).clip_near;
    }
    void reject() const
    {
        packet.reject_427520();
    }
    struct Output
    {
        // The standalone codec returns a copy. The Vita list borrows the
        // stable session field up to its in-place advance at 427705.
        decltype(std::declval<Packet &>().publish_output_4276c8()) header;
        std::uint32_t attribute_start{}, vertex_start{};
    };
    Output publish_output(WorldPolygonClipStorage &storage, unsigned) const
    {
        if (&storage != &state.polygon_frame.clip)
            throw SourceAllocationError(0x4276c8, "source clipping output belongs to another frame");
        return {packet.publish_output_4276c8(), 0, 0}; // actual four packet stores before header/payload access
    }
    bool try_store_corners(WorldPolygonClipStorage &storage, std::span<detail::ClipGeometry> corners)
    {
        if (corners.empty())
            return true;
        const auto count = static_cast<std::uint32_t>(corners.size());
        auto attributes = corner_destination(storage.attributes, storage.attribute_count, count, packet);
        if (attributes.empty())
            return false;
        // 42773A..751 precede even the first vertex dereference. On a short
        // vertex slice the scalar path repeats this identical first store
        // and retains its exact partial writes and failure point.
        corners[0].attribute.vertex = 0;
        attributes[0] = corners[0].attribute;
        auto vertices = corner_destination(storage.vertices, storage.vertex_count, count, packet);
        if (vertices.empty())
            return false;
        // All remaining stores are bounded, nonthrowing, and use only the
        // gathered scratch. Publish the two final cursor values once.
        vertices[0] = corners[0].vertex;
        for (unsigned i = 1; i < count; ++i)
        {
            corners[i].attribute.vertex = static_cast<std::uint16_t>(i);
            attributes[i] = corners[i].attribute;
            vertices[i] = corners[i].vertex;
        }
        // Both pointed extents were validated by corner_destination before
        // either cursor is changed. The allocations can alias, the two
        // cursor objects cannot. Retain their weak owners across the run.
        storage.attribute_count.advance_source<WorldPolygonAttribute>(count);
        storage.vertex_count.advance_source<WorldPolygonVertex>(count);
        return true;
    }
};
void require_source_owner(const SourceWorldBufferBinding &binding, const std::shared_ptr<RaceSessionPlatform> &platform,
                          std::uint32_t site)
{
    if (binding.bank != &platform->source_allocations() || binding.platform.owner_before(platform) ||
        platform.owner_before(binding.platform))
        throw SourceAllocationError(site, "source projection buffer belongs to another platform");
}
std::uint32_t clip_count(const SourceWorldSpan<WorldPolygonVertex> &base, const SourceClipCurrentPointer &current,
                         const std::shared_ptr<RaceSessionPlatform> &platform)
{
    const auto &a = base.source_binding();
    const auto &b = current.source_pointer();
    require_source_owner(a, platform, 0x429abc);
    require_source_owner(b, platform, 0x429ac1);
    if (a.allocation != b.allocation || a.bytes != b.bytes)
        throw SourceAllocationError(0x429ac7, "source clip subtraction crosses allocation identities");
    if (b.byte_offset <= a.byte_offset)
        return 0; // signed nonpositive difference, no payload access
    const auto delta = b.byte_offset - a.byte_offset;
    if (delta % 32 || delta > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max()))
        throw SourceAllocationError(0x429ac7, "source clip difference outside represented signed/aligned domain");
    return delta / 32;
}
inline void project_one(WorldPolygonVertex &point, const ViewportState &view) noexcept
{
#if defined(__VITA__)
    if (detail::project_vita_regular(point, view))
        return;
#endif
    // Arithmetic only, including the original masked exceptional values.
    project_world_polygon_vertex(point, view);
}

// Each 32-byte destination in a linear span is distinct. Complete all valid
// elements before raising the same error at the first invalid index. The two
// spans are still admitted sequentially, so aliased ranges retain their order.
void project_span_elements(const SourceWorldSpan<WorldPolygonVertex> &span, std::uint32_t first, std::uint32_t end,
                           const ViewportState &view)
{
    if (first >= end)
        return;
    const auto elements = span.view();
    const auto stop = static_cast<std::uint32_t>(std::min<std::size_t>(elements.size(), end));
    if (stop > first)
    {
        auto *points = elements.data() + first;
        const auto project = [&](std::uint32_t begin, std::uint32_t limit) noexcept {
            for (auto i = begin; i < limit; ++i)
                project_one(points[i], view);
        };
#if defined(__VITA__)
        // Projection does less arithmetic than the model transform. Budget
        // two additional bands before waking the existing geometry worker.
        if (stop - first >= 3 * detail::pass_parallel_minimum)
            detail::pass_parallel_for(stop - first, project);
        else
#endif
            project(0, stop - first);
    }
    if (stop < end)
        throw SourceAllocationError(0x42e430, "source world buffer index outside owner");
}
std::uint32_t indexed_count(const WorldIndexedVertexPointer &first, const WorldIndexedVertexPointer &last)
{
    if (first.is_null() && last.is_null())
        return 0;
    if (first.is_null() || last.is_null() || !first.same_storage(last))
        throw SourceAllocationError(0x429a73, "source indexed pointer subtraction crosses owners");
    if (!first.source_bound() || !last.source_bound())
        throw SourceAllocationError(0x429a73, "source projection received native pointer storage");
    // 429A73/SAR2/JLE: no index or vertex payload read on a nonpositive count.
    const auto a = *first.offset(), b = *last.offset();
    if (b <= a)
        return 0;
    if (b - a > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max() / 4))
        throw SourceAllocationError(0x429a73, "source indexed difference outside represented signed domain");
    return static_cast<std::uint32_t>(b - a);
}
} // namespace
void clip_source_world_polygon_427530(const std::shared_ptr<RaceSessionPlatform> &platform,
                                      WorldPolygonPacketPointer pointer)
{
    admit(platform, 0x427530);
    SourceClipPacketCodec packet(platform, std::move(pointer));
    auto &state = platform->state();
    SourceClipAccess<SourceClipPacketCodec> access{packet, state};
    detail::clip_polygon_kernel(access, state.polygon_frame.clip);
}
void clip_source_world_polygon_list_4277b0(const std::shared_ptr<RaceSessionPlatform> &platform,
                                           WorldPolygonPacketPointer pointer, std::uint32_t count)
{
    admit(platform, 0x4277b0);
    if (!count)
        return;
    // The kernel only writes packet and clip scratch and encodes address
    // tokens. The owning platform, record allocation and thread stay fixed
    // until the list returns. Each mask and each input is still read live.
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
    detail::VitaWorldClipList packet(platform, pointer);
#else
    SourceClipPacketCodec packet(platform, std::move(pointer));
#endif
    auto &state = platform->state();
    packet.visit_clipped(count, [&](std::uint32_t common) {
        SourceClipAccess<decltype(packet)> access{packet, state, common};
        detail::clip_polygon_kernel(access, state.polygon_frame.clip);
    });
}
void clip_source_world_polygon_lists_4277d0(const std::shared_ptr<RaceSessionPlatform> &platform)
{
    admit(platform, 0x4277d0);
    auto &state = platform->state();
    auto &frame = state.polygon_frame;
    reset_world_polygon_clip_storage(frame.clip);
    auto count = frame.groups[0][0].count;
    if (count)
    {
        auto &camera = current_camera(state);
        const auto first = frame.groups[0][0].first;
        camera.clip_far = std::bit_cast<float>(0x4a989680u);
        clip_source_world_polygon_list_4277b0(platform, first, count);
    }
    auto &next_camera = current_camera(state);
    count = frame.groups[1][0].count;
    next_camera.clip_far = std::bit_cast<float>(0x48f42400u);
    if (count)
        clip_source_world_polygon_list_4277b0(platform, frame.groups[1][0].first, count);
    count = frame.groups[1][1].count;
    if (count)
        clip_source_world_polygon_list_4277b0(platform, frame.groups[1][1].first, count);
    current_camera(state).clip_far = std::bit_cast<float>(0x48f42400u);
    count = frame.groups[2][0].count;
    if (count)
        clip_source_world_polygon_list_4277b0(platform, frame.groups[2][0].first, count);
    count = frame.groups[2][1].count;
    if (count)
        clip_source_world_polygon_list_4277b0(platform, frame.groups[2][1].first, count);
    count = frame.groups[3][0].count;
    if (count)
        clip_source_world_polygon_list_4277b0(platform, frame.groups[3][0].first, count);
    count = frame.groups[3][1].count;
    if (count)
        clip_source_world_polygon_list_4277b0(platform, frame.groups[3][1].first, count);
}
void project_source_world_polygon_vertices_429a40(const std::shared_ptr<RaceSessionPlatform> &platform)
{
    admit(platform, 0x429a40);
    auto &state = platform->state();
    auto &frame = state.polygon_frame;
    ViewportState view;                      // invocation-local four-scalar capture, not a stored viewport owner
    view.scale_x = state.viewport.scale_x;   // 429A46
    view.scale_y = state.viewport.scale_y;   // 429A4B
    view.center_x = state.viewport.center_x; // 429A51
    view.center_y = state.viewport.center_y; // 429A5A
    if (const auto *wide = host_wide::race_view())
    {
        // NEW R20 HOST (wide_3d) Hor+: inside the race 3D stages the projection
        //  words are P/k, so the view scalars are scaled by k about the canvas
        //  centre. Invocation-local copy only; ViewportState is not written.
        view.scale_x = wide->widened.half_width;
        view.scale_y = wide->widened.half_height;
        view.center_x = wide->widened.center_x;
        view.center_y = wide->widened.center_y;
    }
    const auto indexed_first = frame.indexed.base();   // 429A62
    const auto indexed_last = frame.indexed.current(); // 429A6B
    const auto count = indexed_count(indexed_first, indexed_last);
    if (count)
    {
        require_source_owner(frame.transformed.allocation.source_binding(), platform, 0x429a82);
        indexed_first.require_source_vertices(frame.transformed.allocation);
    }
    // Keep the checked indexed path serial. An earlier point can be reached
    // again by the following element. Two null cursors mean no index reads.
    if (count)
    {
        WorldIndexedVertexPointer::SourceReadRun indexed(indexed_first);
        const auto start = *indexed_first.offset();
        for (std::uint32_t i = 0; i < count; ++i)
        {
            auto *point = indexed.vertex_at(start + i); // fresh stored pointer, duplicates retained
            if (!point)
                throw SourceAllocationError(0x429a88, "reached null source indexed vertex");
            project_one(*point, view);
        }
    }
    const auto clipped = frame.clip.vertices;          // 429ABC, only after all indexed stores
    const auto clip_current = frame.clip.vertex_count; // 429AC1
    const auto clipped_count = clip_count(clipped, clip_current, platform);
    project_span_elements(clipped, 0, clipped_count, view);
    const auto remaining_end = frame.transformed.count; // 429B0E, only after all clip stores
    const auto remaining_first = frame.remaining_first; // 429B14
    const auto remaining = frame.transformed.allocation;
    // Source signed nonpositive pointer difference skips this loop; no eager
    // three-span admission may discard earlier successful indexed/clip writes.
    if (remaining_end > remaining_first)
    {
        require_source_owner(remaining.source_binding(), platform, 0x429b26);
        if (remaining_end - remaining_first > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max() / 32))
            throw SourceAllocationError(0x429b19, "source remaining difference outside represented signed domain");
        project_span_elements(remaining, remaining_first, remaining_end, view);
    }
}
} // namespace sgn::retail
