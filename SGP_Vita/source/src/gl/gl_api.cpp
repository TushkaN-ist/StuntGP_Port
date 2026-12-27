#include <cstring>
#include "gxm/programs.hpp"
#include "gxm/device.hpp"
#include "gxm/compiler.hpp"
#include "gxm/shaders.hpp"
#include "vita_world_state.hpp"
#include "sgn/gl/polygon_gl.hpp"

#include <algorithm>
#include <array>

namespace sgn::gxm
{
namespace
{
using cg::check;
using cg::fail;
using Parameter = const SceGxmProgramParameter *;

struct Program
{
    cg::Binary code;
    SceGxmShaderPatcherId id{};

    void register_code()
    {
        check(sceGxmShaderPatcherRegisterProgram(patcher(), code.program(), &id), "register GXP");
    }
    Parameter parameter(const char *name, SceGxmParameterCategory type) const
    {
        auto *p = sceGxmProgramFindParameterByName(code.program(), name);
        if (!p || sceGxmProgramParameterGetCategory(p) != type)
            fail(name, -1);
        return p;
    }
};

struct Vertex : Program
{
    SceGxmVertexProgram *patched{};
    Parameter canvas{};
};

// VP 0 handles both texture stages and ordinary specular modulation.
// The six atlas families use 1..6. Plain diffuse has no UV transformation.
constexpr unsigned diffuse_vp = 7, quad_vp = 8;
// After the generic shader each polygon family has a cutout/opaque pair.
constexpr unsigned plain_fp = 1, atlas_fp = plain_fp + 4, dual_fp = atlas_fp + 12, quad_fp = dual_fp + 2;
constexpr unsigned neutral_blend = 101;
struct Fragment : Program
{
    std::array<SceGxmFragmentProgram *, neutral_blend + 1> patched{};
    std::array<Parameter, 6> uniforms{};
};
constexpr unsigned world_vp = quad_vp+1, lit_vp = world_vp+quad_vp;
Vertex vertices[lit_vp+quad_vp];
Fragment fragments[quad_fp + std::size(cg::quad_fragments)];

constexpr unsigned vertex_index(unsigned fp)
{
    if (fp >= quad_fp)
        return quad_vp;
    if (fp >= dual_fp)
        return 0;
    if (fp >= atlas_fp)
        return 1 + (fp - atlas_fp) / 2;
    return fp == plain_fp || fp == plain_fp + 1 ? diffuse_vp : 0;
}

constexpr bool diffuse_only(unsigned vp)
{
    return vp == diffuse_vp || (vp >= 1 && vp <= 3);
}

constexpr bool opaque(unsigned fp)
{
    return fp >= plain_fp && fp < quad_fp && (fp - plain_fp) % 2 == 1;
}

constexpr unsigned polygon_index(const gl::FfpPlan &p, int shader)
{
    if (shader >= 0)
        return atlas_fp + unsigned(shader);
    if (shader == -1)
        return plain_fp + 2 * unsigned(p.specular_enable) + unsigned(!p.alpha_enable || p.alpha_ref == 0);

    // Source 433C8D. Both stages must be enabled. Check the full captured
    // descriptor, including the second stage's pass-through alpha operation.
    constexpr std::array<std::uint32_t, 18> modulate_add{
        1, 1, 4, 2, 0, 0, 4, 2, 0, 0, 7, 2, 1, 1, 2, 1, 1, 0};
    if (p.textures[0] && p.textures[1] && (!p.alpha_enable || p.alpha_func == 7) &&
        std::equal(modulate_add.begin(), modulate_add.end(), p.constants.begin() + 6))
        return dual_fp + unsigned(!p.alpha_enable || p.alpha_ref == 0);
    return 0;
}

std::string defines(unsigned vp)
{
    if (!vp)
        return {};
    if (vp == diffuse_vp)
        return "#define DIFFUSE_ONLY 1\n";
    std::string text = "#define ATLAS 1\n";
    if (diffuse_only(vp))
        text += "#define DIFFUSE_ONLY 1\n";
    if (vp % 3 == 2)
        text += "#define REPEAT 1\n";
    if (vp % 3 == 0)
        text += "#define DIRECT 1\n";
    return text;
}

void load_code()
{
    cg::Source sources[std::size(vertices) + std::size(fragments)];
    for (unsigned v = 0; v < std::size(vertices); ++v)
    {
        const auto family = v >= world_vp ? (v-world_vp)%quad_vp : v;
        std::string text;
        if (v >= world_vp) text += "#define WORLD 1\n";
        if (v >= lit_vp) text += "#define LIGHTING 1\n";
        text += v == quad_vp ? cg::quad_vertex : defines(family) + cg::polygon_vertex;
        sources[v] = {std::move(text), &vertices[v].code, SCE_SHACCCG_PROFILE_VP, v};
    }
    for (unsigned f = 0; f < std::size(fragments); ++f)
    {
        std::string text;
        if (f >= quad_fp)
            text = cg::quad_fragments[f - quad_fp];
        else if (f == 0)
            text = cg::polygon_fragment;
        else
        {
            text = defines(vertex_index(f));
            if (opaque(f))
                text += "#define OPAQUE 1\n";
            text += f >= dual_fp ? cg::dual_fragment : cg::race_fragment;
        }
        sources[std::size(vertices) + f] = {std::move(text), &fragments[f].code, SCE_SHACCCG_PROFILE_FP, f};
    }
    cg::load(sources);
}

void create_vertex(unsigned index)
{
    auto &v = vertices[index];
    v.register_code();
    SceGxmVertexAttribute attributes[4]{};
    unsigned count = 0;
    auto add = [&](const char *name, std::uint16_t offset, std::uint8_t format, std::uint8_t lanes = 4) {
        auto *p = v.parameter(name, SCE_GXM_PARAMETER_CATEGORY_ATTRIBUTE);
        attributes[count++] = {0, offset, format, lanes, std::uint16_t(sceGxmProgramParameterGetResourceIndex(p))};
    };
    add("aPos", 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, index >= lit_vp ? 3 : 4);
    if (index != quad_vp)
    {
        if (index >= lit_vp)
            add("aNormal", 12, SCE_GXM_ATTRIBUTE_FORMAT_F32, 3);
        else
        {
            add("aDiffuse", 16, SCE_GXM_ATTRIBUTE_FORMAT_U8N);
            if (!diffuse_only(index >= world_vp ? index-world_vp : index))
                add("aSpecular", 20, SCE_GXM_ATTRIBUTE_FORMAT_U8N);
        }
        add("aUV", 24, SCE_GXM_ATTRIBUTE_FORMAT_F32);
        v.canvas = v.parameter(index >= world_vp ? "uWorld" : "uCanvas", SCE_GXM_PARAMETER_CATEGORY_UNIFORM);
    }
    const SceGxmVertexStream stream{std::uint16_t(index == quad_vp ? 16 : 40), SCE_GXM_INDEX_SOURCE_INDEX_16BIT};
    check(sceGxmShaderPatcherCreateVertexProgram(patcher(), v.id, attributes, count, &stream, 1, &v.patched),
          "patch vertex program");
}

// Slot zero means blending disabled. Slots 1..100 store captured D3D factors.
constexpr unsigned blend_index(unsigned src, unsigned dst)
{
    return (src - 1) * 10 + dst;
}
constexpr unsigned alpha_blend = blend_index(5, 6);

SceGxmBlendInfo blend_info(unsigned key)
{
    constexpr SceGxmBlendFactor factors[] = {
        SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE,
        SCE_GXM_BLEND_FACTOR_SRC_COLOR, SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,
        SCE_GXM_BLEND_FACTOR_SRC_ALPHA, SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        SCE_GXM_BLEND_FACTOR_DST_ALPHA, SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_ALPHA,
        SCE_GXM_BLEND_FACTOR_DST_COLOR, SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_COLOR};
    constexpr unsigned alpha[] = {0, 1, 4, 5, 4, 5, 6, 7, 6, 7};
    const bool subtract = key == neutral_blend;
    const unsigned src = subtract ? 1 : (key - 1) / 10;
    const unsigned dst = subtract ? 1 : (key - 1) % 10;
    SceGxmBlendInfo info{};
    info.colorMask = SCE_GXM_COLOR_MASK_ALL;
    info.colorFunc = info.alphaFunc = subtract ? SCE_GXM_BLEND_FUNC_REVERSE_SUBTRACT : SCE_GXM_BLEND_FUNC_ADD;
    info.colorSrc = factors[src];
    info.colorDst = factors[dst];
    info.alphaSrc = factors[alpha[src]];
    info.alphaDst = factors[alpha[dst]];
    return info;
}

SceGxmFragmentProgram *fragment_program(unsigned fp, unsigned key)
{
    auto &f = fragments[fp];
    auto &result = f.patched[key];
    if (!result)
    {
        const auto info = key ? blend_info(key) : SceGxmBlendInfo{};
        auto *vertex = vertices[vertex_index(fp)].code.program();
        check(sceGxmShaderPatcherCreateFragmentProgram(patcher(), f.id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                                                      SCE_GXM_MULTISAMPLE_NONE, key ? &info : nullptr, vertex,
                                                      &result), "patch fragment program");
    }
    return result;
}

constexpr unsigned quad_blend(Quad q)
{
    return q == Quad::neutral ? neutral_blend : q == Quad::overlay ? alpha_blend : 0;
}

void create_fragment(unsigned index)
{
    auto &f = fragments[index];
    f.register_code();
    auto uniform = [&](const char *name) { return f.parameter(name, SCE_GXM_PARAMETER_CATEGORY_UNIFORM); };
    auto sampler = [&](const char *name, unsigned unit) {
        auto *p = f.parameter(name, SCE_GXM_PARAMETER_CATEGORY_SAMPLER);
        if (sceGxmProgramParameterGetResourceIndex(p) != unit)
            fail(name, -2);
    };
    if (index >= quad_fp)
    {
        auto q = Quad(index - quad_fp);
        if (q == Quad::clear || q == Quad::overlay)
            f.uniforms[0] = uniform("uColor");
        if (q == Quad::copy || q == Quad::gamma || q == Quad::overlay)
            sampler("uTex0", 0);
        if (q == Quad::gamma)
            sampler("uTex1", 1);
        fragment_program(index, quad_blend(q));
        return;
    }
    sampler("uTex0", 0);
    if (index == 0)
    {
        sampler("uTex1", 1);
        f.uniforms = {uniform("uState"), uniform("uStages"), uniform("uColor0"),
                      uniform("uAlpha0"), uniform("uColor1"), uniform("uAlpha1")};
    }
    else if (index >= dual_fp)
    {
        sampler("uTex1", 1);
        f.uniforms[0] = uniform("uState");
    }
    else if (!diffuse_only(vertex_index(index)) || !opaque(index))
        f.uniforms[0] = uniform("uRace");
    // Warm up the common states during initialization. Uncommon material
    // combinations are patched at most once, on first use.
    fragment_program(index, 0);
    fragment_program(index, alpha_blend);
}

void write(void *buffer, Parameter p, const float *data)
{
    check(sceGxmSetUniformDataF(buffer, p, 0, 4, data), "set float4");
}

// Only the owner of the single GXM context touches these bindings. A quad
// starts each scene, and also separates polygons from presentation draws.
struct Binding
{
    SceGxmVertexProgram *vertex{};
    SceGxmFragmentProgram *fragment{};
};
Binding active;

void *bind(unsigned fp, unsigned blend, const float *canvas, const vita::WorldState *world = nullptr)
{
    const auto offset = world ? (world->lit ? lit_vp : world_vp) : 0;
    const auto &v = vertices[offset+vertex_index(fp)];
    auto *ctx = context();
    auto *fragment = fragment_program(fp, blend);
    if (active.vertex != v.patched)
    {
        sceGxmSetVertexProgram(ctx, v.patched);
        active.vertex = v.patched;
    }
    if (active.fragment != fragment)
    {
        sceGxmSetFragmentProgram(ctx, fragment);
        active.fragment = fragment;
    }
    // Default uniforms are draw-scoped, even when the program is unchanged.
    void *buffer = nullptr;
    if (v.canvas)
    {
        check(sceGxmReserveVertexDefaultUniformBuffer(ctx, &buffer), "reserve vertex uniforms");
        if (world)
        {
            const auto &view = world->view;
            const float dx = 2.f/canvas[0], dy = -2.f/canvas[1];
            // Match uWorld[] in the vertex program. Only the initialized
            // prefix is sent for geometry without directional lighting.
            float data[56];
            data[0] = view[0]*dx/32.f;
            data[1] = view[1]*dy/32.f;
            data[2] = (view[2]+canvas[2]+0.5f)*dx-1.f;
            data[3] = (view[3]+canvas[3]+0.5f)*dy+1.f;
            std::memcpy(data+4,world->matrix.data(),12*sizeof(float));
            if (world->lit) std::memcpy(data+16,world->lights.data(),40*sizeof(float));
            check(sceGxmSetUniformDataF(buffer,v.canvas,0,world->lit ? 56 : 16,data),"set world uniforms");
        }
        else write(buffer, v.canvas, canvas);
    }
    if (!fragments[fp].uniforms[0])
        return nullptr;
    check(sceGxmReserveFragmentDefaultUniformBuffer(ctx, &buffer), "reserve fragment uniforms");
    return buffer;
}
} // namespace

void init_programs()
{
    if (vertices[0].patched)
        return;
    try
    {
        load_code();
        for (unsigned i = 0; i < std::size(vertices); ++i)
            create_vertex(i);
        for (unsigned i = 0; i < std::size(fragments); ++i)
            create_fragment(i);
        sgn_vita_log("gxm-cg: vertex and fragment programs ready\n");
    }
    catch (...)
    {
        shutdown_programs();
        throw;
    }
}

void shutdown_programs() noexcept
{
    active = {};
    for (auto &f : fragments)
    {
        for (auto *program : f.patched)
            if (program)
                sceGxmShaderPatcherReleaseFragmentProgram(patcher(), program);
        if (f.id)
            sceGxmShaderPatcherUnregisterProgram(patcher(), f.id);
        f = {};
    }
    for (auto &v : vertices)
    {
        if (v.patched)
            sceGxmShaderPatcherReleaseVertexProgram(patcher(), v.patched);
        if (v.id)
            sceGxmShaderPatcherUnregisterProgram(patcher(), v.id);
        v = {};
    }
}

void bind_polygon(const gl::FfpPlan &p, int shader, const float *canvas, const vita::WorldState *world)
{
    if (shader < -2 || shader >= 12)
        fail("polygon shader index", shader);
    if (p.blend_enable && (p.blend_source - 1 >= 10 || p.blend_destination - 1 >= 10))
        fail("polygon blend factors", -1);
    const unsigned fp = polygon_index(p, shader);
    auto *buffer = bind(fp, p.blend_enable ? blend_index(p.blend_source, p.blend_destination) : 0, canvas, world);
    const auto &u = fragments[fp].uniforms;
    if (!buffer)
        return;
    if (fp != 0 && fp < dual_fp)
    {
        const float race[4]{p.alpha_enable ? (p.alpha_ref - 0.5f) / 255.f : -1.f, float(p.specular_enable), 0, 0};
        write(buffer, u[0], race);
        return;
    }
    const float state[4]{float(p.alpha_enable), float(p.alpha_ref), float(p.alpha_func), float(p.specular_enable)};
    write(buffer, u[0], state);
    if (fp >= dual_fp)
        return;
    const float stages[4]{float(p.textures[0] != nullptr), float(p.textures[1] != nullptr), 0, 0};
    write(buffer, u[1], stages);
    for (unsigned i = 0; i < 4; ++i)
    {
        float args[4];
        for (unsigned j = 0; j < 4; ++j)
            args[j] = float(p.constants[8 + 4 * i + j]);
        write(buffer, u[i + 2], args);
    }
}

void bind_quad(Quad kind, const float *color)
{
    active = {};
    const unsigned fp = quad_fp + unsigned(kind);
    if (auto *buffer = bind(fp, quad_blend(kind), nullptr))
        write(buffer, fragments[fp].uniforms[0], color);
}
} // namespace sgn::gxm
