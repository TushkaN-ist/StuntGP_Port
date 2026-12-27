#include "sgn/gl/polygon_gl.hpp"

// VITA STUNTGP PORT: draw calls issued by the last rasterized submission
// (diagnostic for the draw-call overhead profile on device).
#if defined(SGN_VITA_PHASE_PROFILE)
namespace sgn::gl { unsigned vita_frame_draw_calls = 0; }
#endif
#if defined(__VITA__)
#include "gxm/device.hpp"
#include "gxm/programs.hpp"
#include "gxm/textures.hpp"
#include "vita_race_atlas.hpp"
#endif
#include "sgn/format_require.hpp"
#include "sgn/host_wide_layout.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <limits>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace sgn::gl
{
namespace
{
using format_check::require;

constexpr bool finite_word(std::uint32_t word) noexcept
{
    return (word & 0x7F800000u) != 0x7F800000u;
}
static_assert(finite_word(0x00000000u) && finite_word(0x7F7FFFFFu) && !finite_word(0x7F800000u) &&
              !finite_word(0xFF800000u));
constexpr std::uint32_t duplicate_token = 0x80000000u;

std::uint32_t boolean(std::uint32_t v)
{
    require(v <= 1, "polygon device Boolean state outside supported domain");
    return v;
}
std::uint32_t comparison(std::uint32_t v)
{
    require(v >= 1 && v <= 8, "polygon device comparison state outside supported domain");
    return v;
}
std::uint32_t blend(std::uint32_t v)
{
    require(v >= 1 && v <= 10, "polygon device blend state outside supported domain");
    return v;
}
std::uint32_t value(const std::optional<std::uint32_t> &v)
{
    require(v.has_value(), "polygon device state has no explicit initialization");
    return *v;
}
std::uint32_t rs(const PolygonDeviceState &state, unsigned i)
{
    try
    {
        return value(state.render.at(i));
    }
    catch (...)
    {
        std::fprintf(stderr, "polygon rs(%u) threw (render size %zu)\n", i, state.render.size());
        throw;
    }
}
std::uint32_t ts(const PolygonDeviceState &state, unsigned stage, unsigned i)
{
    try
    {
        return value(state.stage.at(stage).at(i));
    }
    catch (...)
    {
        std::fprintf(stderr, "polygon ts(%u, %u) threw\n", stage, i);
        throw;
    }
}

constexpr std::uint32_t address_mode(std::uint32_t v) noexcept
{
    return v == 1 ? gl_repeat : v == 2 ? gl_mirrored_repeat : gl_clamp_to_edge; // 1 wrap, 2 mirror, 3 clamp
}
constexpr std::uint32_t point_line_filter(std::uint32_t v) noexcept
{
    return v == 2 ? gl_linear : gl_nearest;
}

// Port of polygon_d3d12.cpp sampler(): the same captured stage words, the same
// qualification domain (wrap/mirror/clamp, point/linear min+mag, mip 0..2) and
// the same R23 quality upgrade rule (LINEAR min+mag stages only), mapped onto
// the shared sampler constants used by the native texture owner.
FfpSampler compute_sampler(const PolygonDeviceState &state, unsigned stage, const PolygonRasterQuality &quality)
{
    const auto u = ts(state, stage, 13), v = ts(state, stage, 14), mag = ts(state, stage, 16), min = ts(state, stage, 17),
               mip = ts(state, stage, 18);
    require(u >= 1 && u <= 3 && v >= 1 && v <= 3, "polygon sampler address outside wrap/mirror/clamp domain");
    require(mag >= 1 && mag <= 2 && min >= 1 && min <= 2 && mip <= 2,
            "polygon sampler filter outside point/linear domain");
    FfpSampler s;
    s.address_u = address_mode(u);
    s.address_v = address_mode(v);
    s.mip_select = mip;
    const bool upgraded = quality.filter != PolygonRasterQuality::Filter::original && min == 2 && mag == 2;
    if (upgraded)
    {
        s.min_filter = gl_linear_mipmap_linear;
        s.mag_filter = gl_linear;
        s.mipmaps = true;
    }
    else
    {
        s.mipmaps = mip == 2;
        s.min_filter = s.mipmaps ? (min == 2 ? gl_linear_mipmap_linear : gl_nearest_mipmap_linear)
                                 : point_line_filter(min);
        s.mag_filter = point_line_filter(mag);
    }
    return s;
}

// Port of polygon_d3d12.cpp validate_stage(): constants k[8+stage*8 .. +7] and
// the stage sampler. The stage-1 alpha-op platform policy (world multitexture
// enables stage1 COLOROP=ADD and leaves ALPHAOP at the D3D7 DISABLE default:
// pass the previous stage alpha through as SELECTARG1(CURRENT)) is preserved.
void validate_stage(std::array<std::uint32_t, 24> &constants, std::array<FfpSampler, 2> &samplers,
                    const PolygonDeviceState &state, unsigned stage, const PolygonRasterQuality &quality)
{
    const auto start = 8 + stage * 8;
    for (unsigned component = 0; component < 2; ++component)
    {
        const auto offset = start + component * 4;
        const auto op = ts(state, stage, 1 + component * 3);
        if (component == 1 && stage != 0 && op == 1)
        {
            constants[offset] = 2;
            constants[offset + 1] = 1;
            constants[offset + 2] = 1;
            continue;
        }
        require(op >= 2 && op <= 7, "polygon texture operation outside qualified platform subset");
        constants[offset] = op;
        for (unsigned a = 1; a <= 2; ++a)
        {
            auto arg = ts(state, stage, 1 + component * 3 + a);
            require(arg <= 2, "polygon texture argument outside diffuse/current/texture subset");
            constants[offset + a] = arg;
        }
    }
    constants[start + 3] = ts(state, stage, 11);
    require(constants[start + 3] <= 1, "polygon texture coordinate index outside FVF2C4");
    samplers[stage] = compute_sampler(state, stage, quality);
}

// The full fixed-function plan of one device state (the recorder's plan_state).
// `token_index` maps bank tokens to entries with the duplicate-token flag set;
// the public plan_polygon_ffp builds it, the executor reuses its own.
const GpuTexture *cached_texture(std::uint32_t token, const GpuTextureBindings &bank,
                                 const std::unordered_map<std::uint32_t, std::uint32_t> &token_index)
{
    if (token == 0)
        return nullptr;
    const auto slot = token_index.find(token);
    require(slot != token_index.end(), "polygon texture token has no retained GPU resource");
    const auto index = slot->second;
    require((index & duplicate_token) == 0, "duplicate polygon texture token");
    const auto *found = &bank.entries[index];
    require(found->name != 0, "polygon texture token has no retained GPU resource");
    require(found->format == PolygonTextureFormat::r8g8b8a8 || found->format == PolygonTextureFormat::b8g8r8a8 ||
                found->format == PolygonTextureFormat::b5g5r5a1 || found->format == PolygonTextureFormat::b5g6r5 ||
                found->format == PolygonTextureFormat::b4g4r4a4,
            "polygon texture format must preserve unorm component arithmetic");
    return found;
}

template <class Resolve>
FfpPlan build_pipeline(const PolygonDeviceState &state, const PolygonRasterQuality &quality,
                       std::uint32_t canvas_width, std::uint32_t canvas_height, Resolve resolve)
{
    FfpPlan plan;
    require(rs(state, 4) == 1 && rs(state, 8) == 3 && rs(state, 9) == 2,
            "polygon GPU requires source perspective/solid/Gouraud state");
    require(rs(state, 28) == 0, "polygon GPU fog-enabled path is not implemented");
    require(rs(state, 41) == 0, "polygon GPU legacy color-key-enabled path is not qualified");
    auto cull = rs(state, 22);
    require(cull >= 1 && cull <= 3, "polygon cull state outside source domain");
    plan.z_enable = rs(state, 7) != 0;
    plan.z_write = boolean(rs(state, 14)) != 0;
    plan.z_func = comparison(rs(state, 23));
    plan.blend_enable = boolean(rs(state, 27)) != 0;
    plan.blend_source = blend(rs(state, 19));
    plan.blend_destination = blend(rs(state, 20));
    plan.cull = cull;
    auto &k = plan.constants;
    k[0] = canvas_width;
    k[1] = canvas_height;
    k[2] = boolean(rs(state, 15));
    k[3] = rs(state, 24);
    require(k[3] <= 255, "polygon alpha reference outside byte domain");
    k[4] = comparison(rs(state, 25));
    k[5] = boolean(rs(state, 29));
    plan.alpha_enable = k[2] != 0;
    plan.alpha_ref = k[3];
    plan.alpha_func = k[4];
    plan.specular_enable = k[5] != 0;
    // Inactive stages keep the recorder's exact inactive descriptor: point
    // filters, clamp addressing (their sampler may still bind the white 1x1).
    for (auto &sampler : plan.samplers)
        sampler = FfpSampler{gl_nearest, gl_nearest, false, gl_clamp_to_edge, gl_clamp_to_edge, 0};
    bool enabled = true;
    for (unsigned s = 0; s < 2 && enabled; ++s)
    {
        const auto op = ts(state, s, 1);
        if (op == 1)
        {
            enabled = false;
            continue;
        }
        const auto token = state.texture[s].value_or(0);
        if (!token)
        {
            enabled = false;
            continue;
        }
        k[6 + s] = 1;
        plan.textures[s] = resolve(token);
        validate_stage(k, plan.samplers, state, s, quality);
    }
    return plan;
}

FfpPlan plan_from_state(const PolygonDeviceState &state, const GpuTextureBindings &bank,
                        const PolygonRasterQuality &quality, std::uint32_t width, std::uint32_t height,
                        const std::unordered_map<std::uint32_t,std::uint32_t> &index)
{
    return build_pipeline(state,quality,width,height,[&](auto token){return cached_texture(token,bank,index);});
}
} // namespace

#if defined(__VITA__)
FfpPlan vita_pipeline(const PolygonDeviceState &state)
{
    return build_pipeline(state,{},0,0,[](auto) -> const GpuTexture * { return nullptr; });
}
#endif

FfpPlan plan_polygon_ffp(const PolygonDeviceState &state, const GpuTextureBindings &bank,
                         const PolygonRasterQuality &quality, std::uint32_t canvas_width, std::uint32_t canvas_height)
{
    std::unordered_map<std::uint32_t, std::uint32_t> token_index;
    token_index.reserve(bank.entries.size());
    for (std::uint32_t i = 0; i < bank.entries.size(); ++i)
    {
        if (auto earlier = token_index.find(bank.entries[i].token); earlier != token_index.end())
            earlier->second |= duplicate_token;
        else
            token_index.emplace(bank.entries[i].token, i);
    }
    return plan_from_state(state, bank, quality, canvas_width, canvas_height, token_index);
}

namespace
{

bool race_modulation(const FfpPlan &plan)
{
    const auto &k = plan.constants;
    return (!plan.alpha_enable || plan.alpha_func == 7) && !plan.textures[1] &&
           (!plan.textures[0] || (k[8] == 4 && k[9] == 2 && k[10] == 0 && k[11] == 0 &&
                                  k[12] == 4 && k[13] == 2 && k[14] == 0));
}

using VertexOut = retail::PolygonSubmissionVertex;
constexpr std::size_t vertex_stride = sizeof(VertexOut);
static_assert(vertex_stride == 40);

// The GXM 16-bit vertex index source admits indices [0,64000), a
// slightly smaller domain than the original WORD geometry.
constexpr std::size_t stream_vertices = 64000;
constexpr std::size_t batch_indices = 63996; // whole lines, triangles and 4-byte alignment

struct PlannedDraw
{
    std::uint32_t type{};
    std::size_t vertex_base{};
    std::size_t vertex_offset{}, vertex_count{};
    std::size_t index_offset{}, index_count{};
    std::size_t plan_index{};
    const VertexOut *source{};
    const vita::WorldState *geometry{};
    std::array<float,2> atlas_region{};
    bool atlas_opaque{}, dual_atlas{};
    bool atlas_direct{}, atlas_repeat{};
};

using VertexChunks = std::vector<std::vector<VertexOut>>;

// Only an individual source draw over 64000 vertices needs remapping.
// Keep complete primitives in order. Copy vertices once per chunk, with
// every colour and float word unchanged. The source index array has
// already been range-checked and all strips/fans expanded to triangles.
void split_large_draw(std::vector<PlannedDraw> &planned, std::vector<std::uint16_t> &indices,
                      VertexChunks &chunks, std::size_t &total)
{
    const PlannedDraw original = planned.back();
    planned.pop_back();
    total = original.vertex_offset;
    const auto step = original.type == 2 ? 2u : 3u;
    constexpr auto unused = std::numeric_limits<std::uint16_t>::max();
    std::vector<std::uint16_t> remap(original.vertex_count, unused);
    std::size_t pos = original.index_offset;
    const auto end = pos + original.index_count;
    while (pos < end)
    {
        auto &vertices = chunks.emplace_back();
        vertices.reserve(std::min(stream_vertices, end - pos));
        auto &part = planned.emplace_back(original);
        part.vertex_base = part.vertex_offset = total;
        part.index_offset = pos;
        while (pos < end && vertices.size() + step <= stream_vertices)
            for (unsigned j = 0; j < step; ++j)
            {
                auto &index = indices[pos++];
                auto &local = remap[index];
                if (local == unused)
                {
                    local = static_cast<std::uint16_t>(vertices.size());
                    vertices.push_back(original.source[index]);
                }
                index = local;
            }
        part.source = vertices.data();
        part.vertex_count = vertices.size();
        part.index_count = pos - part.index_offset;
        total += part.vertex_count;
        if (pos < end)
            std::fill(remap.begin(), remap.end(), unused);
    }
}

constexpr SceGxmDepthFunc depth_functions[] = {
    SCE_GXM_DEPTH_FUNC_NEVER, SCE_GXM_DEPTH_FUNC_LESS, SCE_GXM_DEPTH_FUNC_EQUAL,
    SCE_GXM_DEPTH_FUNC_LESS_EQUAL, SCE_GXM_DEPTH_FUNC_GREATER, SCE_GXM_DEPTH_FUNC_NOT_EQUAL,
    SCE_GXM_DEPTH_FUNC_GREATER_EQUAL, SCE_GXM_DEPTH_FUNC_ALWAYS
};

// State belongs only to one render(). Presentation, other cameras and
// overlays can replace every binding between calls.
struct RasterState
{
    SceGxmContext *ctx;
    const FfpPlan *previous{};
    bool lines{};
    std::size_t base{std::numeric_limits<std::size_t>::max()};

    void polygon_mode(bool line)
    {
        const auto mode = line ? SCE_GXM_POLYGON_MODE_LINE : SCE_GXM_POLYGON_MODE_TRIANGLE_FILL;
        sceGxmSetFrontPolygonMode(ctx, mode);
        sceGxmSetBackPolygonMode(ctx, mode);
        if (line)
        {
            sceGxmSetFrontPointLineWidth(ctx, 1);
            sceGxmSetBackPointLineWidth(ctx, 1);
        }
        lines = line;
    }

    void apply(const FfpPlan &plan, bool line)
    {
        if (!previous || previous->cull != plan.cull || lines != line)
        {
            // The shader maps screen coordinates to Y-up NDC and the
            // device viewport maps them back to a top-left surface.
            const auto cull = line || plan.cull == 1 ? SCE_GXM_CULL_NONE :
                              plan.cull == 2 ? SCE_GXM_CULL_CW : SCE_GXM_CULL_CCW;
            sceGxmSetCullMode(ctx, cull);
        }
        if (!previous || lines != line)
            polygon_mode(line);
        if (previous == &plan)
            return;
        if (!previous || previous->z_enable != plan.z_enable || previous->z_func != plan.z_func)
        {
            const auto depth = plan.z_enable ? depth_functions[plan.z_func - 1] : SCE_GXM_DEPTH_FUNC_ALWAYS;
            sceGxmSetFrontDepthFunc(ctx, depth);
            sceGxmSetBackDepthFunc(ctx, depth);
        }
        if (!previous || previous->z_enable != plan.z_enable || previous->z_write != plan.z_write)
        {
            const auto writes = plan.z_enable && plan.z_write ? SCE_GXM_DEPTH_WRITE_ENABLED :
                                                                 SCE_GXM_DEPTH_WRITE_DISABLED;
            sceGxmSetFrontDepthWriteEnable(ctx, writes);
            sceGxmSetBackDepthWriteEnable(ctx, writes);
        }
        for (unsigned unit = 0; unit < 2; ++unit)
            if (!previous || previous->textures[unit] != plan.textures[unit] ||
                previous->samplers[unit] != plan.samplers[unit])
                gxm::bind_texture(unit, plan.textures[unit] ? plan.textures[unit]->name : 0, plan.samplers[unit]);
        previous = &plan;
    }
};
} // namespace

struct PolygonGL::Impl
{
    PolygonRasterQuality quality;
    RaceAtlas atlas;
    std::size_t frame_draw_count{};
    std::vector<PlannedDraw> planned;
    std::vector<FfpPlan> raster_plans;
    std::vector<std::uint16_t> indices;
    std::unordered_map<std::uint32_t, std::uint32_t> token_index;
    std::vector<std::uint32_t> indexed_tokens;

    explicit Impl(const PolygonRasterQuality &q) : quality(q) {}
};

PolygonGL::PolygonGL(const PolygonRasterQuality &quality) : impl_(std::make_unique<Impl>(quality)) {}
std::size_t PolygonGL::last_draws() const noexcept { return impl_->frame_draw_count; }
PolygonGL::~PolygonGL() = default;
void PolygonGL::set_raster_quality(const PolygonRasterQuality &quality) { impl_->quality = quality; }
const PolygonRasterQuality &PolygonGL::raster_quality() const noexcept { return impl_->quality; }

void PolygonGL::render(const CapturedPolygonFrame &frame, const PolygonDeviceState &initial_state,
                       const GpuTextureBindings &bank, std::uint32_t target_width, std::uint32_t target_height,
                       const PolygonLogicalRasterExtent *retained_canvas)
{
    Impl &impl = *impl_;
    const auto plan_start = sceKernelGetProcessTimeWide();
    impl.atlas.prepare(bank, frame, initial_state);
    // Flat bank index with duplicate detection (the recorder's cached_texture).
    auto &token_index = impl.token_index;
    // A recorded bank is immutable. Compare the token sequence so address reuse,
    // texture replacements and duplicate tokens preserve the same lookup result.
    if (!std::equal(bank.entries.begin(), bank.entries.end(), impl.indexed_tokens.begin(), impl.indexed_tokens.end(),
                    [](const auto &entry, std::uint32_t token) { return entry.token == token; }))
    {
        token_index.clear();
        token_index.reserve(bank.entries.size());
        impl.indexed_tokens.clear();
        impl.indexed_tokens.reserve(bank.entries.size());
        for (std::uint32_t i = 0; i < bank.entries.size(); ++i)
        {
            const auto token = bank.entries[i].token;
            auto [slot, inserted] = token_index.emplace(token, i);
            if (!inserted)
                slot->second |= duplicate_token;
            impl.indexed_tokens.push_back(token);
        }
    }
    // NEW HOST (R20 wide canvas, D3D12 record() parity): the captured extent is
    // the centre of a canvas that fills the whole target. Validation and the
    // plan stay against the logical extent; the shader canvas uniform receives
    // the extended canvas and the per-side offset (polygon_d3d12.cpp:1843).
    const PolygonLogicalRasterExtent logical =
        retained_canvas ? *retained_canvas : PolygonLogicalRasterExtent{target_width, target_height};
    const auto wide_layout = sgn::host_wide::compute_layout(target_width, target_height, sgn::host_wide::original_4x3());
    const bool wide_canvas = retained_canvas != nullptr && wide_layout.wide();
    float shader_canvas_width = static_cast<float>(logical.width);
    float shader_canvas_height = static_cast<float>(logical.height);
    float canvas_offset_x = 0.0f, canvas_offset_y = 0.0f;
    if (wide_canvas)
    {
        const double units_x = double(logical.width) / double(sgn::host_wide::source_width),
                     units_y = double(logical.height) / double(sgn::host_wide::source_height);
        shader_canvas_width = static_cast<float>(double(wide_layout.canvas_width) * units_x);
        shader_canvas_height = static_cast<float>(double(wide_layout.canvas_height) * units_y);
        canvas_offset_x = static_cast<float>(double(wide_layout.extend_x) * units_x);
        canvas_offset_y = static_cast<float>(double(wide_layout.extend_y) * units_y);
    }
    const auto plan_canvas_width = logical.width;
    const auto plan_canvas_height = logical.height;

    // ---- Phase 1: state walk, validation, planned draws (command order) ----
    PolygonDeviceState state = initial_state;
    // The track alternates between a small set of textures while its raster
    // and combiner state stays fixed. Keep validated plans within this render
    // call, where the bank, canvas and texture lifetimes are fixed.
    struct MaterialPlan
    {
        std::size_t revision{};
        std::uint32_t first{}, second{};
        FfpPlan plan{};
        RaceAtlas::Binding tile{};
    };
    std::array<MaterialPlan, 32> material_plans{};
    const MaterialPlan *prior_material = nullptr;
    const FfpPlan *pipeline = nullptr;
    std::uint32_t primary{}, secondary{};
    const RaceAtlas::Binding *current_tile = nullptr;
    std::size_t state_revision = 1;
    const FfpPlan *current_plan = nullptr;
    const auto plan_state = [&]() -> const FfpPlan & {
        if (current_plan)
            return *current_plan;
        const auto first = pipeline ? primary : state.texture[0].value_or(0);
        const auto second = pipeline ? secondary : state.texture[1].value_or(0);
        const std::uint32_t hash = first * 2654435761u + second * 2246822519u;
        auto &entry = material_plans[hash >> 27];
        if (entry.revision != state_revision || entry.first != first || entry.second != second)
        {
            // A non-null material change leaves both stages enabled exactly
            // as before. Sampler computation depends only on the stage words
            // and quality. Revalidate the new token even on a hash collision.
            if (first && prior_material && prior_material->revision == state_revision &&
                prior_material->second == second && prior_material->plan.textures[0])
            {
                const auto *texture = cached_texture(first, bank, token_index);
                if (prior_material != &entry)
                    entry.plan = prior_material->plan;
                entry.plan.textures[0] = texture;
            }
            else if (pipeline)
            {
                entry.plan = *pipeline;
                entry.plan.constants[0] = plan_canvas_width;
                entry.plan.constants[1] = plan_canvas_height;
                for (unsigned stage=0; stage<2 && pipeline->constants[6+stage]; ++stage)
                {
                    entry.plan.textures[stage] = cached_texture(stage ? second : first,bank,token_index);
                    auto &s = entry.plan.samplers[stage];
                    if (impl.quality.filter != PolygonRasterQuality::Filter::original &&
                        s.mag_filter == gl_linear && s.min_filter == gl_linear) {
                        s.min_filter = gl_linear_mipmap_linear;
                        s.mipmaps = true;
                    }
                }
            }
            else
                entry.plan = plan_from_state(state, bank, impl.quality, plan_canvas_width, plan_canvas_height, token_index);
            // 433C8D changes the first material and keeps a second map on UV1.
            // For an in-range UV0 we can map the first tile at upload time,
            // leaving both sets of fragment inputs for the normal combiner.
            const bool two_maps = entry.plan.textures[1] && entry.plan.constants[11] == 0 &&
                                  entry.plan.constants[19] == 1;
            entry.tile = entry.plan.textures[0] && (two_maps || race_modulation(entry.plan))
                             ? impl.atlas.locate(*entry.plan.textures[0], entry.plan.samplers[0])
                             : RaceAtlas::Binding{};
            entry.revision = state_revision;
            entry.first = first;
            entry.second = second;
        }
        current_tile = &entry.tile;
        prior_material = &entry;
        current_plan = &entry.plan;
        return *current_plan;
    };

    impl.indices.clear();
    auto &planned = impl.planned;
    planned.clear();
    auto &raster_plans = impl.raster_plans;
    raster_plans.clear();
    std::size_t last_raster_revision = 0;
    std::size_t vertices_total = 0;
    std::size_t source_draws = 0;
    VertexChunks oversized;
    struct Geometry
    {
        unsigned type;
        bool indexed;
        std::span<const retail::PolygonSubmissionVertex> vertices;
        std::span<const std::uint16_t> indices;
    };
    const auto plan_geometry = [&](const Geometry &c, bool screen_fan, bool world,
                                   const vita::WorldState *geometry = nullptr) {
        auto &plan = plan_state();
        const auto used = c.indexed ? c.indices.size() : c.vertices.size();
        require((c.type == 2 && used % 2 == 0) || (c.type == 4 && used % 3 == 0) ||
                    (c.type == 5 && (used == 0 || used >= 3)) || c.type == 6,
                "polygon primitive element count");
        const auto vertex_count = c.vertices.size();
        require(vertex_count <= 65536, "polygon draw exceeds WORD vertex domain");
        const unsigned uv0 = plan.constants[6] ? 6u + 2u * plan.constants[11] : 0u;
        const unsigned uv1 = plan.constants[7] ? 6u + 2u * plan.constants[19] : 0u;
        const auto finite_position = [](const auto &w) {
            return finite_word(w[0]) && finite_word(w[1]) && finite_word(w[2]) && finite_word(w[3]);
        };
        const auto finite_uv = [uv0, uv1](const auto &w) {
            return (!uv0 || (finite_word(w[uv0]) && finite_word(w[uv0 + 1]))) &&
                   (!uv1 || uv1 == uv0 || (finite_word(w[uv1]) && finite_word(w[uv1 + 1])));
        };
        // 432F60 fans are already projected and clipped in screen space.
        // At the eye plane a clipped corner can have undefined depth or UV.
        const auto &tile = *current_tile;
        const bool atlas = c.type != 2 && vertex_count && tile.region[0] != 0.f;
        bool direct = atlas;
        bool opaque = !plan.alpha_enable || plan.alpha_ref == 0 || tile.opaque;
        // World primitives can straddle the eye plane (TRACK13). The
        // shader reconstructs W and can clip the visible part itself.
        // Screen fans and invalid reciprocal values keep their old guards.
        const auto projectable = [&](const auto &w) {
            if (geometry) return true; // homogeneous eye clipping is done by GXM
            if (std::bit_cast<float>(w[3]) > 0.f)
                return true;
            return world &&
                   w[2] == w[3] && w[3] >= 0x80800000u && w[3] < 0xff800000u;
        };
        bool filter_primitives = false;
        for (std::size_t vertex_index = 0; vertex_index < c.vertices.size(); ++vertex_index)
        {
            const auto &w = c.vertices[vertex_index].words;
            const bool valid_position = finite_position(w);
            const bool valid_uv = finite_uv(w);
            if (screen_fan && (!valid_position || !valid_uv))
            {
                filter_primitives = true;
                continue;
            }
            require(valid_position, "nonfinite polygon GPU XYZRHW");
            if (!projectable(w))
            {
                filter_primitives = true;
                continue;
            }
            require(valid_uv, "polygon GPU active UV pair is nonfinite");
            // Classify only the vertices that can reach the rasterizer. The
            // atlas path always uses UV0. Do this while the data are hot
            // instead of walking the same vertices twice after validation.
            if (atlas)
            {
                if (plan.alpha_enable && ((geometry && geometry->lit) || (w[4] >> 24) < plan.alpha_ref))
                    opaque = false;
                if (direct)
                {
                    const float u = std::bit_cast<float>(w[6]), v = std::bit_cast<float>(w[7]);
                    direct = u >= tile.min_u && u <= tile.max_u && v >= tile.min_v && v <= tile.max_v;
                }
            }
        }
        const auto previous_base = planned.empty() ? 0u : planned.back().vertex_base;
        auto &draw = planned.emplace_back();
        ++source_draws;
        draw.type = c.type == 6 ? 4 : c.type;
        draw.vertex_offset = vertices_total;
        draw.vertex_base = previous_base;
        if (vertex_count > stream_vertices - (vertices_total - previous_base))
            draw.vertex_base = vertices_total;
        draw.vertex_count = vertex_count;
        vertices_total += vertex_count;
        draw.source = c.vertices.data();
        draw.geometry = geometry;
        // Keep long strips contiguous, except when they would require a
        // change of stream base or exceed the per-draw index limit.
        bool batch_strip = vertex_count <= 16 || vertex_count > stream_vertices || used > batch_indices;
        if (atlas && (!plan.textures[1] || direct))
        {
            batch_strip = true;
            draw.atlas_region = tile.region;
            draw.atlas_opaque = opaque;
            draw.atlas_repeat = tile.repeat;
            draw.atlas_direct = direct;
            draw.dual_atlas = plan.textures[1] != nullptr;
        }
        // Usually only the tile changes between dozens of consecutive draws.
        // The revision covers all render and stage words. With the same
        // effective textures, compute_sampler and both combiners are identical.
        const auto *first_texture = draw.atlas_region[0] ? &impl.atlas.texture : plan.textures[0];
        if (last_raster_revision != state_revision || raster_plans.empty() ||
            raster_plans.back().textures[0] != first_texture || raster_plans.back().textures[1] != plan.textures[1])
        {
            auto candidate = plan;
            if (draw.atlas_region[0])
            {
                candidate.textures[0] = first_texture;
                candidate.samplers[0].address_u = candidate.samplers[0].address_v = gl_clamp_to_edge;
                candidate.samplers[0].mip_select = 0; // 0/1 both select the base level
            }
            if (raster_plans.empty() || raster_plans.back() != candidate)
                raster_plans.push_back(candidate);
            last_raster_revision = state_revision;
        }
        draw.plan_index = raster_plans.size() - 1;
        draw.index_offset = impl.indices.size();
        const auto base = draw.vertex_offset - draw.vertex_base;
        const bool expand = c.type == 6 || filter_primitives || (batch_strip && c.type == 5);
        // Regular indexed lists validate during the rebase below. For
        // expanded primitives check before dereferencing any source index.
        if (expand || !c.indexed)
            for (const auto index : c.indices)
                require(index < vertex_count, "polygon GPU index outside captured vertices");
        if (expand)
        {
            const auto local = [&](std::size_t i) -> std::size_t { return c.indexed ? c.indices[i] : i; };
            if (!filter_primitives && c.type == 5 && !c.indexed && used >= 3)
            {
                draw.type = 4;
                impl.indices.resize(draw.index_offset + (used - 2) * 3);
                auto out = impl.indices.begin() + draw.index_offset;
                for (std::size_t i = 0; i + 2 < used; ++i)
                {
                    *out++ = static_cast<std::uint16_t>(base + i + (i & 1));
                    *out++ = static_cast<std::uint16_t>(base + i + 1 - (i & 1));
                    *out++ = static_cast<std::uint16_t>(base + i + 2);
                }
            }
            else if (!filter_primitives && c.type == 6 && used >= 3)
            {
                const auto count = (used - 2) * 3;
                impl.indices.resize(draw.index_offset + count);
                auto out = impl.indices.begin() + draw.index_offset;
                const auto center = static_cast<std::uint16_t>(base + local(0));
                auto previous = static_cast<std::uint16_t>(base + local(1));
                for (std::size_t i = 2; i < used; ++i)
                {
                    const auto next = static_cast<std::uint16_t>(base + local(i));
                    *out++ = center;
                    *out++ = previous;
                    *out++ = next;
                    previous = next;
                }
            }
            else
            {
                const auto emit = [&](std::initializer_list<std::size_t> elements) {
                    if (filter_primitives)
                        for (const auto i : elements)
                        {
                            const auto &position = c.vertices[local(i)].words;
                            if (!finite_position(position) || !projectable(position) || !finite_uv(position))
                                return;
                        }
                    for (const auto i : elements)
                        impl.indices.push_back(static_cast<std::uint16_t>(base + local(i)));
                };
                switch (c.type)
                {
                case 2: // line list
                    for (std::size_t i = 0; i + 1 < used; i += 2)
                        emit({i, i + 1});
                    break;
                case 4: // triangle list
                    for (std::size_t i = 0; i + 2 < used; i += 3)
                        emit({i, i + 1, i + 2});
                    break;
                case 5: // Keep strip winding when emitting independent triangles.
                    draw.type = 4;
                    for (std::size_t i = 0; i + 2 < used; ++i)
                        emit({i + (i & 1), i + 1 - (i & 1), i + 2});
                    break;
                case 6: // triangle fan
                    for (std::size_t i = 1; i + 1 < used; ++i)
                        emit({0, i, i + 1});
                    break;
                }
            }
        }
        else if (c.indexed)
        {
            impl.indices.resize(draw.index_offset + c.indices.size());
            std::uint16_t highest = 0;
            auto out = impl.indices.begin() + draw.index_offset;
            for (const auto index : c.indices)
            {
                highest = std::max(highest, index);
                *out++ = static_cast<std::uint16_t>(index + base);
            }
            require(c.indices.empty() || highest < vertex_count, "polygon GPU index outside captured vertices");
        }
        else
        {
            // GXM has an index stream even for an ordinary line or triangle list.
            impl.indices.resize(draw.index_offset + used);
            auto out = impl.indices.begin() + draw.index_offset;
            for (std::size_t j = 0; j < used; ++j)
                *out++ = static_cast<std::uint16_t>(base + j);
        }
        draw.index_count = impl.indices.size() - draw.index_offset;
        if (vertex_count > stream_vertices)
            split_large_draw(planned, impl.indices, oversized, vertices_total);
    };
    if (const auto &list = frame.native)
    {
        require(list->ranges.empty() || (list->width == logical.width && list->height == logical.height),
                "Vita vertex stream has a different canvas");
        const auto vertices = std::span(list->vertex_buffer).first(list->vertex_count);
        const auto indices = std::span(list->index_buffer).first(list->index_count);
        planned.reserve(list->ranges.size());
        for (const auto &range : list->ranges)
        {
            const auto *selected = &list->pipelines[range.pipeline];
            if (pipeline != selected || primary != range.texture || secondary != range.detail) {
                pipeline = selected;
                primary = range.texture;
                secondary = range.detail;
                state_revision = 1u + range.pipeline;
                current_plan = nullptr;
            }
            plan_geometry({range.primitive,range.indices!=0,
                           vertices.subspan(range.first_vertex,range.vertices),
                           indices.subspan(range.first_index,range.indices)},range.screen,range.world,
                          range.geometry ? &list->world_states.at(range.geometry-1) : nullptr);
        }
    }
    else
    for (const auto &command : frame.commands)
    {
        if (const auto *render = std::get_if<CapturedRenderState>(&command))
        {
            require(render->state < state.render.size(), "polygon render state index");
            if (state.render[render->state] != render->value)
            {
                state.render[render->state] = render->value;
                ++state_revision;
                current_plan = nullptr;
            }
            continue;
        }
        if (const auto *stage = std::get_if<CapturedTextureStageState>(&command))
        {
            require(stage->stage < 2 && stage->state < 32, "polygon texture stage state index");
            if (state.stage[stage->stage][stage->state] != stage->value)
            {
                state.stage[stage->stage][stage->state] = stage->value;
                ++state_revision;
                current_plan = nullptr;
            }
            continue;
        }
        if (const auto *texture = std::get_if<CapturedTexture>(&command))
        {
            require(texture->stage < 2, "polygon texture stage index");
            if (state.texture[texture->stage] != texture->token)
            {
                state.texture[texture->stage] = texture->token;
                current_plan = nullptr;
            }
            continue;
        }
        const auto &c = std::get<CapturedPolygonDraw>(command);
        require(c.fvf == 0x2c4 && (c.type == 2 || c.type == 4 || c.type == 5 || c.type == 6),
                "polygon draw FVF/topology outside source subset");
        require(c.type != 2 || (!c.indexed && (c.vertices.size() == 2 || c.vertices.size() == 8) &&
                                c.indices.empty() && c.flags == 0x14),
                "polygon line list outside source431F10/431830 domain");
        require(c.flags == 0x1c || c.flags == 0x14 || c.flags == 0, "polygon draw flags outside source subset");
        require(c.viewport.full_width == static_cast<std::int32_t>(logical.width) &&
                    c.viewport.full_height == static_cast<std::int32_t>(logical.height),
                retained_canvas ? "polygon retained canvas differs from captured projection"
                                : "polygon frame must be projected for the actual target size");
        plan_geometry({c.type,c.indexed,c.vertices,c.indices},
                      c.type == 6 && !c.indexed && c.flags == 0x14,
                      c.flags == 0x1c && ((c.type == 4 && c.indexed) || (c.type == 5 && !c.indexed)));
    }

    impl.frame_draw_count = source_draws;
#if defined(SGN_VITA_PHASE_PROFILE)
    vita_frame_draw_calls = 0;
#endif
    const auto upload_start = sceKernelGetProcessTimeWide();
    vita::render_statistics.plan_us.fetch_add(upload_start - plan_start, std::memory_order_relaxed);
    if (!vertices_total || impl.indices.empty())
        return;

    // One mapped allocation for the segment. Keep each index range word
    // aligned (a merged odd triangle count needs at most one padding WORD).
    constexpr auto max_upload = std::numeric_limits<std::size_t>::max();
    require(vertices_total <= max_upload / vertex_stride, "Vita vertex stream too large");
    const auto vertex_bytes = vertices_total * vertex_stride;
    const auto available = (max_upload - vertex_bytes) / sizeof(std::uint16_t);
    require(planned.size() <= available && impl.indices.size() <= available - planned.size(),
            "Vita index stream too large");
    const auto index_bytes = (impl.indices.size() + planned.size()) * sizeof(std::uint16_t);
    auto *stream = static_cast<unsigned char *>(gxm::stream(vertex_bytes + index_bytes));
    require(stream != nullptr, "Vita polygon stream exhausted");
    auto *indices = reinterpret_cast<std::uint16_t *>(stream + vertex_bytes);
    // The immutable frame owns every source span until render returns.
    // Upload the validated draw list without walking state commands again.
    for (auto &draw : planned)
    {
        const auto *source = draw.source;
        draw.source = nullptr;
        if (!draw.vertex_count)
            continue;
        auto *dst = stream + draw.vertex_offset * vertex_stride;
        const auto &region = draw.atlas_region;
        if (region[0] == 0.f)
            std::memcpy(dst, source, draw.vertex_count * vertex_stride);
        else if (draw.dual_atlas)
        {
            // Match ATLAS_DIRECT. Transform only UV0, preserving XYZRHW,
            // diffuse, specular and the independent UV1 of the reflection.
            const unsigned rx = static_cast<unsigned>(std::abs(region[0]));
            const unsigned ry = static_cast<unsigned>(std::abs(region[1]));
            const float x = float(rx % 2048), y = float(ry % 2048);
            const float w = float(rx / 2048), h = float(ry / 2048);
            for (std::size_t i = 0; i < draw.vertex_count; ++i)
            {
                const auto &words = source[i].words;
                const float uv[] = {(x + w * std::bit_cast<float>(words[6])) * (1.f / 2048.f),
                                    (y + h * std::bit_cast<float>(words[7])) * (1.f / 1024.f)};
                std::memcpy(dst, words.data(), 6 * sizeof(std::uint32_t));
                std::memcpy(dst + 6 * sizeof(std::uint32_t), uv, sizeof(uv));
                std::memcpy(dst + 8 * sizeof(std::uint32_t), words.data() + 8, 2 * sizeof(std::uint32_t));
                dst += vertex_stride;
            }
        }
        else
            for (std::size_t i = 0; i < draw.vertex_count; ++i)
            {
                std::memcpy(dst, source[i].words.data(), 8 * sizeof(std::uint32_t));
                std::memcpy(dst + 8 * sizeof(std::uint32_t), region.data(), sizeof(region));
                dst += vertex_stride;
            }
    }

    // Preserve order and strip restarts. At this point the immutable source
    // spans are no longer needed, so compact the plan in place.
    std::size_t batches = 0, index_cursor = 0;
    for (std::size_t i = 0; i < planned.size();)
    {
        auto batch = planned[i++];
        while (batch.type != 5 && i < planned.size())
        {
            const auto &next = planned[i];
            if (next.type != batch.type || next.vertex_base != batch.vertex_base || next.geometry != batch.geometry ||
                next.plan_index != batch.plan_index || next.index_offset != batch.index_offset + batch.index_count)
                break;
            batch.atlas_opaque &= next.atlas_opaque;
            batch.atlas_direct &= next.atlas_direct;
            batch.atlas_repeat &= next.atlas_repeat;
            batch.index_count += next.index_count;
            ++i;
        }
        if (!batch.index_count)
            continue;
        std::memcpy(indices + index_cursor, impl.indices.data() + batch.index_offset,
                    batch.index_count * sizeof(std::uint16_t));
        batch.index_offset = index_cursor;
        index_cursor += batch.index_count + (batch.index_count & 1u);
        planned[batches++] = batch;
    }

    const auto issue_start = sceKernelGetProcessTimeWide();
    vita::render_statistics.upload_us.fetch_add(issue_start - upload_start, std::memory_order_relaxed);
    unsigned draws = 0, atlas_draws = 0;
    const float canvas[] = {shader_canvas_width, shader_canvas_height, canvas_offset_x, canvas_offset_y};
    RasterState active{gxm::context()};
    for (std::size_t i = 0; i < batches; ++i)
    {
        const auto &draw = planned[i];
        const auto &raster = raster_plans[draw.plan_index];
        const auto primitive = draw.type == 2 ? SCE_GXM_PRIMITIVE_LINES :
                               draw.type == 5 ? SCE_GXM_PRIMITIVE_TRIANGLE_STRIP : SCE_GXM_PRIMITIVE_TRIANGLES;
        const bool atlas = raster.textures[0] == &impl.atlas.texture;
        const int variant = (draw.atlas_direct ? 4 : draw.atlas_repeat ? 2 : 0) +
                            int(draw.atlas_opaque) + (raster.specular_enable ? 6 : 0);
        const int shader = !race_modulation(raster) ? -2 : atlas ? variant : -1;
        active.apply(raster, draw.type == 2);
        // Long indexed lists can reuse the same 16-bit vertex window.
        // Strips larger than this limit were expanded during planning.
        for (std::size_t done = 0; done < draw.index_count; )
        {
            const auto count = std::min(batch_indices, draw.index_count - done);
            // Default uniform buffers are consumed by the draw.
            gxm::bind_polygon(raster, shader, canvas, draw.geometry);
            if (active.base != draw.vertex_base)
            {
                active.base = draw.vertex_base;
                require(sceGxmSetVertexStream(active.ctx, 0, stream + active.base * vertex_stride) >= 0,
                        "Vita polygon vertex stream binding failed");
            }
            require(sceGxmDraw(active.ctx, primitive, SCE_GXM_INDEX_FORMAT_U16,
                               indices + draw.index_offset + done, static_cast<unsigned>(count)) >= 0,
                    "Vita polygon draw failed");
            done += count;
            ++draws;
            atlas_draws += atlas;
        }
    }
    if (active.lines)
        active.polygon_mode(false);
#if defined(SGN_VITA_PHASE_PROFILE)
    vita_frame_draw_calls = draws;
#endif
    vita::render_statistics.issue_us.fetch_add(sceKernelGetProcessTimeWide() - issue_start, std::memory_order_relaxed);
    vita::render_statistics.draws.fetch_add(draws, std::memory_order_relaxed);
    vita::render_statistics.atlas_draws.fetch_add(atlas_draws, std::memory_order_relaxed);
}
} // namespace sgn::gl
