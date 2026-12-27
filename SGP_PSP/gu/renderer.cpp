#include "scene.hpp"
#include "clip.hpp"
#include "track.hpp"
#include "cars.hpp"
#include "materials.hpp"
#include "renderer.hpp"
#include "../play/camera.hpp"
#include "../play/hud.hpp"
#include "../play/network.hpp"
#include "../play/player.hpp"
#include "../play/particles.hpp"
namespace sgpplay {void release_menu();}
#include "sgn/race_session.hpp"
#include <pspkernel.h>
#include <pspgu.h>
#include <pspge.h>
#include <pspdisplay.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <cstdlib>
#include <malloc.h>
#include <stdexcept>
#include <unordered_map>

sgpgu::Session &gu_session();

namespace sgpgu {
namespace {
constexpr int W=480,H=272,stride=512, frame_bytes=4*stride*H;
constexpr float tan_x=0.795f,tan_y=tan_x*H/W, znear=62.f, zfar=115000.f;
constexpr unsigned vertex_type=GU_TEXTURE_32BITF|GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_3D;
alignas(64) unsigned commands[128*1024];
static_assert(sizeof(Vertex)==24 && sizeof(Matrix)==sizeof(ScePspFMatrix4));
struct V {
    float x,y,z;
    V operator+(V b) const {return {x+b.x,y+b.y,z+b.z};}
    V operator-(V b) const {return {x-b.x,y-b.y,z-b.z};}
    V operator*(float f) const {return {x*f,y*f,z*f};}
};
float dot(V a,V b) {return a.x*b.x+a.y*b.y+a.z*b.z;}
V cross(V a,V b) {return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
V unit(V a,V def) {
    const float d=dot(a,a);
    return d>1.e-6f ? a*(1.f/std::sqrt(d)):def;
}
void matrix(int kind,const Matrix &a) {
    sceGuSetMatrix(kind,reinterpret_cast<const ScePspFMatrix4*>(&a));
}
struct Camera {
    V heading{0,0,1}, eye{},x{},y{},z{};
    bool fresh=true;
    Matrix view;
    PlayerCamera lens;
    float tan_x{},tan_y{},znear{},zfar{},side_scale{},top_scale{};
    void follow(Session &session) {
        if(!fresh && (sgpplay::paused() ||
           (sgpplay::finished() && session.state().level.game_type==4)))return;
        lens=player_camera(session);
        tan_x=lens.tan_x;tan_y=lens.tan_y;znear=lens.znear;zfar=lens.zfar;
        side_scale=std::sqrt(1.f+tan_x*tan_x);
        top_scale=std::sqrt(1.f+tan_y*tan_y);
        eye={lens.eye[0],lens.eye[1],lens.eye[2]};
        view=lens.view;
        auto *m=view.m;
        x={m[0],m[4],m[8]};y={m[1],m[5],m[9]};z={-m[2],-m[6],-m[10]};
        fresh=false;
    }
    void planes(Clipper &clipper) const {
        clipper.used=0;
        const auto plane=[this](V n,float bias=0.f){return Plane{n.x,n.y,n.z,-dot(eye,n)-bias};};
        clipper.p[0]=plane(z,znear+2.f);
        // The GE may discard a whole triangle if one vertex projects
        // outside 0..4095. Leave room around the 2048 viewport centre
        // even at maximum camera zoom. Keep the usual 4.8 guard otherwise.
        const float side=std::min(4.8f,1900.f*tan_x/(W*.5f));
        const float top=std::min(4.8f,1900.f*tan_y/(H*.5f));
        clipper.p[1]=plane(z*side+x);
        clipper.p[2]=plane(z*side-x);
        clipper.p[3]=plane(z*top+y);
        clipper.p[4]=plane(z*top-y);
    }
    bool sees(Mesh &m) const {
        const V v=V{m.cx,m.cy,m.cz}-eye;
        const float d=dot(z,v), r=m.radius;
        m.clip=(d<r*1.6f+znear+4.f);
        return d+r>znear && d-r<zfar &&
               std::abs(dot(x,v))<=d*tan_x+r*side_scale &&
               std::abs(dot(y,v))<=d*tan_y+r*top_scale;
    }
    bool sees_sphere(V center,float radius) const {
        const auto v=center-eye;
        const float d=dot(z,v);
        return d+radius>znear && d-radius<zfar &&
               std::abs(dot(x,v))<=d*tan_x+radius*side_scale &&
               std::abs(dot(y,v))<=d*tan_y+radius*top_scale;
    }
};
struct Item {
    const Mesh *mesh;
    const Batch *batch;
    unsigned clip_id{};
};
// Static PMD receiver planes are independent of the physics contact scratch.
// The XZ grid keeps the six downward shadow queries local to the cars.
struct Ground {
    struct Face {
        V base,normal;
        float ux,uz,vx,vz;
    };
    std::vector<Face> faces;
    std::vector<unsigned> cells[64*64];
    static int bin(float p) {return std::clamp(int(std::floor(p/4096.f))+32,0,63);}
    void build(const std::vector<Item> &parts) {
        for(const auto &item:parts) {
            const auto &b=*item.batch;
            const auto *v=item.mesh->vertices.data()+b.first;
            for(unsigned k=0;k<b.count;k+=3,v+=3) {
                const V a{v[0].x,v[0].y,v[0].z},b1{v[1].x,v[1].y,v[1].z},c{v[2].x,v[2].y,v[2].z};
                const V u=b1-a,w=c-a;
                const float det=u.x*w.z-u.z*w.x;
                if(std::abs(det)<100.f)continue;
                V n=unit(cross(u,w),{});
                if(n.y<0)n=n*(-1.f);
                if(n.y<.55f)continue;
                const auto index=unsigned(faces.size());
                faces.push_back({a,n,w.z/det,-w.x/det,-u.z/det,u.x/det});
                const int left=bin(std::min({a.x,b1.x,c.x})),right=bin(std::max({a.x,b1.x,c.x}));
                const int top=bin(std::min({a.z,b1.z,c.z})),bottom=bin(std::max({a.z,b1.z,c.z}));
                for(int z=top;z<=bottom;++z) for(int x=left;x<=right;++x)cells[z*64+x].push_back(index);
            }
        }
    }
    float below(V point,V &normal) const {
        float h=460.f;
        for(const auto index:cells[bin(point.z)*64+bin(point.x)]) {
            const auto &f=faces[index];
            const V delta=point-f.base;
            const float u=f.ux*delta.x+f.uz*delta.z;
            const float v=f.vx*delta.x+f.vz*delta.z;
            if(u<-.0001f || v<-.0001f || u+v>1.0001f)continue;
            const float gap=dot(delta,f.normal)/f.normal.y;
            if(gap>25.f && gap<h) {h=gap;normal=f.normal;}
        }
        return h;
    }
};
struct Renderer {
    Meshes track,cars;
    Camera camera;
    Clipper clipper;
    TrackClipCache clip_cache;
    Ground ground;
    std::unordered_map<std::string,int> ids;
    std::vector<Texture> textures;
    Texture sky;
    // Both 8888 buffers and the 16-bit depth surface stay at their
    // original addresses. Only the unused end of EDRAM is available.
    static constexpr unsigned surfaces=2*frame_bytes+2*stride*H;
    std::vector<const void*> pixels;
    const void *sky_pixels{};
    unsigned resident_bytes{},resident_count{};
    std::vector<Item> opaque,translucent;
    unsigned missing{},texture_bytes{},vertices{},batch_count{};
    unsigned buffer{};
    int current=-2;
    int material{-1};
    unsigned modes[5]{},tested{};
    unsigned glass{},glass_now{},glass_peak{},glass_tick{};
    unsigned recovery_now{},recovery_frames{};
    int texture(Session &s,const std::string &key) {
        if(key.empty())return -1;
        auto found=ids.find(key);
        if(found!=ids.end())return found->second;
        Texture tex;
        int id=-1;
        if(load_texture(s,key,tex)) {
            id=int(textures.size());
            texture_bytes+=tex.pixels.size();
            textures.push_back(std::move(tex));
        } else ++missing;
        ids.emplace(key,id);
        return id;
    }
    void prepare(Session &s,Meshes &meshes) {
        for(auto &m:meshes) {
            // Car part indices are fixed even for unused starting positions.
            // Empty slots have no bounds. Squaring sentinel coordinates
            // here used to overflow on every part of each absent car.
            if(m.vertices.empty()) {
                if(!m.batches.empty())throw std::runtime_error("GU batch without geometry");
                m.visible=false;
                continue;
            }
            const auto &first=m.vertices.front();
            V lo{first.x,first.y,first.z},hi=lo;
            for(const auto &v:m.vertices) {
                lo={std::min(lo.x,v.x),std::min(lo.y,v.y),std::min(lo.z,v.z)};
                hi={std::max(hi.x,v.x),std::max(hi.y,v.y),std::max(hi.z,v.z)};
            }
            const auto center=(lo+hi)*.5f;
            m.cx=center.x; m.cy=center.y; m.cz=center.z;
            m.radius=std::sqrt(dot(hi-center,hi-center))+4.f;
            vertices+=m.vertices.size();
            for(auto &b:m.batches) {
                if(!b.count || b.first+b.count>m.vertices.size() || b.count%3 || b.count>65535)
                    throw std::runtime_error("GU invalid triangle batch");
                ++batch_count;
                if (m.car<0) {
                    // Track cells group many different materials. A small
                    // batch in a cell crossing the eye can still be sent
                    // straight from cached geometry without CPU clipping.
                    V low=hi,high=lo;
                    for(unsigned i=b.first;i<b.first+b.count;++i) {
                        const auto &v=m.vertices[i];
                        low={std::min(low.x,v.x),std::min(low.y,v.y),std::min(low.z,v.z)};
                        high={std::max(high.x,v.x),std::max(high.y,v.y),std::max(high.z,v.z)};
                    }
                    auto c=(low+high)*.5f;
                    b.cx=c.x;b.cy=c.y;b.cz=c.z;
                    b.radius=std::sqrt(dot(high-c,high-c))+4.f;
                }
                b.texture_id=texture(s,b.texture);
                if(b.texture_id>=0) {
                    const Texture &t=textures[b.texture_id];
                    b.alpha_test|=t.alpha_test && !b.blend;
                    b.blend|=t.blend;
                }
                if(m.car<0) {
                    Item item{&m,&b};
                    item.clip_id=clip_cache.add(m.vertices.data()+b.first,b.count);
                    (b.blend?translucent:opaque).push_back(item);
                }
            }
        }
    }
    void cache_textures() {
        const unsigned capacity=sceGeEdramGetSize();
        if(capacity<surfaces)throw std::runtime_error("GU framebuffer allocation");
        auto *base=static_cast<unsigned char*>(sceGeEdramGetAddr());
        const auto place=[&](const Texture &t)->const void* {
            const auto *src=t.pixels.data()+t.offset;
            const unsigned bytes=t.width*t.height*2;
            const unsigned at=surfaces+resident_bytes;
            if(!base || !bytes || t.format!=GU_PSM_5551 || bytes>capacity-at ||
               (bytes&63) || bytes>t.pixels.size()-t.offset)return src;
            std::memcpy(base+at,src,bytes);
            resident_bytes+=bytes;
            ++resident_count;
            return base+at;
        };
        // The panorama covers the viewport. Prefer the materials with
        // the most static track corners next, followed by car textures.
        if(sky.width)sky_pixels=place(sky);
        std::vector<unsigned> weight(textures.size()),order;
        for(const auto &m:track)for(const auto &b:m.batches)
            if(b.texture_id>=0)weight[b.texture_id]+=b.count;
        for(unsigned i=0;i<textures.size();++i)order.push_back(i);
        std::stable_sort(order.begin(),order.end(),[&](unsigned a,unsigned b){return weight[a]>weight[b];});
        pixels.resize(textures.size());
        for(unsigned i:order)pixels[i]=place(textures[i]);
    }
    bool initialized{};
    void start(Session &s,char *info,unsigned size) {
        sgpplay::net::load_stage("GU track");
        load_track(s,track);
        sgpplay::net::load_stage("GU cars");
        load_cars(s,cars);
        if(track.empty() || cars.empty()) throw std::runtime_error("GU race models missing");
        sgpplay::net::load_stage("GU track materials");
        prepare(s,track);
        sgpplay::net::load_stage("GU car materials");
        prepare(s,cars);
        sgpplay::net::load_stage("GU ground");
        ground.build(opaque);
        std::stable_sort(opaque.begin(),opaque.end(),[](Item a,Item b){
            return a.batch->texture_id<b.batch->texture_id;
        });
        sgpplay::net::load_stage("GU sky");
        if(load_sky(s,sky))texture_bytes+=sky.pixels.size();
        sgpplay::net::load_stage("GU HUD");
        hud_init(s);
        sgpplay::net::load_stage("GU particles");
        particles_init(s);
        // All six cars may respawn together. Allow one list-local 16-bit
        // index per opaque corner plus the GU allocation command and padding.
        std::size_t recovery_bytes=0;
        for(const auto &m:cars)for(const auto &b:m.batches)
            if(b.mode==Blend::opaque)recovery_bytes+=2*b.count+16;
        if(batch_count*192+cars.size()*96+8192+recovery_bytes>=sizeof commands)
            throw std::runtime_error("GU scene exceeds command list");
        sgpplay::net::load_stage("GU textures");
        cache_textures();
        sceKernelDcacheWritebackAll();
        sceGuInit();
        initialized=true;
        sceGuStart(GU_DIRECT,commands);
        sceGuDrawBuffer(GU_PSM_8888,nullptr,stride);
        sceGuDispBuffer(W,H,reinterpret_cast<void*>(frame_bytes),stride);
        sceGuDepthBuffer(reinterpret_cast<void*>(2*frame_bytes),stride);
        sceGuOffset(2048-W/2,2048-H/2);
        sceGuViewport(2048,2048,W,H);
        sceGuDepthRange(65535,0);
        sceGuScissor(0,0,W,H);
        sceGuEnable(GU_SCISSOR_TEST);
        sceGuDepthFunc(GU_GEQUAL);
        sceGuEnable(GU_DEPTH_TEST);
        sceGuEnable(GU_CLIP_PLANES);
        sceGuDisable(GU_CULL_FACE);
        sceGuDisable(GU_LIGHTING);
        sceGuShadeModel(GU_SMOOTH);
        sceGuClearDepth(0);
        sceGuClearColor(0xff352a20);
        sceGuAlphaFunc(GU_GREATER,127,255);
        sceGuBlendFunc(GU_ADD,GU_SRC_ALPHA,GU_ONE_MINUS_SRC_ALPHA,0,0);
        sceGuTexScale(1,1);
        sceGuTexOffset(0,0);
        sceGuTexFilter(GU_LINEAR,GU_LINEAR);
        sceGuTexWrap(GU_REPEAT,GU_REPEAT);
        sceGuTexFunc(GU_TFX_MODULATE,GU_TCC_RGBA);
        const Matrix projection{{1.f/tan_x,0,0,0,0,1.f/tan_y,0,0,0,0,
              -(zfar+znear)/(zfar-znear),-1.f,0,0,-2.f*zfar*znear/(zfar-znear),0}};
        matrix(GU_PROJECTION,projection);
        sceGuFinish(); sceGuSync(0,0);
        sceDisplayWaitVblankStart();
        sceGuDisplay(1);
        std::snprintf(info,size,"SCENE track_parts=%u car_parts=%u vertices=%u batches=%u textures=%u missing=%u tex_bytes=%u sky=%u vram_bytes=%u vram_textures=%u",
          unsigned(track.size()),unsigned(cars.size()),vertices,batch_count,unsigned(textures.size()),missing,texture_bytes,sky.width,
          resident_bytes,resident_count);
    }
    static void bind(const Texture &t,const void *storage) {
        sceGuTexMode(t.format,0,0,t.swizzled);
        sceGuTexImage(0,t.width,t.height,t.width,storage);
    }
    void background() {
        if(!sky.width)return;
        sceGuDisable(GU_DEPTH_TEST);
        sceGuDepthMask(GU_TRUE);
        sceGuEnable(GU_TEXTURE_2D);
        bind(sky,sky_pixels);
        sceGuTexWrap(GU_REPEAT,GU_CLAMP);
        const float scale=.159154943f*sky.repeats;
        const float mid=(std::atan2(camera.z.x,camera.z.z)*scale+.5f+4.f)*sky.width;
        const float half=std::atan(camera.tan_x)*scale*sky.width;
        auto *v=static_cast<Vertex*>(sceGuGetMemory(2*sizeof(Vertex)));
        v[0]={mid-half,0,0xffffffff,0,0,0};
        v[1]={mid+half,float(sky.height),0xffffffff,W,H,0};
        sceGuDrawArray(GU_SPRITES,vertex_type|GU_TRANSFORM_2D,2,nullptr,v);
        sceGuTexWrap(GU_REPEAT,GU_REPEAT);
        sceGuEnable(GU_DEPTH_TEST);
        sceGuDepthMask(GU_FALSE);
    }
    void bind_material(const Batch &b) {
        if(current!=b.texture_id) {
            if(b.texture_id<0)sceGuDisable(GU_TEXTURE_2D);
            else {
                if(current<0)sceGuEnable(GU_TEXTURE_2D);
                bind(textures[b.texture_id],pixels[b.texture_id]);
            }
            current=b.texture_id;
        }
        const int state=(int(b.mode)<<2)|(b.blend?2:0)|(b.alpha_test?1:0);
        if (state!=material) { apply_material(b); material=state; }
        ++modes[unsigned(b.mode)];
        tested+=b.alpha_test && !b.blend;
    }
    void batch(const Item &item,Frame &f) {
        const auto &m=*item.mesh;
        const auto &b=*item.batch;
        const Vertex *src=m.vertices.data()+b.first;
        unsigned count=b.count;
        bool clip=m.clip;
        if(m.car<0 && b.radius<m.radius*.95f) {
            const V center{b.cx,b.cy,b.cz};
            if(!camera.sees_sphere(center,b.radius))return;
            if (clip && dot(camera.z,center-camera.eye)>b.radius*1.6f+camera.znear+4.f)
                clip=false;
        }
        if(clip) {
            const auto *raw=src;
            src=clip_cache.trim(item.clip_id,clipper,src,count);
            if(!count)return;
            if(src!=raw)sceKernelDcacheWritebackRange(src,count*sizeof(Vertex));
        }
        bind_material(b);
        sceGuDrawArray(GU_TRIANGLES,vertex_type,count,nullptr,src);
        (m.car<0 ? f.track_triangles : f.car_triangles)+=count/3;
        ++f.draws;
    }
    void recovery_part(const Mesh &m,Frame &f) {
        // 42B7B0 forces the alpha list, not a constant alpha of 16. The
        // cars' solid 20h/A0h faces use SRC_ALPHA + ONE there (433C20).
        // Retain original modes for already translucent lights and effects.
        auto forced=material_batch({},0,0,Blend::alpha_add);
        RecoveryView view(m.model,camera.eye.x,camera.eye.y,camera.eye.z);
        matrix(GU_MODEL,m.model);
        for(const auto &b:m.batches) {
            if(b.mode!=Blend::opaque) {
                batch({&m,&b},f);
                continue;
            }
            auto *indices=static_cast<std::uint16_t*>(sceGuGetMemory(b.count*sizeof(std::uint16_t)));
            const auto count=view.indices(m,b,indices);
            if(!count)continue;
            forced.texture_id=b.texture_id;
            bind_material(forced);
            sceGuDrawArray(GU_TRIANGLES,vertex_type|GU_INDEX_16BIT,count,indices,m.vertices.data()+b.first);
            f.car_triangles+=count/3;
            ++f.draws;
        }
    }
    void shadows(Session &s) {
        sceGuBlendFunc(GU_ADD,GU_SRC_ALPHA,GU_ONE_MINUS_SRC_ALPHA,0,0);
        // A feathered contact patch in the car's support plane. Do not cast
        // it in mid-air or add more collision queries to the simulation.
        auto &v=s.state().vehicles;
        const V rim[]={{.78f,0,1},{1,0,.68f},{1,0,-.68f},{.78f,0,-1},
                       {-.78f,0,-1},{-1,0,-.68f},{-1,0,.68f},{-.78f,0,1}};
        sceGuDisable(GU_TEXTURE_2D);
        sceGuDisable(GU_ALPHA_TEST);
        sceGuEnable(GU_BLEND);
        sceGuDepthMask(GU_TRUE);
        constexpr unsigned format=GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_3D;
        struct Point {unsigned color;float x,y,z;};
        for(unsigned slot=0;slot<6;++slot) {
            if(v.race[slot].active!=1)continue;
            if(slot && s.state().level.game_type==4)continue; // replay ghosts cast no shadow
            const auto &car=v.physics[slot];
            const V pos{car.position.x,car.position.y,car.position.z};
            if(!camera.sees_sphere(pos,750.f))continue;
            V normal{};
            float gap=ground.below(pos,normal);
            if(gap>=460.f)continue;
            const V center=pos-V{0,gap,0}+normal*6.f;
            const V side=unit(cross(normal,{car.basis_z.x,car.basis_z.y,car.basis_z.z}),{1,0,0});
            const V right=side*142.f,front=cross(side,normal)*211.f;
            const float fade=std::min(1.f,(460.f-gap)/330.f);
            const unsigned shade=(unsigned(164.f*fade)<<24)|0x00060504;
            auto *points=static_cast<Point*>(sceGuGetMemory(28*sizeof(Point)));
            points[0]={(unsigned(202.f*fade)<<24)|0x00060504,center.x,center.y,center.z};
            for(unsigned i=0;i<9;++i) {
                const V a=rim[i%8],dir=right*a.x+front*a.z;
                const V inner=center+dir*.68f,outer=center+dir;
                points[i+1]=points[10+2*i]={shade,inner.x,inner.y,inner.z};
                points[11+2*i]={0x00060504,outer.x,outer.y,outer.z};
            }
            sceGuDrawArray(GU_TRIANGLE_FAN,format,10,nullptr,points);
            sceGuDrawArray(GU_TRIANGLE_STRIP,format,18,nullptr,points+10);
        }
        sceGuDepthMask(GU_FALSE);
        sceGuDisable(GU_BLEND);
        current=-2; material=-1;
    }
    void render(Session &s,Frame &f) {
        glass_now=0;
        recovery_now=0;
        camera.follow(s);
        unsigned visible=0;
        for(unsigned slot=0;slot<6;++slot) {
            const auto &p=s.state().vehicles.physics[slot].position;
            if(slot==camera.lens.player || camera.sees_sphere({p.x,p.y,p.z},680.f))visible|=1u<<slot;
        }
        update_cars(s,cars,visible);
        camera.planes(clipper);
        for(auto &m:track) {
            m.visible=camera.sees(m);
            if(m.visible)++f.visible_parts;
        }
        sceGuStart(GU_DIRECT,commands);
        sceGuEnable(GU_DEPTH_TEST);
        sceGuDepthMask(GU_FALSE);
        sceGuDisable(GU_BLEND);
        sceGuDisable(GU_ALPHA_TEST);
        sceGuDisable(GU_CULL_FACE);
        sceGuEnable(GU_CLIP_PLANES);
        sceGuTexScale(1,1);
        sceGuTexOffset(0,0);
        sceGuTexFilter(GU_LINEAR,GU_LINEAR);
        sceGuTexWrap(GU_REPEAT,GU_REPEAT);
        sceGuTexFunc(GU_TFX_MODULATE,GU_TCC_RGBA);
        sceGuAlphaFunc(GU_GREATER,127,255);
        sceGuBlendFunc(GU_ADD,GU_SRC_ALPHA,GU_ONE_MINUS_SRC_ALPHA,0,0);
        matrix(GU_PROJECTION,camera.lens.projection);
        sceGuClear(GU_COLOR_BUFFER_BIT|GU_DEPTH_BUFFER_BIT);
        current=-2; material=-1;
        background();
        const Matrix identity{};
        matrix(GU_VIEW,camera.view);
        matrix(GU_MODEL,identity);
        for(const auto &item:opaque)if(item.mesh->visible)batch(item,f);
        shadows(s);
        for(auto &m:cars)if(m.visible) {
            if(camera.lens.hide_player && unsigned(m.car)==camera.lens.player)continue;
            if(!m.batches.empty())f.car_mask|=1u<<m.car;
            if(m.recovering)continue;
            bool bound=false;
            for(const auto &b:m.batches)if(!b.blend) {
                if(!bound) { matrix(GU_MODEL,m.model);bound=true; }
                batch({&m,&b},f);
            }
        }
        for(auto &m:cars)if(m.visible) {
            if(camera.lens.hide_player && unsigned(m.car)==camera.lens.player)continue;
            if(m.recovering) {
                recovery_now|=1u<<m.car;
                recovery_part(m,f);
                continue;
            }
            bool bound=false;
            for(const auto &b:m.batches)if(b.blend) {
                if(!bound) { matrix(GU_MODEL,m.model);bound=true; }
                batch({&m,&b},f);
            }
        }
        recovery_frames+=recovery_now!=0;
        matrix(GU_MODEL,identity);
        for(const auto &item:translucent)if(item.mesh->visible) {
            const auto before=f.draws;
            batch(item,f);
            if(f.draws!=before && (item.batch->texture.find("glass")!=std::string::npos ||
                                    item.batch->texture.find("window")!=std::string::npos))++glass_now;
        }
        glass+=glass_now;
        if(glass_now>glass_peak){glass_peak=glass_now;glass_tick=s.state().simulation_tick;}
        sceGuDepthMask(GU_FALSE);
        sceGuDisable(GU_ALPHA_TEST);
        sceGuDisable(GU_BLEND);
        particles_draw(s,camera.view);
        unsigned sprites=hud_draw(s);
        sgpplay::presentation(camera.lens.preset,camera.lens.mode,sprites);
        if(sgpplay::paused() || sgpplay::finished())sgpplay::draw_menu(s);
        f.list_bytes=sceGuFinish();
    }
};
std::unique_ptr<Renderer> renderer;
}
void init(char *info,unsigned size) {
    renderer=std::make_unique<Renderer>();
    renderer->start(gu_session(),info,size);
}
void submit(Frame &f) {
    auto &r=*renderer;
    const unsigned begin=sceKernelGetSystemTimeLow();
    r.render(gu_session(),f);
    const unsigned submitted=sceKernelGetSystemTimeLow();
    f.submit_us=submitted-begin;
}
void wait_for_ge(Frame &f) {
    const auto began=sceKernelGetSystemTimeLow();
    sceGuSync(GU_SYNC_FINISH,GU_SYNC_WAIT);
    f.sync_us=sceKernelGetSystemTimeLow()-began;
}
void flip(bool deferred) {
    if(deferred)guSwapBuffersBehaviour(PSP_DISPLAY_SETBUF_NEXTVSYNC);
    renderer->buffer=reinterpret_cast<unsigned>(sceGuSwapBuffers());
    if(deferred)guSwapBuffersBehaviour(PSP_DISPLAY_SETBUF_NEXTHSYNC);
}
bool showing_draw_buffer() {
    void *front=nullptr;
    int stride_out{},format{};
    if(sceDisplayGetFrameBuf(&front,&stride_out,&format,PSP_DISPLAY_SETBUF_NEXTHSYNC)<0 || !front)
        return false;
    const unsigned draw=reinterpret_cast<unsigned>(sceGeEdramGetAddr())+renderer->buffer;
    return (reinterpret_cast<unsigned>(front)&0x1fffffffU)==(draw&0x1fffffffU);
}
void draw(Frame &f) {
    submit(f);
    wait_for_ge(f);
    sceDisplayWaitVblankStart();
    flip(false);
}
void render_stats(char *text,unsigned size) {
    const auto &r=*renderer;
    std::snprintf(text,size,"MATERIALS opaque=%u cutout=%u alpha=%u add=%u alpha_add=%u multiply=%u glass=%u glass_now=%u glass_peak=%u glass_tick=%u recovery_now=%u recovery_frames=%u",
                  r.modes[0],r.tested,r.modes[1],r.modes[2],r.modes[3],r.modes[4],r.glass,r.glass_now,r.glass_peak,r.glass_tick,
                  r.recovery_now,r.recovery_frames);
}
void shutdown() {
    if(!renderer)return;
    sgpplay::release_menu();
    particles_shutdown();
    hud_shutdown();
    if(renderer->initialized) {
        sceGuDisplay(0);
        sceGuTerm();
    }
    renderer.reset();
}
} // namespace sgpgu
