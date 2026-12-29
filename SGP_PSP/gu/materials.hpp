#pragma once
#include "scene.hpp"
#include "sgn/model_resources.hpp"
#include <bit>
#include <pspgu.h>

namespace sgpgu {
// 4338E0 / retail_polygon_submission.cpp. Mode 50h takes the alpha of
// each corner. The other translucent modes use the polygon's byte +2.
inline Blend polygon_mode(unsigned flags, bool forced = false)
{
    if (!(flags & 0x40) && !forced) return Blend::opaque;
    switch (flags & 0x78) {
    case 0x48: case 0x50: return Blend::alpha;
    case 0x58: return Blend::add;
    case 0x70: return Blend::multiply;
    default: return Blend::alpha_add;
    }
}

inline unsigned polygon_alpha(unsigned argb, unsigned flags, unsigned alpha, Blend mode)
{
    if (mode == Blend::opaque) return 255;
    return (flags & 0x78) == 0x50 ? argb >> 24 : alpha;
}

// Read the resident corner table, including polygon/corner alpha that the
// preview geometry's single "translucent" bit cannot represent.
template<class Submit>
void polygons(sgn::retail::ModelResource &model, unsigned lod, unsigned part, Submit submit)
{
    const auto positions = model.source_vertices(lod, part);
    const auto coords = model.source_coordinates(lod, part);
    const auto indices = model.source_corner_indices();
    const auto texture_count = model.geometry(lod).textures.size();
    const unsigned flags02 = model.source_part_flags_02(lod, part);
    const bool forced = (model.source_model_flags_02() & 8) && (flags02 & 0x80) && (flags02 >> 8);
    for (const auto &poly : model.source_attributes(lod, part)) {
        const unsigned n = poly[0], material = poly[1], flags = poly[3];
        const auto mode = polygon_mode(flags, forced);
        const unsigned start = poly[6] | (unsigned(poly[7]) << 8);
        if (n < 3 || n > 15 || material >= texture_count || start + n > indices.size())
            throw sgn::FormatError("invalid GU polygon");
        Vertex face[15];
        for (unsigned j = 0; j < n; ++j) {
            const auto corner = indices[start+j];
            if (corner >= coords.size()) throw sgn::FormatError("invalid GU corner");
            const auto &c = coords[corner];
            const unsigned v = c[2] & 0xffff;
            if (v >= positions.size()) throw sgn::FormatError("invalid GU vertex");
            const auto &p = positions[v];
            const auto color = (polygon_alpha(c[3],flags,poly[2],mode) << 24) | (c[3] & 0xff00u)
                             | ((c[3] & 255) << 16) | ((c[3] >> 16) & 255);
            face[j] = {std::bit_cast<float>(c[0]),std::bit_cast<float>(c[1]),color,p.x,p.y,p.z};
        }
        submit(face,n,material,mode);
    }
}

inline Batch material_batch(const std::string &key, unsigned first, unsigned count, Blend mode)
{
    const bool translucent = mode != Blend::opaque;
    return {key,first,count,translucent,translucent,-1,mode};
}

// Keep this state separate from the HUD and shadow passes. Reapply after
// either one. GE constant white and black stand in for ONE and ZERO.
inline void apply_material(const Batch &b)
{
    if (b.alpha_test) {
        sceGuEnable(GU_ALPHA_TEST);
        sceGuAlphaFunc(GU_GEQUAL,b.blend ? 1 : 160,255);
    } else {
        sceGuDisable(GU_ALPHA_TEST);
    }
    if (!b.blend) {
        sceGuDepthMask(GU_FALSE);
        sceGuDisable(GU_BLEND);
        return;
    }
    sceGuDepthMask(GU_TRUE);
    sceGuEnable(GU_BLEND);
    switch (b.mode) {
    case Blend::add:
        sceGuBlendFunc(GU_ADD,GU_FIX,GU_FIX,0xffffff,0xffffff);
        break;
    case Blend::alpha_add:
        sceGuBlendFunc(GU_ADD,GU_SRC_ALPHA,GU_FIX,0,0xffffff);
        break;
    case Blend::multiply:
        sceGuBlendFunc(GU_ADD,GU_OTHER_COLOR,GU_FIX,0,0);
        break;
    default:
        sceGuBlendFunc(GU_ADD,GU_SRC_ALPHA,GU_ONE_MINUS_SRC_ALPHA,0,0);
        break;
    }
}

inline void triangles(std::vector<Vertex> &out, const Vertex *face, unsigned n, Blend mode)
{
    if (mode == Blend::opaque) {
        for (unsigned j = 1; j + 1 < n; ++j)
            out.insert(out.end(), {face[0],face[j],face[j+1]});
    } else {
        // Same strip diagonals and winding as the original 477CD0 table.
        unsigned order[15]{1,0,2};
        for (unsigned j = 3; j < n; ++j)
            order[j] = (j & 1u) ? n - (j - 1) / 2 : j / 2 + 1;
        for (unsigned j = 0; j + 2 < n; ++j)
            out.insert(out.end(), {face[order[j+(j&1)]],face[order[j+1-(j&1)]],face[order[j+2]]});
    }
}
} // namespace sgpgu
