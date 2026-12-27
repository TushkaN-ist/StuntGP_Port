#pragma once
#include "sgn/gl/polygon_gl.hpp"
#include "vita_world_state.hpp"
#include <algorithm>
#include <limits>
#include <stdexcept>
#include <span>

namespace sgn::gl
{
// Resolve game state at the producer boundary. No GL calls or borrowed
// texture pointers here. The consumer resolves only the two texture IDs
// against the immutable bank that accompanied this segment.
FfpPlan vita_pipeline(const PolygonDeviceState &);
}

namespace sgn::vita
{
// Interleaved position/depth, packed colours and two UV pairs. This is the
// native GXM vertex layout. PMD writers can target its final storage.
using StreamVertex = retail::PolygonSubmissionVertex;
static_assert(sizeof(StreamVertex) == 40);

struct Range
{
    std::uint32_t first_vertex, vertices, first_index, indices;
    std::uint32_t pipeline, texture, detail;
    std::uint8_t primitive;
    bool screen, world;
    unsigned geometry{}; // one-based, zero for preprojected HUD/legacy
};

struct DrawList
{
    std::vector<StreamVertex> vertex_buffer;
    std::vector<std::uint16_t> index_buffer;
    std::vector<Range> ranges;
    std::vector<WorldState> world_states;
    unsigned current_geometry{};
    std::vector<gl::FfpPlan> pipelines;
    std::size_t vertex_count{}, index_count{}, calls{}, commands{}, upload_bytes{}, limit{};
    unsigned width{}, height{}, world_batches{};
    bool dirty{true};

    void reset(std::size_t bytes) noexcept
    {
        ranges.clear();
        world_states.clear();
        current_geometry = 0;
        pipelines.clear();
        vertex_count = index_count = calls = commands = upload_bytes = width = height = 0;
        limit = bytes;
        dirty = true;
        world_batches = 0;
    }

    std::size_t reserved() const noexcept
    {
        return vertex_buffer.capacity()*sizeof(StreamVertex) + index_buffer.capacity()*2 +
               ranges.capacity()*sizeof(Range) + pipelines.capacity()*sizeof(gl::FfpPlan) +
               world_states.capacity()*sizeof(WorldState);
    }
    std::size_t payload() const noexcept { return vertex_count * sizeof(StreamVertex) + index_count * 2; }

    // Only the producer can append. Offsets survive growth. Each reservation
    // is filled immediately, then committed once per material or alpha strip.
    template<class T>
    static void grow(std::vector<T> &buffer, std::size_t target, std::size_t max_count)
    {
        if (target > max_count) throw std::length_error("Vita geometry exceeds segment budget");
        const auto capacity = std::max<std::size_t>(1024, buffer.size() + buffer.size() / 2);
        buffer.resize(std::min(max_count, std::max(target, capacity)));
    }
    StreamVertex *vertices(std::size_t offset, std::size_t count)
    {
        if (offset > 65536 || count > 65536 - offset)
            throw std::length_error("Vita draw exceeds 16-bit vertex domain");
        const auto first = vertex_count + offset;
        if (first + count > vertex_buffer.size())
            grow(vertex_buffer, first + count, limit / sizeof(StreamVertex));
        return vertex_buffer.data() + first;
    }
    std::uint16_t *indices(std::size_t offset, std::size_t count)
    {
        if (offset > limit / 2 || count > limit / 2 - offset)
            throw std::length_error("Vita draw exceeds index budget");
        const auto first = index_count + offset;
        if (first + count > index_buffer.size())
            grow(index_buffer, first + count, limit / 2);
        return index_buffer.data() + first;
    }

    void commit(const PolygonDeviceState &state, unsigned type, unsigned flags,
                unsigned nv, unsigned ni, const retail::ViewportState &view)
    {
        const auto w = view.full_width, h = view.full_height;
        if (w <= 0 || h <= 0 || w > 16384 || h > 16384 ||
            (width && (width != unsigned(w) || height != unsigned(h))))
            throw std::runtime_error("Vita list requires one valid logical canvas");
        if (nv > 65536 || nv > vertex_buffer.size() - vertex_count || ni > index_buffer.size() - index_count ||
            (flags != 0 && flags != 0x14 && flags != 0x1c) || (type == 2 && flags != 0x14))
            throw std::runtime_error("Invalid Vita draw range");
        if (dirty)
        {
            pipelines.push_back(gl::vita_pipeline(state));
            dirty = false;
        }
        width = unsigned(w);
        height = unsigned(h);
        ranges.push_back({unsigned(vertex_count), nv, unsigned(index_count), ni, unsigned(pipelines.size()-1),
                          state.texture[0].value_or(0), state.texture[1].value_or(0),
                          static_cast<std::uint8_t>(type), type == 6 && flags == 0x14,
                          flags == 0x1c && ((type == 4 && ni != 0) || (type == 5 && ni == 0))});
        ranges.back().geometry = current_geometry;
        vertex_count += nv;
        index_count += ni;
        const auto elements = type == 6 ? (nv > 2 ? 3 * (nv - 2) : 0) : ni;
        upload_bytes += nv * sizeof(StreamVertex) + ((elements * 2u + 3u) & ~3u);
    }
};
} // namespace sgn::vita
