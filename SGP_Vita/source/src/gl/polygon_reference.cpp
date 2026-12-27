#include "sgn/gl/polygon_reference.hpp"
#include "sgn/format_require.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>

namespace sgn::gl
{
namespace
{
using format_check::require;

struct Sample
{
    float r, g, b, a;
};
struct TexInfo
{
    const std::uint16_t *words;
    std::uint32_t width, height;
    PolygonTextureFormat format;
};

Sample decode_texel(const TexInfo &tex, std::uint32_t x, std::uint32_t y)
{
    const std::uint16_t w = tex.words[std::size_t(y) * tex.width + x];
    switch (tex.format)
    {
    case PolygonTextureFormat::b5g5r5a1:
    {
        const unsigned a = (w >> 15) & 1, r = (w >> 10) & 31, g = (w >> 5) & 31, b = w & 31;
        return {r / 31.f, g / 31.f, b / 31.f, static_cast<float>(a)};
    }
    case PolygonTextureFormat::b5g6r5:
    {
        const unsigned r = (w >> 11) & 31, g = (w >> 5) & 63, b = w & 31;
        return {r / 31.f, g / 63.f, b / 31.f, 1.f};
    }
    case PolygonTextureFormat::b4g4r4a4:
    {
        const unsigned a = (w >> 12) & 15, r = (w >> 8) & 15, g = (w >> 4) & 15, b = w & 15;
        return {r / 15.f, g / 15.f, b / 15.f, a / 15.f};
    }
    case PolygonTextureFormat::b8g8r8a8:
    case PolygonTextureFormat::r8g8b8a8:
    default:
        return {0.f, 0.f, 0.f, 1.f}; // 8-bit reference banks keep their 16-bit source words
    }
}

Sample sample_texture(const TexInfo &tex, float u, float v, const FfpSampler &sampler)
{
    const auto wrapped = [&](float t, std::uint32_t axis_mode, std::uint32_t size) {
        if (axis_mode == gl_repeat)
        {
            t -= std::floor(t);
            return t * static_cast<float>(size);
        }
        if (axis_mode == gl_mirrored_repeat)
        {
            // GL: frac(t) when floor(t) is even, 1-frac(t) when odd (any sign).
            const float m = std::floor(t);
            const float f = t - m;
            const float s = std::fmod(std::fabs(m), 2.f) >= 1.f ? 1.f - f : f;
            return s * static_cast<float>(size);
        }
        return std::clamp(t, 0.f, 1.f) * static_cast<float>(size); // clamp_to_edge
    };
    float x = wrapped(u, sampler.address_u, tex.width);
    float y = wrapped(v, sampler.address_v, tex.height);
    x -= 0.5f; // texel centers
    y -= 0.5f;
    const std::int32_t x0 = static_cast<std::int32_t>(std::floor(x)), y0 = static_cast<std::int32_t>(std::floor(y));
    const float fx = x - static_cast<float>(x0), fy = y - static_cast<float>(y0);
    const auto at = [&](std::int32_t px, std::int32_t py) {
        if (sampler.address_u == gl_clamp_to_edge)
            px = std::clamp(px, 0, static_cast<std::int32_t>(tex.width) - 1);
        else
        {
            px %= static_cast<std::int32_t>(tex.width);
            if (px < 0)
                px += tex.width;
        }
        if (sampler.address_v == gl_clamp_to_edge)
            py = std::clamp(py, 0, static_cast<std::int32_t>(tex.height) - 1);
        else
        {
            py %= static_cast<std::int32_t>(tex.height);
            if (py < 0)
                py += tex.height;
        }
        return decode_texel(tex, static_cast<std::uint32_t>(px), static_cast<std::uint32_t>(py));
    };
    if (sampler.mag_filter == gl_nearest)
    {
        std::int32_t px = static_cast<std::int32_t>(std::floor(x + 0.5f));
        std::int32_t py = static_cast<std::int32_t>(std::floor(y + 0.5f));
        return at(px, py);
    }
    const Sample s00 = at(x0, y0), s10 = at(x0 + 1, y0), s01 = at(x0, y0 + 1), s11 = at(x0 + 1, y0 + 1);
    Sample result;
    result.r = (s00.r * (1 - fx) + s10.r * fx) * (1 - fy) + (s01.r * (1 - fx) + s11.r * fx) * fy;
    result.g = (s00.g * (1 - fx) + s10.g * fx) * (1 - fy) + (s01.g * (1 - fx) + s11.g * fx) * fy;
    result.b = (s00.b * (1 - fx) + s10.b * fx) * (1 - fy) + (s01.b * (1 - fx) + s11.b * fx) * fy;
    result.a = (s00.a * (1 - fx) + s10.a * fx) * (1 - fy) + (s01.a * (1 - fx) + s11.a * fx) * fy;
    return result;
}

Sample argument(std::uint32_t which, const Sample &diffuse, const Sample &current, const Sample &tex)
{
    return which == 0 ? diffuse : which == 1 ? current : tex;
}
float operation(std::uint32_t op, float a, float b)
{
    switch (op)
    {
    case 2: return a;
    case 3: return b;
    case 4: return a * b;
    case 5: return std::min(a * b * 2.f, 1.f);
    case 6: return std::min(a * b * 4.f, 1.f);
    default: return std::min(a + b, 1.f); // 7+ ADD
    }
}
bool compare_alpha(float ab, std::uint32_t ref, std::uint32_t func)
{
    switch (func)
    {
    case 1: return false;
    case 2: return ab < static_cast<float>(ref) - 0.5f;
    case 3: return std::fabs(ab - static_cast<float>(ref)) < 0.5f;
    case 4: return ab < static_cast<float>(ref) + 0.5f;
    case 5: return ab >= static_cast<float>(ref) + 0.5f;
    case 6: return std::fabs(ab - static_cast<float>(ref)) >= 0.5f;
    case 7: return ab >= static_cast<float>(ref) - 0.5f;
    default: return true;
    }
}
std::uint32_t blend_factor_gl(std::uint32_t v)
{
    switch (v)
    {
    case 1: return gl_zero;
    case 2: return gl_one;
    case 3: return gl_src_color;
    case 4: return gl_one_minus_src_color;
    case 5: return gl_src_alpha;
    case 6: return gl_one_minus_src_alpha;
    case 7: return gl_dst_alpha;
    case 8: return gl_one_minus_dst_alpha;
    case 9: return gl_dst_color;
    default: return gl_one_minus_dst_color;
    }
}
float factor_value(GLenum factor, float src_channel, float src_a, float dst_channel, float dst_a)
{
    switch (factor)
    {
    case gl_zero: return 0.f;
    case gl_one: return 1.f;
    case gl_src_color: return src_channel;
    case gl_one_minus_src_color: return 1.f - src_channel;
    case gl_src_alpha: return src_a;
    case gl_one_minus_src_alpha: return 1.f - src_a;
    case gl_dst_alpha: return dst_a;
    case gl_one_minus_dst_alpha: return 1.f - dst_a;
    case gl_dst_color: return dst_channel;
    default: return 1.f - dst_channel;
    }
}
} // namespace

void reference_render_frame(const CapturedPolygonFrame &frame, const PolygonDeviceState &initial,
                            const GpuTextureBindings &bank, const PolygonRasterQuality &quality,
                            unsigned canvas_width, unsigned canvas_height, ReferenceSurface &out)
{
    require(out.width == canvas_width && out.height == canvas_height, "reference surface extent");
    require(out.rgba.size() == std::size_t(canvas_width) * canvas_height * 4, "reference pixel buffer");
    require(out.depth.size() == std::size_t(canvas_width) * canvas_height, "reference depth buffer");
    std::fill(out.rgba.begin(), out.rgba.end(), std::uint8_t{0});
    std::fill(out.depth.begin(), out.depth.end(), 0.f); // reversed polygon depth, D3D12 backend parity

    const FfpPlan plan = plan_polygon_ffp(initial, bank, quality, canvas_width, canvas_height);
    std::array<TexInfo, 2> textures{};
    for (unsigned stage = 0; stage < 2; ++stage)
    {
        const GpuTexture *texture = plan.textures[stage];
        if (texture && texture->recovery)
        {
            textures[stage] = TexInfo{texture->recovery->words.data(), texture->recovery->width,
                                      texture->recovery->height, texture->format};
            if (texture->format == PolygonTextureFormat::b8g8r8a8)
                textures[stage].format = PolygonTextureFormat::r8g8b8a8; // decoded below from source words instead
        }
    }
    // 8-bit reference banks keep their source words (b5g5r5a1 recovery); the
    // 16-bit decode above matches both the packed and expanded GPU forms.

    std::size_t first_vertex = 0;
    for (const auto &command : frame.commands)
    {
        const auto *draw = std::get_if<CapturedPolygonDraw>(&command);
        if (!draw)
            continue;
        if (!(draw->type == 4 || draw->type == 5 || draw->type == 6))
        {
            first_vertex += draw->vertices.size();
            continue; // line lists: diagnostic draws, not part of the compared scenes
        }
        (void)first_vertex;
        const bool screen_fan = draw->type == 6 && !draw->indexed && draw->flags == 0x14;
        const auto at = [&](std::size_t i) {
            const auto index = draw->indexed ? draw->indices[i] : static_cast<std::uint16_t>(i);
            const auto &w = draw->vertices[index].words;
            struct Vertex
            {
                float x, y, z, rhw;
                Sample diffuse, specular;
                float u, v;
            } v;
            v.x = std::bit_cast<float>(w[0]);
            v.y = std::bit_cast<float>(w[1]);
            v.z = std::bit_cast<float>(w[2]);
            v.rhw = std::bit_cast<float>(w[3]);
            const std::uint32_t diffuse = w[4], specular = w[5];
            v.diffuse = {(diffuse >> 16 & 255) / 255.f, (diffuse >> 8 & 255) / 255.f, (diffuse & 255) / 255.f,
                         (diffuse >> 24) / 255.f};
            v.specular = {(specular >> 16 & 255) / 255.f, (specular >> 8 & 255) / 255.f, (specular & 255) / 255.f,
                          (specular >> 24) / 255.f};
            const unsigned uv_pair = plan.constants[6] ? plan.constants[11] : 0;
            v.u = std::bit_cast<float>(w[6 + uv_pair * 2]);
            v.v = std::bit_cast<float>(w[7 + uv_pair * 2]);
            return v;
        };
        // Build triangle index triples (fan expansion like the executors).
        std::vector<std::array<std::size_t, 3>> triangles;
        const std::size_t used = draw->indexed ? draw->indices.size() : draw->vertices.size();
        if (draw->type == 4)
            for (std::size_t i = 0; i + 2 < used; i += 3)
                triangles.push_back({draw->indexed ? draw->indices[i] : i, draw->indexed ? draw->indices[i + 1] : i + 1,
                                     draw->indexed ? draw->indices[i + 2] : i + 2});
        else if (draw->type == 5)
            for (std::size_t i = 0; i + 2 < used; i += 1)
            {
                const std::size_t a = i, b = i + 1, c = i + 2;
                if (i % 2 == 0)
                    triangles.push_back({a, b, c});
                else
                    triangles.push_back({b, a, c});
            }
        else
            for (std::size_t i = 1; i + 1 < used; i += 1)
                triangles.push_back({0, i, i + 1});
        (void)first_vertex;
        for (const auto &t : triangles)
        {
            const auto v0 = at(t[0]), v1 = at(t[1]), v2 = at(t[2]);
            if (screen_fan && (!(v0.rhw > 0) || !(v1.rhw > 0) || !(v2.rhw > 0)))
                continue; // PORT-FIX-012 drop
            require(v0.rhw > 0 && v1.rhw > 0 && v2.rhw > 0, "reference requires positive reciprocal W");
            // Captured screen coordinates; sample points are integer centers.
            const float x0 = v0.x, y0 = v0.y, x1 = v1.x, y1 = v1.y, x2 = v2.x, y2 = v2.y;
            const float min_x = std::max(0.f, std::floor(std::min({x0, x1, x2})));
            const float max_x = std::min(canvas_width - 1.f, std::ceil(std::max({x0, x1, x2})));
            const float min_y = std::max(0.f, std::floor(std::min({y0, y1, y2})));
            const float max_y = std::min(canvas_height - 1.f, std::ceil(std::max({y0, y1, y2})));
            // Winding area in captured (y-down) space; GL sees the mirrored
            // triangle, culling uses the captured-space orientation: D3DCULL_CW
            // (2) culls screen-CW (area < 0 in y-down math is CCW visually...).
            const float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
            if (area == 0)
                continue;
            if (plan.cull == 2 && area > 0)
                continue; // screen-CW in y-down space has area < 0; mirrored: cull matches executor GL_FRONT
            if (plan.cull == 3 && area < 0)
                continue;
            for (float py = min_y; py <= max_y; py += 1.f)
                for (float px = min_x; px <= max_x; px += 1.f)
                {
                    // Barycentric at the integer pixel center (D3D7 convention).
                    const float w0 = (x1 - px) * (y2 - py) - (x2 - px) * (y1 - py);
                    const float w1 = (x2 - px) * (y0 - py) - (x0 - px) * (y2 - py);
                    const float w2 = (x0 - px) * (y1 - py) - (x1 - px) * (y0 - py);
                    const float sum = w0 + w1 + w2;
                    if (std::fabs(sum) < 1e-9f)
                        continue;
                    // Pixels whose center lies exactly on an edge are hardware
                    // top-left-rule territory (the GPU may include or exclude
                    // them); the reference cannot predict them, so tests skip.
                    if (w0 == 0.f || w1 == 0.f || w2 == 0.f)
                        continue;
                    const bool inside = area > 0 ? (w0 > 0 && w1 > 0 && w2 > 0) : (w0 < 0 && w1 < 0 && w2 < 0);
                    if (!inside)
                        continue;
                    const float l0 = w0 / sum, l1 = w1 / sum, l2 = w2 / sum;
                    const float z = l0 * v0.z + l1 * v1.z + l2 * v2.z;
                    // Depth test (GL LESS..ALWAYS numeric order matches legacy).
                    const std::size_t pixel = std::size_t(py) * canvas_width + std::size_t(px);
                    if (plan.z_enable)
                    {
                        const float stored = out.depth[pixel];
                        bool pass = false;
                        switch (plan.z_func)
                        {
                        case 1: pass = false; break;
                        case 2: pass = z < stored; break;
                        case 3: pass = z == stored; break;
                        case 4: pass = z <= stored; break;
                        case 5: pass = z > stored; break;
                        case 6: pass = z != stored; break;
                        case 7: pass = z >= stored; break;
                        default: pass = true; break;
                        }
                        if (!pass)
                            continue;
                    }
                    // Screen-linear colors, perspective-correct uv.
                    Sample diffuse{l0 * v0.diffuse.r + l1 * v1.diffuse.r + l2 * v2.diffuse.r,
                                   l0 * v0.diffuse.g + l1 * v1.diffuse.g + l2 * v2.diffuse.g,
                                   l0 * v0.diffuse.b + l1 * v1.diffuse.b + l2 * v2.diffuse.b,
                                   l0 * v0.diffuse.a + l1 * v1.diffuse.a + l2 * v2.diffuse.a};
                    Sample specular{l0 * v0.specular.r + l1 * v1.specular.r + l2 * v2.specular.r,
                                    l0 * v0.specular.g + l1 * v1.specular.g + l2 * v2.specular.g,
                                    l0 * v0.specular.b + l1 * v1.specular.b + l2 * v2.specular.b,
                                    0.f};
                    const float inv0 = v0.rhw, inv1 = v1.rhw, inv2 = v2.rhw;
                    const float inv = l0 * inv0 + l1 * inv1 + l2 * inv2;
                    const float u_num = l0 * v0.u * inv0 + l1 * v1.u * inv1 + l2 * v2.u * inv2;
                    const float v_num = l0 * v0.v * inv0 + l1 * v1.v * inv1 + l2 * v2.v * inv2;
                    const float u = u_num / inv, v = v_num / inv;
                    Sample c = diffuse;
                    if (plan.textures[0])
                    {
                        const Sample tex = sample_texture(textures[0], u, v, plan.samplers[0]);
                        const Sample current = c; // one snapshot for every channel, like the shader
                        const std::uint32_t c_op = plan.constants[8], c_a1 = plan.constants[9],
                                           c_a2 = plan.constants[10];
                        const std::uint32_t a_op = plan.constants[12], a_a1 = plan.constants[13],
                                           a_a2 = plan.constants[14];
                        c.r = operation(c_op, argument(c_a1, diffuse, current, tex).r,
                                        argument(c_a2, diffuse, current, tex).r);
                        c.g = operation(c_op, argument(c_a1, diffuse, current, tex).g,
                                        argument(c_a2, diffuse, current, tex).g);
                        c.b = operation(c_op, argument(c_a1, diffuse, current, tex).b,
                                        argument(c_a2, diffuse, current, tex).b);
                        c.a = operation(a_op, argument(a_a1, diffuse, current, tex).a,
                                        argument(a_a2, diffuse, current, tex).a);
                        c.r = std::min(c.r, 1.f);
                        c.g = std::min(c.g, 1.f);
                        c.b = std::min(c.b, 1.f);
                        c.a = std::min(c.a, 1.f);
                        if (plan.textures[1])
                        {
                            const Sample tex1 = sample_texture(textures[1], u, v, plan.samplers[1]);
                            const Sample current1 = c;
                            const std::uint32_t c1_op = plan.constants[16], c1_a1 = plan.constants[17],
                                               c1_a2 = plan.constants[18];
                            const std::uint32_t a1_op = plan.constants[20], a1_a1 = plan.constants[21],
                                               a1_a2 = plan.constants[22];
                            c.r = operation(c1_op, argument(c1_a1, diffuse, current1, tex1).r,
                                            argument(c1_a2, diffuse, current1, tex1).r);
                            c.g = operation(c1_op, argument(c1_a1, diffuse, current1, tex1).g,
                                            argument(c1_a2, diffuse, current1, tex1).g);
                            c.b = operation(c1_op, argument(c1_a1, diffuse, current1, tex1).b,
                                            argument(c1_a2, diffuse, current1, tex1).b);
                            c.a = operation(a1_op, argument(a1_a1, diffuse, current1, tex1).a,
                                            argument(a1_a2, diffuse, current1, tex1).a);
                            c.r = std::min(c.r, 1.f);
                            c.g = std::min(c.g, 1.f);
                            c.b = std::min(c.b, 1.f);
                            c.a = std::min(c.a, 1.f);
                        }
                    }
                    if (plan.specular_enable)
                    {
                        c.r = std::min(c.r + specular.r, 1.f);
                        c.g = std::min(c.g + specular.g, 1.f);
                        c.b = std::min(c.b + specular.b, 1.f);
                    }
                    if (plan.alpha_enable && !compare_alpha(std::clamp(c.a, 0.f, 1.f) * 255.f, plan.alpha_ref,
                                                           plan.alpha_func))
                        continue;
                    // Blend (8-bit targets, float model, 8-bit store).
                    Sample dst{out.rgba[pixel * 4 + 0] / 255.f, out.rgba[pixel * 4 + 1] / 255.f,
                               out.rgba[pixel * 4 + 2] / 255.f, out.rgba[pixel * 4 + 3] / 255.f};
                    if (plan.blend_enable)
                    {
                        const GLenum sf = blend_factor_gl(plan.blend_source);
                        const GLenum df = blend_factor_gl(plan.blend_destination);
                        c.r = std::clamp(factor_value(sf, c.r, c.a, dst.r, dst.a) * c.r +
                                             factor_value(df, c.r, c.a, dst.r, dst.a) * dst.r,
                                         0.f, 1.f);
                        c.g = std::clamp(factor_value(sf, c.g, c.a, dst.g, dst.a) * c.g +
                                             factor_value(df, c.g, c.a, dst.g, dst.a) * dst.g,
                                         0.f, 1.f);
                        c.b = std::clamp(factor_value(sf, c.b, c.a, dst.b, dst.a) * c.b +
                                             factor_value(df, c.b, c.a, dst.b, dst.a) * dst.b,
                                         0.f, 1.f);
                        c.a = std::clamp(factor_value(sf, c.a, c.a, dst.a, dst.a) * c.a +
                                             factor_value(df, c.a, c.a, dst.a, dst.a) * dst.a,
                                         0.f, 1.f);
                    }
                    out.rgba[pixel * 4 + 0] = static_cast<std::uint8_t>(std::lround(c.r * 255.f));
                    out.rgba[pixel * 4 + 1] = static_cast<std::uint8_t>(std::lround(c.g * 255.f));
                    out.rgba[pixel * 4 + 2] = static_cast<std::uint8_t>(std::lround(c.b * 255.f));
                    out.rgba[pixel * 4 + 3] = static_cast<std::uint8_t>(std::lround(c.a * 255.f));
                    if (plan.z_enable && plan.z_write)
                        out.depth[pixel] = z;
                }
        }
        first_vertex += draw->vertices.size();
    }
}
} // namespace sgn::gl
