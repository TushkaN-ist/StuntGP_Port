// Native GU meshes from the same resident PMD rigs used by the race session.
#include "cars.hpp"
#include "materials.hpp"
#include "sgn/race_session.hpp"
#include "../race/angle_index.hpp"
#include "../play/detail.hpp"
#include <pspkernel.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace sgpgu {
namespace {
using sgn::Vec3;
using sgn::retail::ModelResource;
using sgn::retail::VehicleMatrix;
using sgn::retail::VehicleState;
// Body, wheels and the antenna chain precede both light groups in the GU
// list. Keep the chain in the normal ghost and recovery passes as well.
constexpr unsigned parts[]{0,1,2,3,4,11,12,13,14,15,16,5,10};
constexpr unsigned carCount = 6, lights = 2, solidParts = std::size(parts)-lights;
constexpr unsigned meshCount = carCount*(solidParts+lights);
static_assert(parts[solidParts]==5);

Mesh &car_part(Meshes &meshes, unsigned slot, unsigned index)
{
    return index < solidParts ? meshes[slot*solidParts+index]
                              : meshes[carCount*solidParts+slot*lights+(index-solidParts)];
}

struct Pose {
    Vec3 x, y, z, p;
    Vec3 rotate(Vec3 v) const {
        return {x.x*v.x + y.x*v.y + z.x*v.z,
                x.y*v.x + y.y*v.y + z.y*v.z,
                x.z*v.x + y.z*v.y + z.z*v.z};
    }
    Vec3 point(Vec3 v) const {
        const auto r = rotate(v);
        return {p.x + r.x, p.y + r.y, p.z + r.z};
    }
    Matrix transform(const Pose& child) const {
        const auto a = rotate(child.x), b = rotate(child.y), c = rotate(child.z), d = point(child.p);
        return {{a.x,a.y,a.z,0, b.x,b.y,b.z,0, c.x,c.y,c.z,0, d.x,d.y,d.z,1}};
    }
};

Vec3 unit(Vec3 v, Vec3 fallback)
{
    const float d = v.x*v.x + v.y*v.y + v.z*v.z;
    if (!(d > 1e-12f)) return fallback;
    const float k = 1.f/std::sqrt(d);
    return {v.x*k, v.y*k, v.z*k};
}

Pose pose(Vec3 p, Vec3 y, Vec3 z)
{
    z = unit(z, {0,0,1});
    const float dot = z.x*y.x + z.y*y.y + z.z*y.z;
    y = unit({y.x-dot*z.x, y.y-dot*z.y, y.z-dot*z.z}, {0,1,0});
    return {{y.y*z.z - y.z*z.y, y.z*z.x - y.x*z.z, y.x*z.y - y.y*z.x}, y, z, p};
}

Pose chassis(const VehicleState& v, float contactHeight)
{
    // vehicle_draw_pose + allocate_outer_model_matrices: vehicle forward
    // points along the nose while PMD local +Z points towards the rear.
    const float offset = 70.f - contactHeight;
    return pose({v.position.x - offset*v.up.x, v.position.y - offset*v.up.y,
                 v.position.z - offset*v.up.z}, v.up, {-v.basis_z.x,-v.basis_z.y,-v.basis_z.z});
}

Pose wheel(const VehicleMatrix& roll, float c, float s, Vec3 center, bool front)
{
    // 414370 supplies wheel rotation each physics step. Only parts 3 and 4 steer.
    auto axis = [&](unsigned i) {
        if (!front) return Vec3{roll[i],roll[i+1],roll[i+2]};
        return Vec3{c*roll[i] + s*roll[i+2], roll[i+1],
                    -s*roll[i] + c*roll[i+2]};
    };
    return {axis(0),axis(4),axis(8),center};
}

void same_basis(Matrix& dst, const Matrix& src, Vec3 center)
{
    // Keep distinct PMD pivots when two parts share their world orientation.
    std::copy_n(src.m,12,dst.m);
    dst.m[12]=center.x; dst.m[13]=center.y; dst.m[14]=center.z; dst.m[15]=1;
}

void brake_alpha(Mesh& mesh, unsigned signal)
{
    if (mesh.vertices.empty()) throw sgn::FormatError("GU vehicle has no brake mesh");
    const unsigned alpha = signal << 24;
    if ((mesh.vertices.front().color & 0xff000000u) == alpha) return;
    for (auto &vertex : mesh.vertices) vertex.color = (vertex.color & 0xffffffu) | alpha;
    sceKernelDcacheWritebackRange(mesh.vertices.data(),mesh.vertices.size()*sizeof(Vertex));
}

std::uint32_t paint(unsigned color,float light)
{
    auto channel = [&](unsigned shift) { return unsigned(((color >> shift)&255u)*light + .5f) << shift; };
    return (color & 0xff000000u) | channel(0) | channel(8) | channel(16);
}

void add_part(Mesh& dst, ModelResource& resource, unsigned lod, unsigned part)
{
    const auto& textures = resource.geometry(lod).textures;
    const auto binding = resource.part(lod,part);
    const auto& t = binding.transform;
    const auto pivot = binding.pivot;
    const bool antenna = part >= 11;
    struct Group {
        std::vector<Vertex> vertices;
        std::vector<std::uint8_t> faces;
    };
    std::map<std::pair<Blend,unsigned>,Group> groups;
    const auto attributes = resource.source_attributes(lod,part);
    unsigned polygon = 0;
    polygons(resource,lod,part,[&](Vertex *face,unsigned n,unsigned material,Blend mode) {
        const auto flags = attributes[polygon++][3];
        // update_vehicle_brake_lights writes mode 60h on the first change of
        // brake_signal, even when the initial authored flag differs by car.
        if (part == 5) mode = Blend::alpha_add;
        const auto point = [&](unsigned j) { const auto &v = face[j]; return Vec3{v.x,v.y,v.z}; };
        const auto normal = sgn::normal(sgn::cross(point(1)-point(0),point(2)-point(0)));
        const float light = part == 5 || part == 10 ? 1.f : part ? (antenna ? 1.f : .91f)
                            : std::clamp(.84f+.19f*normal.y-.065f*normal.x+.05f*normal.z,.60f,1.f);
        for (unsigned j = 0; j < n; ++j) {
            auto &v = face[j];
            const Vec3 p{v.x*t.scale.x - pivot.x, v.y*t.scale.y - pivot.y, v.z*t.scale.z - pivot.z};
            v = {v.u,v.v,paint(v.color,light),p.x,p.y,p.z};
        }
        auto& group = groups[{mode,material}];
        triangles(group.vertices,face,n,mode);
        if (mode == Blend::opaque)
            group.faces.push_back(std::uint8_t(n | (flags & 0x80u)));
    });
    for (const auto &[id,group] : groups) {
        const auto& vertices = group.vertices;
        const auto [mode,material] = id;
        const auto key = sgn::canonical(textures.at(material));
        if (dst.batches.empty() || dst.batches.back().texture != key || dst.batches.back().mode != mode)
            dst.batches.push_back(material_batch(key,unsigned(dst.vertices.size()),0,mode));
        dst.batches.back().count += vertices.size();
        dst.vertices.insert(dst.vertices.end(),vertices.begin(),vertices.end());
        dst.recovery_faces.insert(dst.recovery_faces.end(),group.faces.begin(),group.faces.end());
    }
}

ModelResource& model(Session& session, unsigned slot)
{
    const auto id = session.state().vehicles.models[slot].model;
    if (!id || session.models().source_backed(*id))
        throw sgn::FormatError("GU requires a resident preview vehicle PMD");
    return session.models().at(*id);
}
} // namespace

RecoveryView::RecoveryView(const Matrix& model, float eye_x, float eye_y, float eye_z)
{
    // Rigid part matrices. Scale is baked into each mesh.
    const auto* m = model.m;
    const float dx=eye_x-m[12], dy=eye_y-m[13], dz=eye_z-m[14];
    x=dx*m[0]+dy*m[1]+dz*m[2];
    y=dx*m[4]+dy*m[5]+dz*m[6];
    z=dx*m[8]+dy*m[9]+dz*m[10];
}

unsigned RecoveryView::indices(const Mesh& mesh, const Batch& batch, std::uint16_t* out)
{
    // 429E2F rejects the reverse side *before* moving faces to the alpha
    // list. Drawing both sides without depth writes would add them together.
    unsigned used=0;
    for (unsigned first=0; first<batch.count;) {
        const auto header=mesh.recovery_faces.at(face++);
        const unsigned n=header & 0x7fu;
        const unsigned count=3*(n-2);
        const auto* v=mesh.vertices.data()+batch.first+first;
        const unsigned base=first;
        first+=count;
        if (!(header & 0x80u)) {
            const float ax=v[1].x-v[0].x, ay=v[1].y-v[0].y, az=v[1].z-v[0].z;
            const float bx=v[2].x-v[0].x, by=v[2].y-v[0].y, bz=v[2].z-v[0].z;
            const float facing=(ay*bz-az*by)*(x-v[0].x) + (az*bx-ax*bz)*(y-v[0].y)
                              + (ax*by-ay*bx)*(z-v[0].z);
            if (facing<=0) continue;
        }
        // 477CD0 alpha strip, addressing the original fan's duplicated
        // corners. The result never exceeds batch.count or its 16-bit range.
        unsigned a=base+1, b=base;
        for (unsigned j=2; j<n; ++j) {
            const unsigned corner=(j&1) ? n-(j-1)/2 : j/2+1;
            const unsigned c=base+3*corner-4;
            out[used++]=std::uint16_t((j&1) ? b : a);
            out[used++]=std::uint16_t((j&1) ? a : b);
            out[used++]=std::uint16_t(c);
            a=b;
            b=c;
        }
    }
    return used;
}

void load_cars(Session& session, Meshes& meshes)
{
    meshes.clear();
    meshes.resize(meshCount);
    const bool simplify=sgpplay::low_detail() && session.state().level.game_type==2;
    const unsigned player=session.state().controls.controllers[0].vehicle;
    for (unsigned slot = 0; slot < carCount; ++slot) {
        // Challenge has one PMD. Time Trial reserves some, but not all,
        // of the other slots for the original ghost replay system.
        if (!session.state().vehicles.models[slot].model) {
            for (unsigned i=0;i<std::size(parts);++i) {
                auto &mesh=car_part(meshes,slot,i);
                mesh.car=int(slot);
                mesh.visible=false;
            }
            continue;
        }
        auto& resource = model(session,slot);
        unsigned detail=0;
        // Car1–16 provide a low-poly rig in PMD slot 2. Car17–20 alias
        // all four slots to their single rig. Never reduce the player's car.
        if (simplify && slot!=player) detail=2;
        const auto lod = resource.source_lod_index(detail);
        for (unsigned i = 0; i < std::size(parts); ++i) {
            auto &mesh = car_part(meshes,slot,i);
            mesh.car = int(slot);
            add_part(mesh,resource,lod,parts[i]);
            if (mesh.vertices.empty() || mesh.vertices.size()%3)
                throw sgn::FormatError("invalid GU vehicle geometry");
        }
        if (session.state().level.game_type==4 && slot) {
            // Replay meshes use the existing translucent pass, after solid
            // cars, with depth testing but no depth writes. Tint once at load.
            for (unsigned i=0;i<solidParts;++i) {
                auto &mesh=car_part(meshes,slot,i);
                for (auto &v:mesh.vertices)
                    v.color=(v.color&0xffffffu) | (((v.color>>24)*88u/255u)<<24);
                for (auto &b:mesh.batches) {
                    b.mode=Blend::alpha;
                    b.blend=b.alpha_test=true;
                }
            }
        }
    }
    update_cars(session,meshes);
}

void update_cars(Session& session, Meshes& meshes)
{
    update_cars(session, meshes, (1u << carCount) - 1);
}

void update_cars(Session& session, Meshes& meshes, unsigned visible_mask)
{
    if (meshes.size() != meshCount)
        throw sgn::FormatError("GU car meshes not initialized");
    const auto& vehicles = session.state().vehicles;
    for (unsigned slot = 0; slot < carCount; ++slot) {
        const bool ghost=session.state().level.game_type==4 && slot;
        const auto& v = vehicles.physics[slot];
        const bool active = vehicles.race[slot].active==1 && (!ghost || vehicles.race[0].lap_index>=0);
        const bool braking = active && !ghost && v.brake_signal>0;
        // Keep the vertex alpha history even if this car is outside the camera.
        if (braking) brake_alpha(car_part(meshes,slot,solidParts),unsigned(v.brake_signal));
        if (!active || !(visible_mask & (1u << slot))) {
            for (unsigned i=0;i<std::size(parts);++i) car_part(meshes,slot,i).visible=false;
            continue;
        }
        auto& resource = model(session,slot);
        // The authored rigs share pivots and transform indices. Read live
        // flags from the simulation's original rig even for lighter meshes.
        const auto lod = resource.source_lod_index(0);
        const auto root = chassis(v,vehicles.contact[slot].rig.origin_y_offset);
        // Same truncated table index as vehicle_rotation(1), without soft-double
        // arithmetic or building a 4x4 matrix for just two coefficients.
        const auto index = sgn::retail::psp_angle_index(v.steering);
        const auto s = sgn::retail::vehicle_tables::sine(index);
        const auto c = sgn::retail::vehicle_tables::sine(index+2048);
        const auto& wheels = vehicles.wheels[slot];
        const bool recovering = !ghost && recovery_translucent(vehicles.race[slot].collision_hold);
        const auto& anchor=vehicles.anchors[slot];
        const auto body=pose({0,v.body_heave,0},{v.body_roll,1,0},{0,v.body_pitch,1});
        // Same far cutoff as vehicle_model_detail_level / hide_distant_vehicle_details.
        // Continue ticking distant springs so they have no discontinuity on return.
        const auto& pad=session.state().controls.controllers[0];
        const auto& view=session.state().frame_world_view;
        const auto& eye=pad.camera.position;
        const auto depth=(v.position.x-eye.x)*view[2]+(v.position.y-eye.y)*view[6]+
                         (v.position.z-eye.z)*view[10];
        const bool show_chain=slot==pad.vehicle || depth<=3125.f*pad.camera.lens;
        // 413E60: the anchor basis uses forward cross up, while the PMD
        // rotation uses up cross forward. Heave applies only at the base.
        const auto& a=anchor.position;
        auto joint=body.point({-a.x,a.y,a.z});
        for (unsigned i = 0; i < std::size(parts); ++i) {
            const auto part = parts[i];
            auto &mesh = car_part(meshes,slot,i);
            mesh.visible = part>=11 ? show_chain : (i<solidParts || (part==5 ? braking : !ghost));
            if (!mesh.visible) continue;
            mesh.recovering = recovering && !mesh.recovery_faces.empty();
            const auto binding = resource.part(lod,part);
            if (part==10 && binding.flags!=1) {
                mesh.visible=false;
                continue;
            }
            const auto& p = binding.transform.position;
            const auto& pivot = binding.pivot;
            if (part>=11) {
                // 417F10 publishes directions at physics rate. Before the
                // first tick, use the authored rest axis at all six joints.
                const auto& live=vehicles.segments[slot].items[part-11].direction;
                const auto& d=(live.x || live.y || live.z) ? live : anchor.forward;
                const auto axis=body.rotate({-d.x,d.y,d.z});
                const Vec3 center{joint.x+pivot.x,joint.y+pivot.y,joint.z+pivot.z};
                mesh.model=root.transform(pose(center,binding.transform.up,axis));
                joint.x+=anchor.extent*axis.x;
                joint.y+=anchor.extent*axis.y;
                joint.z+=anchor.extent*axis.z;
                continue;
            }
            const Vec3 origin{p.x+pivot.x, ((!part || part>=5) ? v.body_heave : p.y)+pivot.y, p.z+pivot.z};
            if (!part) {
                mesh.model = root.transform({body.x,body.y,body.z,origin});
            } else if (part>=5) {
                same_basis(mesh.model,car_part(meshes,slot,0).model,root.point(origin));
            } else {
                const auto& rotation = wheels[part-1].rotation;
                // Compare within one axle only. Sliding and ghost playback can
                // give each wheel its own phase even when the car goes straight.
                if (!(part&1) && rotation[5]==wheels[part-2].rotation[5] &&
                    !std::memcmp(rotation.data(),wheels[part-2].rotation.data(),16*sizeof(float)))
                    same_basis(mesh.model,car_part(meshes,slot,i-1).model,root.point(origin));
                else
                    mesh.model = root.transform(wheel(rotation,c,s,origin,part>=3));
            }
        }
    }
}
} // namespace sgpgu
