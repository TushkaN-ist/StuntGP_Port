// Owned by the render context. Persistent allocations outlive all in-flight
// commands using them. Retiring a texture inside a scene never waits on the GPU.
#include "utilities.hpp"
#include "sgn/gl/polygon_gl.hpp"

namespace sgn::gxm {
namespace {
struct Resident
{
    void *data{};
    SceGxmTexture texture{};
    unsigned levels{}, next{};
    std::size_t bytes{};
    bool retired{};
};
std::vector<Resident> textures;
unsigned free_head{}, pending_head{}, white{};
std::size_t pending_bytes{};

void check_gxm(int result, const char *what)
{
    if (result < 0)
    {
        char error[128];
        std::snprintf(error, sizeof error, "SceGxm %s: 0x%08x", what, unsigned(result));
        throw std::runtime_error(error);
    }
}
unsigned retain(const Resident &entry)
{
    if (free_head)
    {
        const unsigned id = free_head;
        auto &slot = textures[id - 1];
        free_head = slot.next;
        slot = entry;
        return id;
    }
    textures.push_back(entry);
    return textures.size();
}
void init_sampler(SceGxmTexture &texture)
{
    sceGxmTextureSetUAddrMode(&texture, SCE_GXM_TEXTURE_ADDR_CLAMP);
    sceGxmTextureSetVAddrMode(&texture, SCE_GXM_TEXTURE_ADDR_CLAMP);
    sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMipFilter(&texture, SCE_GXM_TEXTURE_MIP_FILTER_DISABLED);
}
template<class Source>
unsigned upload(unsigned width, unsigned height, unsigned levels, unsigned stride,
                SceGxmTextureFormat format, bool tiled, Source source)
{
    if (!width || !height || width > 4096 || height > 4096 || !levels || levels > 13 ||
        (tiled && ((width | height) & 31)))
        throw std::runtime_error("invalid GXM texture extent");
    Resident entry{};
    entry.levels = levels;
    const auto pitch = [stride](unsigned w){ return ((w + 7u) & ~7u) * stride; };
    for (unsigned i = 0; i < levels; ++i)
        entry.bytes += pitch(std::max(width >> i, 1u)) * std::max(height >> i, 1u);
    entry.data = allocate(entry.bytes, true);
    try
    {
        auto *dst = static_cast<std::uint8_t *>(entry.data);
        for (unsigned i = 0; i < levels; ++i)
        {
            const unsigned w = std::max(1u, width >> i), h = std::max(1u, height >> i);
            auto *src = static_cast<const std::uint8_t *>(source(i, w*h));
            if (pitch(w) == w * stride)
                std::memcpy(dst, src, pitch(w) * h);
            else
                for (unsigned y = 0; y < h; ++y)
                    std::memcpy(dst + y * pitch(w), src + y * w * stride, w * stride);
            dst += pitch(w) * h;
        }
        check_gxm(tiled ? sceGxmTextureInitTiled(&entry.texture, entry.data, format, width, height, levels)
                        : sceGxmTextureInitLinear(&entry.texture, entry.data, format, width, height, levels),
                  "init texture");
        init_sampler(entry.texture);
        return retain(entry);
    }
    catch (...) { release(entry.data); throw; }
}
SceGxmTextureAddrMode address(unsigned mode)
{
    return mode == gl::gl_repeat ? SCE_GXM_TEXTURE_ADDR_REPEAT :
           mode == gl::gl_mirrored_repeat ? SCE_GXM_TEXTURE_ADDR_MIRROR : SCE_GXM_TEXTURE_ADDR_CLAMP;
}
SceGxmTextureFilter filter(unsigned mode)
{
    return mode == gl::gl_linear || mode == gl::gl_linear_mipmap_nearest || mode == gl::gl_linear_mipmap_linear
        ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT;
}
void set_texture(unsigned unit, const SceGxmTexture *texture)
{
    check_gxm(sceGxmSetFragmentTexture(context(), unit, texture), "fragment texture");
}
} // namespace
void retire_texture(unsigned name) noexcept
{
    if (!name || name > textures.size()) return;
    auto &entry = textures[name - 1];
    if (!entry.data || entry.retired) return;
    entry.retired = true;
    entry.next = pending_head;
    pending_head = name;
    pending_bytes += entry.bytes;
}
void collect_textures(bool force)
{
    if (!pending_head || (!force && pending_bytes < 512*1024)) return;
    finish();
    while (pending_head)
    {
        const unsigned name = pending_head;
        auto &entry = textures[name - 1];
        pending_head = entry.next;
        release(entry.data);
        entry = {};
        entry.next = free_head;
        free_head = name;
    }
    pending_bytes = 0;
}
void shutdown_textures() noexcept
{
    for (auto &entry : textures)
        if (entry.data) release(entry.data);
    textures.clear();
    pending_bytes = pending_head = free_head = white = 0;
}
unsigned upload_rgba(const void *pixels, unsigned w, unsigned h)
{
    return upload(w, h, 1, 4, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, false,
                  [pixels](unsigned, unsigned){ return pixels; });
}
unsigned upload_atlas(const std::uint16_t *pixels, unsigned w, unsigned h, bool tiled)
{
    return upload(w, h, 1, 2, SCE_GXM_TEXTURE_FORMAT_U5U5U5U1_RGBA, tiled,
                  [pixels](unsigned, unsigned)->const void *{ return pixels; });
}
template<class Source>
unsigned upload_words(unsigned w, unsigned h, unsigned levels, Source source)
{
    return upload(w, h, levels, 2, SCE_GXM_TEXTURE_FORMAT_A1R5G5B5, false,
        [source](unsigned i, unsigned size)->const void *{
            auto words = source(i);
            if (words.size() != size) throw std::runtime_error("texture mip extent mismatch");
            return words.data();
        });
}
void bind_texture(unsigned unit, unsigned name, const gl::FfpSampler &sampler)
{
    if (!name)
    {
        if (!white)
        {
            const std::uint32_t opaque = ~0u;
            white = upload_rgba(&opaque, 1, 1);
        }
        name = white;
    }
    const auto &entry = textures.at(name - 1);
    if (!entry.data || entry.retired) throw std::runtime_error("expired GXM texture");
    SceGxmTexture state = entry.texture;
    if (name != white)
    {
        sceGxmTextureSetUAddrMode(&state, address(sampler.address_u));
        sceGxmTextureSetVAddrMode(&state, address(sampler.address_v));
        sceGxmTextureSetMinFilter(&state, filter(sampler.min_filter));
        sceGxmTextureSetMagFilter(&state, filter(sampler.mag_filter));
        if (entry.levels > 1)
        {
            if (!sampler.mipmaps) sceGxmTextureSetMipmapCount(&state, 1);
            else if (sampler.min_filter == gl::gl_nearest_mipmap_linear || sampler.min_filter == gl::gl_linear_mipmap_linear)
                sceGxmTextureSetMipFilter(&state, SCE_GXM_TEXTURE_MIP_FILTER_ENABLED);
        }
    }
    set_texture(unit, &state);
}

namespace {
void quad(Quad kind, const float *color, const float *text = nullptr, unsigned count = 6)
{
    auto *ctx = context();
    sceGxmSetTwoSidedEnable(ctx, SCE_GXM_TWO_SIDED_DISABLED);
    sceGxmSetCullMode(ctx, SCE_GXM_CULL_NONE);
    sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(ctx, kind == Quad::clear ? SCE_GXM_DEPTH_WRITE_ENABLED : SCE_GXM_DEPTH_WRITE_DISABLED);
    bind_quad(kind, color);
    constexpr float full[] = {-1,1,0,0, 1,1,1,0, -1,-1,0,1, 1,-1,1,1};
    constexpr std::uint16_t order[] = {0,1,2,2,1,3};
    const auto size = text ? count * 4 * sizeof(float) : sizeof full;
    auto *vertices = static_cast<std::uint8_t *>(stream(size + count * sizeof(std::uint16_t)));
    std::memcpy(vertices, text ? text : full, size);
    auto *indices = reinterpret_cast<std::uint16_t *>(vertices + size);
    if (text)
        for (unsigned i = 0; i < count; ++i) indices[i] = i;
    else std::memcpy(indices, order, sizeof order);
    check_gxm(sceGxmSetVertexStream(ctx, 0, vertices), "quad stream");
    check_gxm(sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, indices, count), "quad");
}
} // namespace
void clear(float r, float g, float b)
{
    const float color[] = {r, g, b, 1.f};
    quad(Quad::clear, color);
}
void neutral()
{
    constexpr float color[] = {1.f/255.f, 1.f/255.f, 1.f/255.f, 0.f};
    quad(Quad::neutral, color);
}
void blit(Surface *source, const SdrGammaRamp *ramp)
{
    set_texture(0, surface_texture(source));
    if (ramp)
    {
        auto *table = static_cast<std::uint32_t *>(stream(768 * sizeof(std::uint32_t), 64));
        for (unsigned i = 0; i < 768; ++i)
            table[i] = 0xff000000u | ((*ramp)[i] >> 8);
        SceGxmTexture lookup{};
        check_gxm(sceGxmTextureInitLinear(&lookup, table, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, 256, 3, 1), "gamma ramp");
        init_sampler(lookup);
        set_texture(1, &lookup);
    }
    constexpr float color[] = {1.f,1.f,1.f,1.f};
    quad(ramp ? Quad::gamma : Quad::copy, color);
}
void draw_text(unsigned name, const float *vertices, unsigned count, const float *color)
{
    set_texture(0, &textures.at(name - 1).texture);
    quad(Quad::overlay, color, vertices, count);
}
} // namespace sgn::gxm
