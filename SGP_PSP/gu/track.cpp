#include "materials.hpp"
#include "track.hpp"
#include "sgn/pmd_scene.hpp"
#include "sgn/race_session.hpp"
#include <array>
#include <bit>
#include <cmath>
#include <map>
#include <tuple>

namespace sgpgu {
namespace {
using Cell = std::tuple<int, int, int>;
using Material = std::pair<Blend, unsigned>;
using Buckets = std::map<Cell, std::map<Material, std::vector<Vertex>>>;

// Keep entire polygons together. Mesh bounds are computed from the actual
// corners afterwards, so long faces that span several cells remain visible.
// The high warehouse roof is culled independently of the road underneath it.
Cell cell_for(sgn::Vec3 centre)
{
    constexpr float pitch = 12288.f;
    return {int(std::floor(centre.x / pitch)), int(std::floor(centre.y / pitch + .5f)),
            int(std::floor(centre.z / pitch))};
}

void append_part(sgn::retail::ModelResource &model, unsigned lod, unsigned part, bool start_banner, Buckets &buckets)
{
    const auto binding = model.part(lod, part);
    if (part && binding.flags != 1) return;
    const auto &t = binding.transform;
    const auto pose = sgn::authored_part_pose(
        {binding.flags, 0, binding.pivot, t.position, t.scale, t.forward, t.up}, model.part_count(lod) > 1);
    // prepare_animated_track_part puts the plain backing directly on the
    // printed half. The GU draws both sides, so the backing hides the print.
    const auto front_count = start_banner ? model.source_attributes(lod,part).size()/2 : 0;
    unsigned polygon = 0;
    polygons(model,lod,part,[&](Vertex *face,unsigned n,unsigned material,Blend mode) {
        if (start_banner && polygon++ >= front_count) return;
        sgn::Vec3 centre{};
        for (unsigned j = 0; j < n; ++j) {
            auto &p = face[j];
            const auto world = part ? pose.position + sgn::transform_direction(pose, {p.x,p.y,p.z})
                                    : sgn::Vec3{p.x,p.y,p.z};
            centre = centre + world;
            p.x = world.x; p.y = world.y; p.z = world.z;
        }
        auto &out = buckets[cell_for(centre * (1.f / n))][{mode,material}];
        triangles(out,face,n,mode);
    });
}
} // namespace

unsigned TrackClipCache::add(const Vertex *src,unsigned n)
{
    if(n<12 || n>65535)return 0;
    // Batch-local indices keep the hot data small. Layout: unique count,
    // corner-to-position map, then the first source corner for each position.
    const unsigned id=unsigned(indices.size())+1;
    indices.resize(id+2*n);
    auto *index=indices.data()+id;
    auto *representatives=index+n;
    unsigned unique=0;
    using Position=std::array<std::uint32_t,3>;
    std::map<Position,std::uint16_t> positions;
    for(unsigned i=0;i<n;++i) {
        const auto &v=src[i];
        const auto key=std::bit_cast<Position>(std::array{v.x,v.y,v.z});
        auto [it,inserted]=positions.try_emplace(key,std::uint16_t(unique));
        if(inserted)representatives[unique++]=std::uint16_t(i);
        index[i]=it->second;
    }
    // Avoid indirect lookups on triangle lists with little sharing.
    if(3*unique>2*n) {
        indices.resize(id-1);
        return 0;
    }
    index[-1]=std::uint16_t(unique);
    indices.resize(id+n+unique);
    if(masks.size()<unique)masks.resize(unique);
    return id;
}

void load_track(Session &session, Meshes &out)
{
    out.clear();
    // The preview session already validated and relocated this visual PMD.
    // Slot 3 is the scene's track. Its material table includes TRACKTEXSET.
    const auto handle = session.scene_resources().model_handle(3);
    if (!handle) throw sgn::FormatError("track GU model missing");
    auto &model = session.models().at(*handle);
    const auto lod = model.source_lod_index(0);
    const auto &textures = model.geometry(lod).textures;
    Buckets buckets;
    const auto &animations = session.state().track_part_animations;
    for (unsigned part = 0; part < model.part_count(lod); ++part) {
        const bool start_banner = part && animations && part < animations->records().size() &&
                                  animations->records()[part].kind == 1;
        append_part(model,lod,part,start_banner,buckets);
    }
    if (buckets.empty()) throw sgn::FormatError("empty track GU model");
    out.reserve(out.size()+buckets.size());
    for (const auto &[cell, materials] : buckets) {
        auto &mesh = out.emplace_back();
        unsigned vertices = 0;
        for (const auto &[key, group] : materials) vertices += group.size();
        mesh.vertices.reserve(vertices);
        mesh.batches.reserve(materials.size());
        for (const auto &[key, group] : materials) {
            const auto [mode, material] = key;
            mesh.batches.push_back(material_batch(sgn::canonical(textures.at(material)),
                                    unsigned(mesh.vertices.size()), unsigned(group.size()), mode));
            mesh.vertices.insert(mesh.vertices.end(),group.begin(),group.end());
        }
    }
}
} // namespace sgpgu
