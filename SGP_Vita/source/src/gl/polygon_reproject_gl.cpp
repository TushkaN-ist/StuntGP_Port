#include "sgn/gl/polygon_reproject.hpp"
#include "sgn/format_require.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>

namespace sgn::gl
{
namespace
{
using format_check::require;
using retail::PolygonSubmissionVertex;
float dot3(const float *column, float x, float y, float z)
{
    return column[0] * x + column[1] * y + column[2] * z;
}
float affine(const float *motion_words, unsigned column, float x, float y, float z)
{
    // One float4 affine column (xyz matrix column, w translation) at words
    // column*4 of the 8-column shader layout.
    const float *c = motion_words + column * 4;
    return dot3(c, x, y, z) + c[3];
}
constexpr std::uint32_t passthrough = 0xffffu;
} // namespace

CapturedPolygonFrame reproject_polygon_frame(const CapturedPolygonFrame &frame, const PolygonReprojection &present,
                                             std::uint32_t /*canvas_width*/, std::uint32_t /*canvas_height*/)
{
    require(present.base != nullptr, "polygon re-projection requires its base");
    const auto &base = *present.base;
    require(!base.slots.empty() || frame.commands.empty(), "polygon re-projection base slot stream is empty");
    const float w_near = base.w_near;

    CapturedPolygonFrame out;
    out.source_tick = frame.source_tick;
    out.resource_epoch = frame.resource_epoch;
    std::size_t vertex_index = 0, draw_index = 0;
    for (const auto &command : frame.commands)
    {
        const auto *draw = std::get_if<CapturedPolygonDraw>(&command);
        if (!draw)
        {
            out.commands.push_back(command);
            continue;
        }
        require(draw_index < base.draws.size(), "polygon re-projection base draw stream ended early");
        const auto &base_draw = base.draws[draw_index++];
        const auto &mapping = base_draw.mapping;
        CapturedPolygonDraw copy = *draw;
        for (std::size_t vi = 0; vi < copy.vertices.size(); ++vi, ++vertex_index)
        {
            require(vertex_index < base.slots.size(), "polygon re-projection base slot stream ended early");
            const auto slot = base.slots[vertex_index];
            auto &w = copy.vertices[vi].words;
            const float rhw = std::bit_cast<float>(w[3]);
            const bool mapped = slot != passthrough && mapping.valid != 0 && rhw > 0;
            const bool moves = mapped && slot < 64 && (present.moving & polygon_reprojection_bit(slot)) != 0;
            if (!moves)
                continue;
            const auto &m = present.motions[slot];
            const auto flags = std::bit_cast<std::uint32_t>(m.words[7 * 4 + 3]);
            if ((flags & 1u) == 0)
                continue; // identity motion: the unchanged polygon mapping applies
            // Un-project with the exact inverse of the draw's 429A40/41E410
            // mapping, move, re-project (the R33 vertex shader, CPU form).
            const float wp = 32.0f / rhw;
            const float cx = (std::bit_cast<float>(w[0]) - mapping.cx) * wp / mapping.kx;
            const float cy = (std::bit_cast<float>(w[1]) - mapping.cy) * wp / mapping.ky;
            const float cz = wp - 1.0f;
            float moved_x = affine(m.words.data(), 0, cx, cy, cz);
            float moved_y = affine(m.words.data(), 1, cx, cy, cz);
            float moved_z = affine(m.words.data(), 2, cx, cy, cz);
            if ((flags & 2u) != 0)
            {
                float weight = 1.0f;
                const float *older = m.words.data() + 6 * 4;
                const float *axis = m.words.data() + 7 * 4;
                if (older[3] > 0)
                {
                    const float qx = affine(present.to_world.data() + 0 * 4, 0, cx, cy, cz);
                    const float qy = affine(present.to_world.data() + 1 * 4, 1, cx, cy, cz);
                    const float qz = affine(present.to_world.data() + 2 * 4, 2, cx, cy, cz);
                    const float dx = qx - older[0], dy = qy - older[1], dz = qz - older[2];
                    weight = std::max(0.0f, std::min(1.0f, (dot3(axis, dx, dy, dz)) * older[3]));
                }
                moved_x += (affine(m.words.data(), 3, cx, cy, cz) - moved_x) * weight;
                moved_y += (affine(m.words.data(), 4, cx, cy, cz) - moved_y) * weight;
                moved_z += (affine(m.words.data(), 5, cx, cy, cz) - moved_z) * weight;
            }
            const float w2 = moved_z + 1.0f;
            // The shader emits CLIP space (clip w = w2/32, clip z = z/RHW);
            // the captured convention is pixels + RHW (the canonical mapping
            // reapplies on the GPU/CPU path), so invert: x' = kx*mx/w2 + cx,
            // y' = ky*my/w2 + cy, RHW' = 32/w2, z' = z/RHW (z'/RHW' = z, the
            // captured z the shader's clip z keeps after the w division).
            const float x = mapping.kx * moved_x / w2 + mapping.cx;
            const float y = mapping.ky * moved_y / w2 + mapping.cy;
            const float captured_z = std::bit_cast<float>(w[2]);
            w[0] = std::bit_cast<std::uint32_t>(x);
            w[1] = std::bit_cast<std::uint32_t>(y);
            w[2] = std::bit_cast<std::uint32_t>(captured_z / rhw);
            w[3] = std::bit_cast<std::uint32_t>(32.0f / w2);
        }
        // Near-plane clip (w2 = 32/RHW against w_near; the D3D12 shader clips
        // with SV_ClipDistance). Unaffected draws pass through unchanged so
        // fans/strips keep their exact semantics; clipped draws expand to a
        // triangle list, which the raster path accepts without source-fan
        // special cases. Draws holding non-positive RHW vertices are left
        // alone: the renderer's PORT-FIX-012 fan handling owns those.
        bool any_behind = false, all_positive = true;
        for (const auto &v : copy.vertices)
        {
            const float r = std::bit_cast<float>(v.words[3]);
            if (!(r > 0))
                all_positive = false;
            else if (32.0f / r < w_near)
                any_behind = true;
        }
        if (!any_behind || !all_positive || (copy.type != 4 && copy.type != 5 && copy.type != 6))
        {
            out.commands.push_back(std::move(copy));
            continue;
        }
        CapturedPolygonDraw clipped;
        clipped.type = 4;
        clipped.fvf = copy.fvf;
        clipped.flags = copy.flags;
        clipped.indexed = false;
        clipped.viewport = copy.viewport;
        const auto clip_of = [&w_near](const PolygonSubmissionVertex &v) {
            return 32.0f / std::bit_cast<float>(v.words[3]) - w_near;
        };
        const auto clip_triangle = [&](const PolygonSubmissionVertex *a, const PolygonSubmissionVertex *b,
                                       const PolygonSubmissionVertex *c) {
            const PolygonSubmissionVertex *in[3] = {a, b, c};
            const float d[3] = {clip_of(*a), clip_of(*b), clip_of(*c)};
            PolygonSubmissionVertex ring[5];
            unsigned out_n = 0;
            for (unsigned i = 0; i < 3; ++i)
            {
                const auto *cur = in[i];
                const auto *nxt = in[(i + 1) % 3];
                const float dc = d[i], dn = d[(i + 1) % 3];
                if (dc >= 0 && out_n < 5)
                    ring[out_n++] = *cur;
                if ((dc > 0) == (dn > 0) || out_n >= 5)
                    continue;
                const float t = dc / (dc - dn);
                const float rc = std::bit_cast<float>(cur->words[3]), rn = std::bit_cast<float>(nxt->words[3]);
                const float ratio = rc * (1.0f - t) + rn * t; // interpolated RHW
                const auto lerp_ratio = [&](unsigned k) {
                    return std::bit_cast<float>(cur->words[k]) / rc * (1.0f - t) +
                           std::bit_cast<float>(nxt->words[k]) / rn * t;
                };
                const auto lerp_line = [&](unsigned k) {
                    return std::bit_cast<float>(cur->words[k]) * (1.0f - t) + std::bit_cast<float>(nxt->words[k]) * t;
                };
                PolygonSubmissionVertex m;
                // x/y are screen-linear; z and both UV pairs interpolate as
                // value/RHW (the perspective-correct quantities); the color
                // words are noperspective, so they lerp directly.
                m.words[0] = std::bit_cast<std::uint32_t>(lerp_line(0));
                m.words[1] = std::bit_cast<std::uint32_t>(lerp_line(1));
                m.words[2] = std::bit_cast<std::uint32_t>(lerp_ratio(2) * ratio);
                m.words[3] = std::bit_cast<std::uint32_t>(ratio);
                m.words[4] = static_cast<std::uint32_t>(lerp_line(4));
                m.words[5] = static_cast<std::uint32_t>(lerp_line(5));
                m.words[6] = std::bit_cast<std::uint32_t>(lerp_ratio(6));
                m.words[7] = std::bit_cast<std::uint32_t>(lerp_ratio(7));
                ring[out_n++] = m;
            }
            for (unsigned i = 1; i + 1 < out_n; ++i)
            {
                clipped.vertices.push_back(ring[0]);
                clipped.vertices.push_back(ring[i]);
                clipped.vertices.push_back(ring[i + 1]);
            }
        };
        if (copy.type == 4)
        {
            for (std::size_t vi = 0; vi + 2 < copy.vertices.size(); vi += 3)
                clip_triangle(&copy.vertices[vi], &copy.vertices[vi + 1], &copy.vertices[vi + 2]);
        }
        else if (copy.type == 6)
        {
            for (std::size_t vi = 1; vi + 1 < copy.vertices.size(); ++vi)
                clip_triangle(&copy.vertices[0], &copy.vertices[vi], &copy.vertices[vi + 1]);
        }
        else
        {
            for (std::size_t vi = 0; vi + 2 < copy.vertices.size(); ++vi)
                clip_triangle(&copy.vertices[vi], &copy.vertices[vi + 1], &copy.vertices[vi + 2]);
        }
        out.commands.push_back(std::move(clipped));
    }
    require(vertex_index == base.slots.size(), "polygon re-projection slot stream does not cover the frame");
    (void)w_near; // the GL raster clips at the source near plane in a later pass
    return out;
}
} // namespace sgn::gl
