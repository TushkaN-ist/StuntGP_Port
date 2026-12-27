#include "materials.hpp"
#include "sgn/race_session.hpp"
#include <pspgu.h>
#include <bit>
#include <cmath>

namespace sgpgu {
namespace {
// ModelResource has already substituted TRACKTEXSET, the livery and tyre.
// The PMD name is relative to graphics24 and normally lacks the .pc suffix.
sgn::TmWords read_tm(Session &session, const std::string &key)
{
    auto path = sgn::canonical(key);
    if (!path.starts_with("graphics24\\"))
        path.insert(0, "graphics24\\");
    if (!path.ends_with(".pc"))
        path += ".pc";
    return sgn::decode_tm_words(session.assets().resource(path));
}

// Each 16-byte by 8-row GE swizzle block holds 8x8 ABGR1555 pixels.
// Swap red and blue as we pack. No RGBA8 copy or per-frame conversion.
template<class Pixel>
bool pack(Texture &out, unsigned width, unsigned height, Pixel sample)
{
    if (width < 8 || height < 8 || width > 512 || height > 512 ||
        !std::has_single_bit(width) || !std::has_single_bit(height))
        return false;
    out.pixels.resize(width * height * 2 + 15);
    out.offset = (-reinterpret_cast<std::uintptr_t>(out.pixels.data())) & 15u;
    auto *dst = reinterpret_cast<std::uint16_t *>(out.pixels.data() + out.offset);
    unsigned alpha = 0x8000;
    for (unsigned by = 0; by < height; by += 8)
        for (unsigned bx = 0; bx < width; bx += 8)
            for (unsigned y = by; y < by + 8; ++y)
                for (unsigned x = bx; x < bx + 8; ++x) {
                    const unsigned p = sample(x, y);
                    alpha &= p;
                    *dst++ = static_cast<std::uint16_t>((p & 0x83e0u) |
                                   ((p & 0x001fu) << 10) | ((p & 0x7c00u) >> 10));
                }
    out.width = width;
    out.height = height;
    out.format = GU_PSM_5551;
    out.swizzled = true;
    out.alpha_test = !alpha;
    out.blend = false; // translucent polygons have their own PMD flag
    return true;
}
} // namespace

bool load_texture(Session &session, const std::string &key, Texture &out)
{
    if (key.empty()) return false;
    try {
        const auto image = read_tm(session, key);
        return pack(out, image.width, image.height, [&](unsigned x, unsigned y) {
            return image.words[y * image.width + x];
        });
    } catch (const sgn::FormatError &) {
        return false;
    }
}

bool load_sky(Session &session, Texture &out)
{
    const auto handle = session.scene_resources().model_handle(2);
    if (!handle || session.models().source_backed(*handle)) return false;
    try {
        auto &model = session.models().at(*handle);
        const auto lod = model.source_lod_index(0);
        const auto &textures = model.geometry(lod).textures;
        // The tall side quads in each Sky PMD share a single atlas. Retain
        // their orientation, reversed UVs, per-tile padding and wrapping.
        // Only Sky1 has a 90-degree period. The rest need the full circle.
        constexpr unsigned width = 512, height = 128;
        struct Column { float u,v,du,dv; };
        std::vector<Column> columns(width);
        std::string atlas;
        unsigned filled = 0;
        auto turns = [](const Vertex &p) { return std::atan2(p.x,p.z) * .159154943f; };
        polygons(model,lod,0,[&](Vertex *q,unsigned n,unsigned material,Blend) {
            if (n != 4 || q[1].y - q[0].y < 20000.f) return;
            if (atlas.empty()) {
                atlas = sgn::canonical(textures.at(material));
                out.repeats = atlas == "misc\\clouds1" ? 4u : 1u;
            }
            const float left = turns(q[1]);
            float span = turns(q[2]) - left;
            if (span < 0.f) span += 1.f;
            for (unsigned x = 0; x < width; ++x) {
                float d = ((x + .5f) / width - .5f) / out.repeats - left;
                if (d < 0.f) d += 1.f;
                if (d >= span) continue;
                auto lerp = [f = d/span](float a,float b) { return a + (b-a)*f; };
                const float u = lerp(q[1].u,q[2].u), v = lerp(q[1].v,q[2].v);
                columns[x] = {u,v,lerp(q[0].u,q[3].u)-u,lerp(q[0].v,q[3].v)-v};
                ++filled;
            }
        });
        if (filled != width || atlas.empty()) return false;
        const auto image = read_tm(session,atlas);
        auto wrap = [](float uv,unsigned size) { return unsigned(int(std::floor(uv*size))) & (size-1); };
        if (!std::has_single_bit(unsigned(image.width)) || !std::has_single_bit(unsigned(image.height))) return false;
        return pack(out,width,height,[&](unsigned x,unsigned y) {
            const auto &c = columns[x];
            const float f = (y + .5f) / height;
            const auto col = wrap(c.u+c.du*f,image.width);
            const auto row = wrap(c.v+c.dv*f,image.height);
            return image.words[row*image.width + col];
        });
    } catch (const sgn::FormatError &) {
        return false;
    }
}
} // namespace sgpgu
