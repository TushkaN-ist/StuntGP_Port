#include "particles.hpp"
#include "../gu/materials.hpp"
#include "sgn/race_session.hpp"
#include <pspgu.h>
#include <pspkernel.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>

namespace sgpgu {
namespace {
using namespace sgn::retail;
// Indices are the original scene 1 material prelude. Smokes and trails
// modulate an additive light, so their black texels must not darken the road.
constexpr const char *names[]={"light1","light2",nullptr,nullptr,"spark",
                               "skidmark2","corona5","smoke1","trail1","dust1","jet"};
constexpr unsigned materials=std::size(names), max_quads=1024, skid=5, jet=10;
std::array<Texture,materials> textures;
constexpr unsigned format=GU_TEXTURE_32BITF|GU_COLOR_8888|GU_VERTEX_32BITF|
                          GU_INDEX_16BIT|GU_TRANSFORM_3D;
// The frame owner syncs the GE before the following render. Keep vertices
// and indices outside the command list. Only state and draw commands go there.
// No default colour here. Keeping the pool zero-initialized avoids carrying
// 96 KiB of identical white vertices in each EBOOT.
struct Point {float u,v;std::uint32_t color;float x,y,z;};
static_assert(sizeof(Point)==sizeof(Vertex));
alignas(64) Point points[max_quads*4];
alignas(64) std::uint16_t indices[max_quads*6];
std::uint8_t ids[max_quads];
struct Counts {
    unsigned sparks{},effects{},smoke{},trails{},skids{},refuel{},quads{},draws{};
    unsigned flame{},player_flame{};
};
struct {
    Counts last{},total{};
    unsigned frames{},dropped{},peak{},peak_tick{},smoke_peak{},smoke_tick{},tick{};
} counters;

struct V {
    float x,y,z;
    V operator+(V b) const {return {x+b.x,y+b.y,z+b.z};}
    V operator-(V b) const {return {x-b.x,y-b.y,z-b.z};}
    V operator*(float f) const {return {x*f,y*f,z*f};}
};
template<class T> V xyz(const T &v) {return {v.x,v.y,v.z};}
V unit(V a) {
    const float r=a.x*a.x+a.y*a.y+a.z*a.z;
    return r>1e-12f ? a*(1.f/std::sqrt(r)) : V{};
}
V cross(V a,V b) {
    return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}
unsigned abgr(unsigned color,float alpha) {
    return (unsigned(std::clamp(alpha,0.f,255.f))<<24)|((color&255)<<16)|
           (color&0xff00)|((color>>16)&255);
}
constexpr std::array<float,4> full_uv{0,0,.998f,.998f};

struct Draw {
    const RaceSessionState &s;
    const Matrix &view;
    const float px,py,near_plane,far_plane;
    Counts &n=counters.last;
    unsigned counts[materials]{};
    Draw(const RaceSessionState &state,const Matrix &matrix)
        :s(state),view(matrix),px(s.frame_projection[0]*((4.f/3.f)/(480.f/272.f))),
         py(s.frame_projection[5]),near_plane(s.camera_lifecycle[0].clip_near),
         far_plane(s.camera_lifecycle[0].clip_far) {}

    // Work in eye space with positive depth, flipping its sign for GE only
    // in the final vertex writer. Preserve the game's (depth+1) divisor.
    V rotate(V p) const {
        const auto *m=view.m;
        return {p.x*m[0]+p.y*m[4]+p.z*m[8],p.x*m[1]+p.y*m[5]+p.z*m[9],
                -(p.x*m[2]+p.y*m[6]+p.z*m[10])};
    }
    V eye(V p) const {return rotate(p)+V{view.m[12],view.m[13],-view.m[14]};}
    bool visible(V p,float r) const {
        return p.z>=near_plane && p.z<=far_plane && (std::abs(p.x)-r)*px<p.z+1 &&
               (std::abs(p.y)-r)*py<p.z+1;
    }
    bool quad(unsigned id,V a,V b,V c,V d,unsigned ca,unsigned cb,
              const std::array<float,4> &uv=full_uv) {
        if (id>=materials || !textures[id].width || !((ca|cb)>>24)) return false;
        if (n.quads>=max_quads) {++counters.dropped;return false;}
        auto *v=points+4*n.quads;
        v[0]={uv[0],uv[1],ca,a.x,a.y,-a.z};
        v[1]={uv[2],uv[1],ca,b.x,b.y,-b.z};
        v[2]={uv[2],uv[3],cb,c.x,c.y,-c.z};
        v[3]={uv[0],uv[3],cb,d.x,d.y,-d.z};
        ids[n.quads++]=std::uint8_t(id);
        ++counts[id];
        return true;
    }
    bool sprite(unsigned id,V center,float rx,float ry,unsigned color,
                float ux=0,float uy=1) {
        if (!(rx>0 && ry>0) || !(color>>24) || !visible(center,rx+ry)) return false;
        V right{uy*rx,ux*rx,0}, up{ux*ry,-uy*ry,0};
        return quad(id,center-right+up,center+right+up,center+right-up,center-right-up,color,color);
    }
    void effects() {
        // 45E4F0 / 434590. The actual bank owns animation, color, size and
        // lifetime. Never synthesize emissions or advance a simulation timer.
        if (!s.effect_particles.active_signal) return;
        for (const auto &p:s.effect_particles.particles) {
            if (p.active!=1 || p.render_enabled!=1 || p.animation_binding ||
                p.source_undefined[6] || p.alpha<1 || p.scale<=0) continue;
            float ux=0,uy=1;
            if (p.flags&4) {
                const auto angle=unsigned(int(p.angle*(8192.f/360.f)))&8191u;
                ux=vehicle_tables::sine(angle+2048);
                uy=vehicle_tables::sine(angle);
            }
            if (sprite(p.texture,eye(xyz(p.position)),50*p.scale,50*p.scale,
                       abgr(p.color,p.alpha),ux,uy)) {
                ++n.effects;
                n.smoke+=p.texture==7;
            }
        }
    }
    // 41E410 retained projected ring coordinates are in the source viewport.
    // Recover the corresponding GE eye coordinates for depth-tested trails.
    V from_screen(V p,float w) const {
        return {(p.x-s.viewport.center_x)*w/(s.viewport.scale_x*s.frame_projection[0]),
                (s.viewport.center_y-p.y)*w/(s.viewport.scale_y*s.frame_projection[5]),w-1};
    }
    void world_head(const TrailRenderProfile &p,V head,float scale,float alpha) {
        if (p.head_enabled && p.head_scale[2]!=0)
            sprite(p.head_texture,head,50*scale*p.head_scale[0],50*scale*p.head_scale[1],
                   abgr(p.head_color,alpha*p.head_alpha));
    }
    template<class Ring>
    void screen_trail(const TrailRenderProfile &p,const Ring &ring,unsigned cursor,
                      unsigned count,float scale,float alpha) {
        // 41E760 draws the world-space lamp in addition to the 41EE10
        // screen-space streak for type 2. Types 4/8 have no world lamp.
        if (p.head_scale[2]!=0) world_head(p,eye(ring(p.capacity)),scale,alpha);
        V pos=ring(cursor);
        if (!(pos.z>0 && pos.z<=1)) return;
        const float depth=32.f/pos.z;
        const auto center=from_screen(pos,depth);
        if (!visible(center,100.f)) return;
        if (p.head_enabled) {
            const float dx=3200.f*scale*p.head_scale[0]/(s.viewport.scale_x*s.frame_projection[0]);
            const float dy=3200.f*scale*p.head_scale[1]/(s.viewport.scale_y*s.frame_projection[5]);
            sprite(p.head_texture,center,dx,dy,abgr(p.head_color,float(p.head_alpha)));
        }
        V prev_a{},prev_b{};
        for (unsigned j=0;j<p.max_segments && (j+1)*p.stride<count;++j) {
            cursor=(cursor+p.capacity-p.stride)%p.capacity;
            const auto next=ring(cursor);
            if (!(next.z>0 && next.z<=1)) break;
            const float x=next.x-pos.x,y=next.y-pos.y;
            const float len=x*x+y*y;
            if (!(len>0.00001f && len<480.f*480.f)) break;
            const float r=next.z*100.f*scale/std::sqrt(len);
            const V side{y*r,-x*r,0};
            if (!j) {
                prev_a=from_screen(pos-side*p.width[0],depth);
                prev_b=from_screen(pos+side*p.width[0],depth);
            }
            const float next_depth=32.f/next.z;
            const V next_a=from_screen(next-side*p.width[j+1],next_depth);
            const V next_b=from_screen(next+side*p.width[j+1],next_depth);
            const float opacity=alpha*p.alpha[j];
            quad(p.texture,prev_a,prev_b,next_b,next_a,
                 abgr(p.color[j],opacity),abgr(p.color[j+1],opacity),p.uv);
            pos=next;
            prev_a=next_a;
            prev_b=next_b;
        }
    }
    template<class Ring>
    void world_trail(const TrailRenderProfile &p,const Ring &ring,unsigned cursor,unsigned count,
                     float scale,float alpha,const VehicleMatrix &m) {
        const V head=eye(ring(p.capacity));
        if (!visible(head,800.f)) return;
        world_head(p,head,scale,alpha);
        if (count<=1) return;
        const auto &shape=trail_shape(s.trail_profiles,p.shape_identity);
        V axes[4];
        for (unsigned k=0;k<4;++k) {
            const auto v=xyz(shape[k]);
            axes[k]=rotate({v.x*m[0]+v.y*m[4]+v.z*m[8],v.x*m[1]+v.y*m[5]+v.z*m[9],
                            v.x*m[2]+v.y*m[6]+v.z*m[10]});
        }
        V a=eye(ring(cursor));
        float wa=scale*p.width[0];
        for (unsigned j=0;j<p.max_segments && j*p.stride<count-1;++j) {
            if (count<p.capacity && cursor<=p.stride) cursor=1;
            else cursor=(cursor+p.capacity-p.stride)%p.capacity;
            const auto b=eye(ring(cursor));
            const float wb=scale*p.width[j+1];
            if (a.z<near_plane || b.z<near_plane) break;
            if (visible(a,60) || visible(b,60)) {
                const auto ca=abgr(p.color[j],alpha*p.alpha[j]);
                const auto cb=abgr(p.color[j+1],alpha*p.alpha[j]);
                const auto face=[&](unsigned i,unsigned k) {
                    quad(p.texture,a+axes[i]*wa,a+axes[k]*wa,b+axes[k]*wb,b+axes[i]*wb,ca,cb,p.uv);
                };
                if (p.mode==1) {face(1,2);face(0,3);face(0,1);face(3,2);}
                else {face(0,1);face(2,3);}
            }
            a=b;
            wa=wb;
        }
    }
    void impacts() {
        const auto &list=s.impact_draw_list;
        if (list.cursor_is_null()) return;
        for (unsigned i=list.count;i>0;--i) {
            auto slot=list.slots[i-1];
            if (slot>=s.impact_particles.particles.size()) continue;
            const auto &p=s.impact_particles.particles[slot];
            if (unsigned(p.type)>=s.trail_profiles.profiles.size() || !p.field_434) continue;
            const auto &profile=s.trail_profiles.profiles[p.type];
            const auto ring=[&](unsigned at) {
                const auto *v=p.reserved.data()+4*at;
                return V{std::bit_cast<float>(v[0]),std::bit_cast<float>(v[1]),std::bit_cast<float>(v[2])};
            };
            const float gain=std::clamp(std::min(1.f,p.lifetime/15.f)*p.scale,.25f,1.f);
            const unsigned before=n.quads;
            if (!profile.shape_identity)
                screen_trail(profile,ring,p.field_430,p.field_434,gain,gain);
            else world_trail(profile,ring,p.field_430,p.field_434,gain,gain,
                             s.vehicles.physics[s.current_slot%6].orientation);
            // 415DF0 owns both collision sparks and energy-rail emissions.
            if (n.quads!=before) {
                if (p.type==4 || p.type==8) ++n.sparks;
                else if (p.type>=5 && p.type<=7) ++n.refuel;
                else ++n.trails;
            }
        }
    }
    void flames(ModelResource &model,unsigned slot,V origin,bool player) {
        const auto &cars=s.vehicles;
        const auto &car=cars.physics[slot];
        const auto &anchors=cars.anchors[slot];
        const auto &fx=cars.model_effects[slot];
        if (!fx.enabled || !anchors.effect_available[0]) return;

        // 4138A0 / 413B60 / 414130. Match the body joint and suspension
        // used by gu/cars.cpp. The anchor basis takes forward cross up,
        // whereas the PMD vertex basis takes up cross forward.
        const auto rear=unit(xyz(car.basis_z)*-1.f);
        const auto side=unit(cross(xyz(car.up),rear));
        const auto up=cross(rear,side);
        const auto body_z=unit(V{0,car.body_pitch,1});
        const auto body_x=unit(cross(V{car.body_roll,1,0},body_z));
        const auto body_y=cross(body_z,body_x);
        const auto chassis=[&](V axis) {return rotate(side*axis.x+up*axis.y+rear*axis.z);};
        const auto x=chassis(body_x),y=chassis(body_y),z=chassis(body_z);
        const auto base=origin+rotate(xyz(car.up))*(cars.contact[slot].rig.origin_y_offset-70.f);
        const auto lod=model.source_lod_index(0);
        for (unsigned k=0;k<2;++k) {
            if (!anchors.effect_available[k]) continue;
            const auto part=19+k;
            const auto scale=fx.current_scale[k];
            if (scale.x<=0 || scale.y<=0 || scale.z<=0) continue;
            const auto &a=anchors.effect_position[k];
            const auto pivot=xyz(model.part(lod,part).pivot);
            const V nozzle=base-x*a.x+y*(a.y+car.body_heave)+z*a.z+chassis(pivot);
            if (!visible(nozzle,100.f)) continue;
            const unsigned before=n.quads;
            // 416848 updates current_scale and scrolls the live LOD 0 V
            // coordinates each tick. Read them directly without advancing
            // the animation again on a repeated frame or during pause.
            polygons(model,lod,part,[&](Vertex *face,unsigned count,unsigned,Blend mode) {
                if (mode!=Blend::add || (count!=4 && count!=6)) return;
                Point p[6];
                for (unsigned j=0;j<count;++j) {
                    const auto &v=face[j];
                    const auto t=nozzle+x*(v.x*scale.x-pivot.x)+y*(v.y*scale.y-pivot.y)
                                       +z*(v.z*scale.z-pivot.z);
                    p[j]={v.u,v.v,v.color,t.x,t.y,-t.z};
                }
                // Retail strip 1,0,2,5,3,4 for a hexagonal cap (car 6).
                const auto emit=[&](unsigned a,unsigned b,unsigned c,unsigned d) {
                    if (n.quads>=max_quads) {++counters.dropped;return;}
                    auto *dst=points+n.quads*4;
                    dst[0]=p[a]; dst[1]=p[b]; dst[2]=p[c]; dst[3]=p[d];
                    ids[n.quads++]=jet;
                    ++counts[jet];
                };
                emit(0,1,2,count-1);
                if (count==6) emit(5,2,3,4);
            });
            if (n.quads!=before) {
                ++n.flame;
                if (player) ++n.player_flame;
            }
        }
    }
    void vehicle_trails(Session &session) {
        const auto &pad=s.controls.controllers[0];
        const auto &profile=s.trail_profiles.profiles;
        const auto &cars=s.vehicles;
        for (unsigned i=0;i<6;++i) {
            if (cars.race[i].active!=1) continue;
            const auto &car=cars.physics[i];
            const auto &state=cars.trails[i];
            const auto &inputs=cars.trail_inputs[i];
            const auto &samples=car.camera_effects.values;
            const auto &fx=cars.model_effects[i];
            const auto &pres=cars.presentation[i];
            const auto origin=eye(xyz(car.position));
            if (!visible(origin,1200)) continue;
            const auto model=cars.models[i].model;
            if (fx.enabled && model && !(i==pad.vehicle && pad.camera.mode==6))
                flames(session.models().at(*model),i,origin,i==pad.vehicle);
            const bool hidden=i==pad.vehicle && pad.camera.mode<10;
            const auto world=[&](unsigned type,const auto &buf,unsigned cursor,unsigned size,float gain) {
                if (gain<=0 || !size) return;
                const unsigned before=n.quads;
                world_trail(profile[type],[&](unsigned at){return xyz(buf[at]);},cursor,size,gain,gain,car.orientation);
                n.trails+=before!=n.quads;
            };
            const float launch=car.launch_effect_level/255.f;
            for (unsigned k=0;k<2;++k)
                if (cars.anchors[i].effect_available[k] && (k?pres.field_3508:pres.field_33c8)==1)
                    world(0,fx.trails[k],fx.cursor[k],samples[k],launch);
            const float d2=origin.x*origin.x+origin.y*origin.y+origin.z*origin.z;
            if (inputs.field_28a0 && inputs.pair_b_available[0] && samples[6]) {
                // 4154C0: read the latest pair B anchors, undo the 20-unit
                // downward offset from 4152D0 along the chassis up vector.
                // Derive the flicker from the world tick so pause freezes it.
                const float glow=std::min(std::sqrt(d2)*.00025f+.1f,1.f);
                const unsigned tick=s.simulation_tick;
                const float size=50.f*(glow*2.f+.01f*vehicle_tables::sine((tick*32)&8191));
                const unsigned angle=(0u-tick*2)&8191;
                const auto light=abgr(0xffffff,glow*192.f);
                for (unsigned k=0;k<2;++k) {
                    if (!inputs.pair_b_available[k] || !samples[6+k]) continue;
                    auto lamp=xyz(state.pair_b[k][profile[3].capacity])+xyz(car.up)*20.f;
                    n.trails+=sprite(6,eye(lamp),size,size,light,
                                     vehicle_tables::sine(angle+2048),vehicle_tables::sine(angle));
                }
            }
            if (hidden) continue;
            const float speed=std::min((car.speed-66.666664f)*.024f,1.f);
            if (s.impact_particles.rate_selector>=20)
                world(1,state.speed,samples[2],samples[3],speed);
            if (!inputs.field_28a0 || s.impact_particles.rate_selector<60) continue;
            for (unsigned k=0;k<2;++k) {
                const unsigned before=n.quads;
                if (samples[4+k])
                    screen_trail(profile[2],[&](unsigned at){return xyz(state.pair_a[k][at]);},
                                 state.cursor_a[k],samples[4+k],1,1);
                if (inputs.pair_b_available[k] && samples[6+k])
                    screen_trail(profile[3],[&](unsigned at){return xyz(state.pair_b[k][at]);},
                                 state.cursor_b[k],samples[6+k],1,std::min(d2*4e-8f,1.f));
                n.trails+=before!=n.quads;
            }
        }
    }
    void skids() {
        const auto &g=s.strip;
        // 41CD30 writes four world-space corners per tyre contact.
        constexpr std::array<float,4> uv{1,0,0,2};
        for (unsigned i=0;i<g.polygon_count;++i) {
            const auto *q=g.vertices.data()+i*4;
            // 41C607 seeds all ring slots from one dummy geometry template.
            if ((q[0].x==0 && q[0].y==0 && q[0].z==-50 && q[2].x==100) ||
                (q[0].x==q[2].x && q[0].y==q[2].y && q[0].z==q[2].z)) continue;
            V a=eye(xyz(q[0])),c=eye(xyz(q[3]));
            if (!(visible(a,60) || visible(c,60)) || a.z<near_plane || c.z<near_plane) continue;
            V b=eye(xyz(q[1])),d=eye(xyz(q[2]));
            // Pull the strip a fraction towards the camera to avoid Z fighting.
            if (quad(skid,a*.998f,b*.998f,c*.998f,d*.998f,~0u,~0u,uv)) ++n.skids;
        }
    }
    void submit() {
        if (!n.quads) return;
        unsigned begin[materials]{},next[materials]{};
        for (unsigned i=1;i<materials;++i)
            next[i]=begin[i]=begin[i-1]+counts[i-1]*6;
        for (unsigned i=0;i<n.quads;++i) {
            unsigned &k=next[ids[i]];
            for (unsigned corner:{0u,1u,2u,0u,2u,3u})
                indices[k++]=std::uint16_t(4*i+corner);
        }
        sceKernelDcacheWritebackRange(points,n.quads*4*sizeof(Point));
        sceKernelDcacheWritebackRange(indices,n.quads*6*sizeof(*indices));
        const Matrix identity{};
        sceGuSetMatrix(GU_VIEW,reinterpret_cast<const ScePspFMatrix4*>(&identity));
        sceGuEnable(GU_TEXTURE_2D);
        sceGuEnable(GU_BLEND);
        sceGuDisable(GU_ALPHA_TEST);
        sceGuDepthMask(GU_TRUE);
        auto group=[&](unsigned id) {
            const auto &t=textures[id];
            sceGuTexMode(t.format,0,0,t.swizzled);
            sceGuTexImage(0,t.width,t.height,t.width,t.pixels.data()+t.offset);
            sceGuDrawArray(GU_TRIANGLES,format,counts[id]*6,indices+begin[id],points);
            ++n.draws;
        };
        if (counts[skid]) {
            sceGuBlendFunc(GU_ADD,GU_OTHER_COLOR,GU_FIX,0,0);
            group(skid);
        }
        if (counts[jet]) {
            // PMD 19/20 use 58h/D8h (ONE + ONE), with scrolling repeat UV.
            sceGuBlendFunc(GU_ADD,GU_FIX,GU_FIX,0xffffff,0xffffff);
            group(jet);
        }
        sceGuBlendFunc(GU_ADD,GU_SRC_ALPHA,GU_FIX,0,0xffffff);
        sceGuTexWrap(GU_CLAMP,GU_CLAMP);
        for (unsigned id=0;id<materials;++id)
            if (id!=skid && id!=jet && counts[id]) group(id);
        sceGuTexWrap(GU_REPEAT,GU_REPEAT);
        sceGuBlendFunc(GU_ADD,GU_SRC_ALPHA,GU_ONE_MINUS_SRC_ALPHA,0,0);
        sceGuDepthMask(GU_FALSE);
        sceGuDisable(GU_BLEND);
        sceGuSetMatrix(GU_VIEW,reinterpret_cast<const ScePspFMatrix4*>(&view));
    }
};
} // namespace

void particles_init(Session &session) {
    counters={};
    for (unsigned id=0;id<materials;++id) {
        if (!names[id] || textures[id].width) continue;
        auto &t=textures[id];
        const auto key=std::string(id==jet ? "cars\\misc\\" : "misc\\")+names[id];
        if (!load_texture(session,key,t)) throw sgn::FormatError("missing particle texture "+key);
        sceKernelDcacheWritebackRange(t.pixels.data(),t.pixels.size());
    }
}
void particles_draw(Session &session,const Matrix &view) {
    auto &c=counters;
    ++c.frames;
    c.last={};
    c.tick=session.state().simulation_tick;
    Draw draw(session.state(),view);
    draw.impacts();
    draw.effects();
    draw.vehicle_trails(session);
    draw.skids();
    draw.submit();
    const auto &n=c.last;
    c.total.sparks+=n.sparks;c.total.effects+=n.effects;c.total.smoke+=n.smoke;
    c.total.trails+=n.trails;c.total.skids+=n.skids;c.total.refuel+=n.refuel;
    c.total.flame+=n.flame;c.total.player_flame+=n.player_flame;
    c.total.quads+=n.quads;c.total.draws+=n.draws;
    if (n.sparks>c.peak) {c.peak=n.sparks;c.peak_tick=c.tick;}
    if (n.smoke>c.smoke_peak) {c.smoke_peak=n.smoke;c.smoke_tick=c.tick;}
}
void particles_shutdown() { textures={}; }
void particles_report(char *out,unsigned size) {
    const auto &c=counters;
    const auto &n=c.last;
    const auto &t=c.total;
    std::snprintf(out,size,
        "PARTICLES tick=%u frames=%u sparks=%u effects=%u smoke=%u trails=%u skids=%u quads=%u draws=%u "
        "sparks_total=%u effects_total=%u smoke_total=%u trails_total=%u skids_total=%u quads_total=%u "
        "draws_total=%u peak_sparks=%u spark_tick=%u peak_smoke=%u smoke_tick=%u dropped=%u "
        "refuel=%u refuel_total=%u flame=%u player_flame=%u flame_total=%u player_flame_total=%u",
        c.tick,c.frames,n.sparks,n.effects,n.smoke,n.trails,n.skids,n.quads,n.draws,
        t.sparks,t.effects,t.smoke,t.trails,t.skids,t.quads,t.draws,c.peak,c.peak_tick,
        c.smoke_peak,c.smoke_tick,c.dropped,n.refuel,t.refuel,
        n.flame,n.player_flame,t.flame,t.player_flame);
}
} // namespace sgpgu
