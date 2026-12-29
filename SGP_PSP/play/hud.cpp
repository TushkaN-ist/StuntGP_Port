#include "hud.hpp"
#include "player.hpp"
#include "sgn/race_session.hpp"
#include "sgn/retail_audio_driver.hpp"
#include "sgn/retail_hud_layout_preparation.hpp"
#include "retail_race_hud_tables.hpp"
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
namespace atlas = sgn::retail::hud_source;
enum Sheet : unsigned { Dial, Bonus1, Bonus2, Gear, Go, One, Two, Three, LapRecord, Flare, SheetCount };
std::array<Texture,SheetCount> sheets;
constexpr const char *names[] = {"dial","bonus1","bonus2","gear","start0","start1","start2","start3","laprecord","flare2"};
// The countdown occupies 116x116 screen pixels. Build a single filtered
// mip at load time, leaving room for the original lap-record sheet without
// any file access or texture replacement during a race.
void countdown_sheet(Session &session,const std::string &key,Texture &out) {
    const auto src=sgn::decode_tm_words(session.assets().resource("graphics24\\"+key+".pc"));
    if(src.width!=256 || src.height!=256)throw sgn::FormatError("unexpected countdown size");
    out.width=out.height=128;
    out.format=GU_PSM_4444;
    out.swizzled=true;
    out.pixels.resize(128*128*2+15);
    out.offset=(-reinterpret_cast<std::uintptr_t>(out.pixels.data()))&15u;
    auto *dst=reinterpret_cast<std::uint16_t*>(out.pixels.data()+out.offset);
    // Swizzled 8x8 blocks. Average only covered texels for the straight
    // RGB channels and keep the coverage in the four-bit alpha channel.
    for(unsigned by=0;by<128;by+=8)for(unsigned bx=0;bx<128;bx+=8)
        for(unsigned y=by;y<by+8;++y)for(unsigned x=bx;x<bx+8;++x) {
            const auto *p=src.words.data()+y*512+x*2;
            unsigned n=0,r=0,g=0,b=0;
            for(unsigned k:{0u,1u,256u,257u})if(p[k]&0x8000u) {
                ++n;
                r+=(p[k]>>10)&31; g+=(p[k]>>5)&31; b+=p[k]&31;
            }
            if(!n) {*dst++=0; continue;}
            const auto channel=[n](unsigned v) { return (v*15+31*n/2)/(31*n); };
            *dst++=channel(r)|(channel(g)<<4)|(channel(b)<<8)|(((n*15+2)/4)<<12);
        }
}
struct AwardStats {
    unsigned frames{},numbers{},digits{},notices{},first{},points{},medal{},bonus{},final{},total{};
    unsigned stars{},stars_peak{},star_tick{},star_full{};
} awards;
struct Battery {
    float ratio{};
    bool low{},visible{};
    unsigned phase{},low_ticks{},first_on{},first_off{},first_warning{},warnings{};
} battery;
unsigned abgr(unsigned rgb) {
    return (rgb&0xff00u)|((rgb&255u)<<16)|((rgb>>16)&255u);
}
constexpr unsigned format = GU_TEXTURE_32BITF|GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_2D;

// Original 640x480 HUD. Anchor groups on their respective side of the
// widescreen viewport as in host_wide_race_anchors.hpp. Keep square pixels.
constexpr float scale = 272.f/480.f;
constexpr float left = 0, right = 480.f - 640.f*scale, middle = right*.5f;
struct XY { float x,y; };
constexpr XY needle_pivot{7.6f,56.f}; // 4495E0, shared quad descriptor words 14/15
struct Hud {
    RaceSessionState &s;
    unsigned slot;
    const VehicleState &car;
    const VehicleRaceState &race;
    const VehicleParameters &params;
    unsigned draws{}, count{}, available{};
    const Texture *bound{};
    Vertex *pending{};

    explicit Hud(RaceSessionState &state)
        : s(state),slot(s.controls.controllers[0].vehicle),car(s.vehicles.physics.at(slot)),
          race(s.vehicles.race[slot]),params(s.vehicles.parameters[slot]) {}

    XY anchor(unsigned n) const {
        const auto &p = s.hud_layout[0].elements[n];
        return {std::bit_cast<float>(p.word_1c),std::bit_cast<float>(p.word_20)};
    }
    void flush() {
        if (!count) return;
        sceGuDrawArray(GU_SPRITES,format,count,nullptr,pending);
        ++draws;
        pending+=count;
        available-=count;
        count=0;
    }
    void bind(unsigned id) {
        const Texture &t=sheets[id];
        if (bound==&t) return;
        flush();
        sceGuTexMode(t.format,0,0,t.swizzled);
        sceGuTexImage(0,t.width,t.height,t.width,t.pixels.data()+t.offset);
        bound=&t;
    }
    void sprite(unsigned id,float side,float x,float y,float w,float h,
                float u,float v,float uw,float vh,unsigned alpha=255,unsigned tint=0xffffffu) {
        const float x0=side+x*scale,y0=y*scale,x1=x0+w*scale,y1=y0+h*scale;
        if (!alpha || x0>=480 || y0>=272 || x1<=0 || y1<=0) return;
        bind(id);
        // Each pair occupies 48 bytes. Keep the remaining aligned list space
        // across atlas changes instead of reserving 16 sprites per material.
        if (count==available) flush();
        if (!available) {
            available=32;
            pending=static_cast<Vertex*>(sceGuGetMemory(sizeof(Vertex)*available));
        }
        const unsigned color=(alpha<<24)|tint;
        // Source rectangle path 432C00 insets both UV edges one 1024th.
        pending[count++]={u+.25f,v+.25f,color,x0,y0,0};
        pending[count++]={u+uw-.25f,v+vh-.25f,color,x1,y1,0};
    }
    void fan(const std::array<Vertex,4> &corners) {
        flush();
        auto *p=static_cast<Vertex*>(sceGuGetMemory(4*sizeof(Vertex)));
        for (const auto &v : corners)
            *p++={v.u,v.v,v.color,right+v.x*scale,v.y*scale,0};
        sceGuDrawArray(GU_TRIANGLE_FAN,format,4,nullptr,p-4);
        ++draws;
    }
    void position_and_gear(bool show_place) {
        // 4487D0 and 4485E0 use the same material and six-word atlas records.
        const auto draw_row=[&](const auto &table,unsigned index,float x,float y) {
            const auto *r=table.data()+index*6;
            sprite(Gear,left,x+r[2],y+r[3],r[4]*.8f,r[5]*.8f,r[0],r[1],r[4],r[5]);
        };
        auto p=anchor(5);
        const unsigned place=car.energy_exempt==1 ? race.finish_state : race.place;
        if (show_place && place<6) {
            draw_row(atlas::place,place,p.x,p.y);
            if (place<3) draw_row(atlas::place,place+9,p.x,p.y);
            else draw_row(atlas::place,8,p.x+44,p.y+10);
        }
        p=anchor(6);
        const unsigned gear=unsigned(std::clamp(car.gear,0,7));
        draw_row(atlas::gear,gear,p.x-.8f*atlas::gear[gear*6+4],p.y);
        draw_row(atlas::gear,8,p.x-8,p.y+8.8f);
    }
    void timer_digit(unsigned digit,unsigned column,unsigned variant,float x,float y) {
        const auto pos=std::bit_cast<std::int32_t>(atlas::positions[column]);
        const auto u=std::bit_cast<float>(atlas::timer[(column+variant)*5+4]);
        sprite(Dial,right,x+pos*.8f,y,10.4f,14.4f,u,digit*18.f,13,18);
    }
    void gloss(float x,float y) {
        sprite(Dial,right,x+2.4f,y+2.4f,58.4f,14.4f,131,168,73,18,128);
    }
    void timer(unsigned ticks,XY p,bool record) {
        if (record) p.y+=32;
        // 448E00 and 4490E0. The source clock counts 60 Hz simulation ticks.
        sprite(Dial,right,p.x,p.y,65.6f,21.6f,0,186,82,27);
        const unsigned sec=ticks/60;
        const unsigned d[]={ticks*10/6%10,ticks/6%10,sec%10,sec/10%6,sec/60%10};
        if (record || !car.energy_exempt)
            for (unsigned i=0;i<5;++i)
                timer_digit(d[i],i,0,p.x+50.4f,p.y+2.4f);
        gloss(p.x,p.y);
        if (record) sprite(Dial,right,p.x-48.8f,p.y,49.6f,28,83,187,62,35);
        else sprite(Dial,right,p.x-45.6f,p.y,46.4f,26.4f,146,188,58,33);
    }
    void times_and_laps(bool laps) {
        if (race.lap_timer==-1) return;
        timer(unsigned(race.lap_timer),anchor(2),false);
        if (s.records.lap_ticks!=0xffffffffu) timer(s.records.lap_ticks,anchor(3),true);
        if (!laps) return;
        // 44A5C0. Red digits for the current lap, white for lap count.
        auto p=anchor(4);
        p.y+=65;
        sprite(Bonus1,right,p.x-45.6f,p.y-.5f,46.4f,28,171,30,58,35);
        sprite(Bonus1,right,p.x,p.y,66.4f,21.6f,171,0,83,27);
        // The progression code enters lap_count+1 to signal the finish.
        const unsigned lap=unsigned(std::clamp(race.race_index,0,int(s.clock.lap_count)));
        for (unsigned i=0,div=1;i<2;++i,div*=10) {
            timer_digit(s.clock.lap_count/div%10,i,0,p.x+50.4f,p.y+2.4f);
            timer_digit(lap/div%10,i,2,p.x+12.4f,p.y+2.4f);
        }
        gloss(p.x,p.y);
    }
    void remaining() {
        // 44AAD0: the challenge uses large Bonus1 numerals and flashes
        // red on alternating half seconds during the last ten seconds.
        const auto ticks=s.clock.remaining_ticks;
        if (!ticks || ticks>5400) return;
        const auto p=anchor(5);
        const unsigned color=ticks<600 && ((ticks/30)&1) ? 0x0000ffu : 0x64ffffu;
        float x=p.x+s.hud_margins.x+float(std::min(5400u-ticks,128u))-160;
        const float y=p.y+s.hud_margins.y+4;
        bool leading=true;
        for (unsigned divisor=100;divisor;divisor/=10,x+=40) {
            const auto digit=(ticks/60/divisor)%10;
            if (!digit && leading && divisor!=1) continue;
            leading=false;
            const auto cell=[&](unsigned i){return std::bit_cast<float>(atlas::digits[digit*7+i]);};
            const float u=cell(1)*.25f,v=cell(2)*.25f;
            sprite(Bonus1,left,x,y,cell(5),cell(6),u,v,cell(3)*.25f-u,cell(4)*.25f-v,192,color);
        }
    }
    void gauge() {
        const auto p=anchor(0);
        if (right+p.x*scale>=480 || p.y*scale>=272) return;
        sprite(Dial,right,p.x,p.y,160,100,0,0,200,125);
        auto speed=unsigned(std::min(std::abs(car.speed)*atlas::scalar(0x46eb98),999.f));
        for (int i=2;i>=0;--i) {
            sprite(Dial,right,p.x+82.4f+i*16,p.y+52.8f,19.2f,24.8f,1+(speed%10)*25,224,24,31);
            if (!(speed/=10)) break;
        }
        if (battery.low) {
            if (battery.visible && !battery.first_on) battery.first_on=s.simulation_tick;
            if (!battery.visible && battery.phase<16 && !battery.first_off) battery.first_off=s.simulation_tick;
        }
        if (battery.visible) {
            // 4493E0 uses quad mode 0x20. The atlas supplies the mask,
            // with ALPHAREF 160 and opaque white vertices on visible ticks.
            flush();
            sceGuDisable(GU_BLEND);
            sceGuAlphaFunc(GU_GEQUAL,160,255);
            sceGuEnable(GU_ALPHA_TEST);
            const float x=p.x+44.8f,y=p.y+80.9f,w=battery.ratio*94.4f;
            fan({{{0,170,~0u,x,y,0},{w+14,170,~0u,x+w+14,y,0},
                  {w,185,~0u,x+w,y+14.4f,0},{0,185,~0u,x,y+14.4f,0}}});
            sceGuDisable(GU_ALPHA_TEST);
            sceGuAlphaFunc(GU_GREATER,127,255);
            sceGuEnable(GU_BLEND);
        }
        // 4495E0. Match the Vita rotation table and its non-central pivot.
        const float revs=params.rpm_max>0 ? car.rpm/params.rpm_max : 0;
        const auto m=vehicle_rotation(2,revs*220-130);
        auto point=[&](float x,float y,float u,float v) {
            x-=needle_pivot.x; y-=needle_pivot.y;
            return Vertex{u,v,~0u,p.x+76.4f+x*m[0]+y*m[4],p.y+49.6f+x*m[1]+y*m[5],0};
        };
        fan({point(7.12f,0,212,139),point(6.8f,0,212,139),
             point(18.8f,64.8f,228,220),point(.4f,64.8f,205,220)});
    }
    void score() {
        const auto p=anchor(1);
        sprite(Dial,middle,p.x-3.6f,p.y-2.4f,141.6f,45.6f,2,128,118,38);
        // The challenge snapshots its result on the time-up tick. The
        // remaining flight can still decay the continuous air-score rate.
        auto n=s.level.game_type==3 && !s.clock.remaining_ticks && s.score_block
            ? race.stunt_score : unsigned(std::clamp(car.score,0.f,9999999.f));
        for (unsigned i=0;i<7;++i) {
            sprite(Dial,middle,p.x+93.6f-i*15.6f,p.y,15.6f,21.6f,i ? 242 : 229,(n%10)*18,13,18);
            n/=10;
        }
        sprite(Dial,middle,p.x,p.y,109.2f,21.6f,5,131,91,18,128);
        sprite(Bonus1,middle,p.x+129.6f,p.y-1.6f,48,26.4f,96,219,60,33);
        // 448480 uses the previous gauge needle's pivot. The Vita quad
        // clipper (4251A0) shifts the origin before applying the 1.5x scale.
        constexpr float zoom=1.5f, size=8.8f*zoom;
        const float x=p.x+atlas::scalar(0x46e200)+(1-zoom)*needle_pivot.x;
        const float y=p.y+atlas::scalar(0x46eb00)+(1-zoom)*needle_pivot.y;
        for (unsigned i=0;i<awards.stars;++i) {
            const auto frame=s.ui.stars.phase[i]>>1;
            const float u=123.f+atlas::animation[8+frame];
            sprite(Dial,middle,x+atlas::star_x[i],y,size,size,u,145,11,11);
        }
    }
    // 401B00 and the rectangular path of 432E00. Keep the wide screen
    // centre anchor. The tick owns all position, alpha and scale changes.
    struct Rect { float u0,v0,u1,v1; };
    void plaque(unsigned sheet,XY pos,XY pivot,XY size,XY zoom,Rect uv,
                const VehicleMatrix *turn,unsigned alpha,unsigned tint) {
        pos.x+=pivot.x*(1-zoom.x);
        pos.y+=pivot.y*(1-zoom.y);
        size.x*=zoom.x;
        size.y*=zoom.y;
        if (!turn) {
            sprite(sheet,middle,pos.x,pos.y,size.x,size.y,
                   uv.u0,uv.v0,uv.u1-uv.u0,uv.v1-uv.v0,alpha,tint);
            return;
        }
        // The retail clip helper applies the scaled pivot to the origin
        // before rotating the corners. Both axes have the same scale.
        flush();
        bind(sheet);
        auto *v=static_cast<Vertex*>(sceGuGetMemory(4*sizeof(Vertex)));
        for(unsigned i=0;i<4;++i) {
            const bool r=i==1 || i==2, b=i>=2;
            const float dx=r?size.x:0,dy=b?size.y:0;
            const float x=pos.x+dx*(*turn)[0]+dy*(*turn)[4];
            const float y=pos.y+dx*(*turn)[1]+dy*(*turn)[5];
            v[i]={r?uv.u1-.25f:uv.u0+.25f,b?uv.v1-.25f:uv.v0+.25f,
                  (alpha<<24)|tint,middle+x*scale,y*scale,0};
        }
        sceGuDrawArray(GU_TRIANGLE_FAN,format,4,nullptr,v);
        ++draws;
    }
    void popups() {
        bool visible=false;
        for(auto it=s.score_popups.popups.rbegin();it!=s.score_popups.popups.rend();++it) {
            const auto &p=*it;
            if(p.active!=1 || p.age<=2 || p.vehicle!=slot || !p.presentation_x)continue;
            XY pos{p.position[0],p.position[1]},pivot{p.presentation_size[0],p.presentation_size[1]};
            XY zoom{p.presentation_scale[0],p.presentation_scale[1]};
            const XY size{p.dimensions[0],p.dimensions[1]};
            const auto alpha=std::min(p.presentation_x,255u);
            if(p.texture==2 && !p.enabled) {
                const auto &t=sheets[Flare];
                flush();
                sceGuBlendFunc(GU_ADD,GU_SRC_ALPHA,GU_FIX,0,0xffffff);
                plaque(Flare,pos,pivot,size,zoom,{0,0,float(t.width),float(t.height)},nullptr,alpha,0xffffff);
                flush();
                sceGuBlendFunc(GU_ADD,GU_SRC_ALPHA,GU_ONE_MINUS_SRC_ALPHA,0,0);
                continue;
            }
            if(p.texture!=13)continue;
            const float angle=std::bit_cast<float>(p.presentation_y);
            VehicleMatrix rotation;
            const VehicleMatrix *turn=nullptr;
            if((p.presentation_flags&1) && angle!=0) {
                rotation=vehicle_rotation(2,angle);
                turn=&rotation;
            }
            const auto &r=p.texture_rect;
            Rect uv{r[0]*.25f,r[1]*.25f,r[2]*.25f,r[3]*.25f};
            const unsigned tint=abgr(p.reserved_f4[0]);
            plaque(Bonus2,pos,pivot,size,zoom,uv,turn,alpha,tint);
            if(p.category<=2) {
                pivot.x=0;
                pos.x+=size.x-2.f;
                std::swap(uv.u0,uv.u1);
                plaque(Bonus2,pos,pivot,size,zoom,uv,turn,alpha,tint);
            }
            if(p.enabled!=1)continue;
            unsigned n=0;
            while(n<p.text.size() && p.text[n]>='0' && p.text[n]<='9')++n;
            if(!n)continue;
            zoom.x*=.75f;zoom.y*=.75f;
            float cx=pos.x+pivot.x+(12.f-17.f*n)*zoom.x;
            const float cy=pos.y+pivot.y+8.f*zoom.y;
            for(unsigned i=0;i<n;++i,cx+=34.f*zoom.x) {
                const auto *cell=atlas::digits.data()+7*(p.text[i]-'0');
                const auto f=[&](unsigned j){return std::bit_cast<float>(cell[j]);};
                const XY half{f(5)*.5f,f(6)*.5f};
                plaque(Bonus1,{cx-half.x,cy-half.y},half,{f(5),f(6)},zoom,
                       {f(1)*.25f,f(2)*.25f,f(3)*.25f,f(4)*.25f},turn,alpha,0xffffff);
            }
            visible=true;
            ++awards.numbers;
            awards.digits+=n;
            if(p.age>=27 && p.age<=42 && p.points) {
                if(s.level.game_type==3 && !s.clock.remaining_ticks) {
                    if(!awards.final && p.category==5 && p.points==race.stunt_score) {
                        awards.final=s.simulation_tick;awards.total=p.points;
                    }
                } else {
                    if(!awards.first) {awards.first=s.simulation_tick;awards.points=p.points;}
                    if(!awards.medal && p.category>=3) {awards.medal=s.simulation_tick;awards.bonus=p.points;}
                }
            }
        }
        awards.frames+=visible;
    }
    void notice() {
        if(s.frame_pause || sgpplay::paused())return;
        const int limit=int(s.hud_margins.y)+40;
        for(const auto &n:s.controls.controllers[0].notices) {
            if(n.remaining<=0 || n.remaining>=n.initial)continue;
            const int offset=std::min({n.remaining,n.initial-n.remaining,limit});
            const auto rgb=n.remaining%60>30?0xff4040u:0xffff00u;
            // Text in this bank is NUL-terminated by post_notice.
            sgpplay::draw_notice(n.text.data(),272.f-offset*scale,0xff000000|abgr(rgb));
            ++awards.notices;
            ++draws;
            break;
        }
    }
    void progress() {
        // 44A800. Position opponents relative to the controlled vehicle.
        const float y=anchor(1).y+8;
        sprite(Dial,left,19,y+3,224,4,196,179,4,4);
        sprite(Dial,left,16,y,224,4,16,170,100,10);
        for (auto n=s.ranking.count;n>0;--n) {
            const auto id=s.ranking.slots.at(n-1);
            if (!id || *id>=6) continue;
            const auto i=*id;
            const auto &v=s.vehicles.physics[i];
            const unsigned skin=s.cars[i].settings.livery;
            if (skin>=8 || (v.energy_exempt && i!=slot) ||
                (v.energy_capacity*s.vehicles.parameters[i].turbo_energy_threshold>v.energy &&
                 s.vehicles.tick[i].low_energy_phase%15>=7)) continue;
            const auto delta=std::clamp(s.vehicles.race[i].progress-race.progress,-100.f,100.f);
            const float u=std::bit_cast<float>(atlas::icons[skin*4])*.25f;
            const bool own=i==slot;
            sprite(Gear,left,122+delta*1.12f,y-(own?5:3),own?16:12,own?15:11,u,160,16,15,192);
        }
    }
    void messages() {
        if (s.frame_pause) return;
        const auto selected=s.source_overlay_selection_61b634;
        const bool active=s.hud_countdown[0].active!=0;
        if (active && (s.clock.game_mode==2 || s.clock.game_mode==4) && race.event7678>=30) {
            // 449850 draws the arrow before switching to the warning font.
            const unsigned distance=std::abs(int(race.event7678%60)-30);
            const unsigned alpha=distance*510/60;
            sprite(Bonus2,middle,270.4f,172,99.2f,67.2f,131,4,124,84,alpha);
            flush();
            const auto text=s.game_text.required(GameTextId::wrong_way);
            // Text submissions use a top edge, draw_notice takes the centre.
            const float top=172.f+atlas::scalar(0x46e46c);
            sgpplay::draw_notice(text.data(),top*scale+9.f,alpha<127 ? 0xff4040ffu : 0xff00ffffu);
            bound=nullptr;
            ++draws;
        }
        if (active && race.notice_active==1 && selected==20 && race.notice_ticks<=120) {
            // 4499A0 slides the two original panels in opposite directions.
            const unsigned t=race.notice_ticks;
            const unsigned alpha=std::min({t,30u,120u-t})*224/30;
            const float m=t*atlas::scalar(0x46eb6c);
            sprite(LapRecord,middle,m-atlas::scalar(0x46eb68),73.6f,132,76.8f,0,0,165,96,alpha);
            sprite(LapRecord,middle,atlas::scalar(0x46eb64)-m,150.4f,166.4f,51.2f,0,97,208,64,alpha);
        }
        const auto ticks=race.start_countdown;
        if (!ticks || ticks>=240) return;
        if (selected<16 || selected>19) return;
        unsigned alpha=192;
        if ((ticks<31 || ticks>119) && ticks%60<30) alpha=(ticks%60)*192/30;
        sprite(Go+selected-16,middle,217.6f,73.6f,204.8f,204.8f,0,0,128,128,alpha);
    }
    unsigned draw() {
        // Let the race HUD slide out under lifecycle control. Once the podium
        // or results take over, leave the corners free for their own tabs.
        if(sgpplay::finished()) {
            const auto &finish=s.vehicles.startup[slot].fields_768c;
            if(s.level.game_type!=2 || finish[6] || finish[11])return 0;
        }
        // The driver already updates HUD lifetimes every simulation tick.
        // Drawing must not advance notices, clocks or gameplay a second time.
        unsigned selected=0;
        RaceHudView view{s.controls,s.hud_countdown,s.hud_layout,selected,s.hud_margins};
        prepare_hud_layout_447d80(view);
        apply_hud_displacement_44ac90(view,s.vehicles.physics);
        sceGuDisable(GU_DEPTH_TEST);
        sceGuDepthMask(GU_TRUE);
        sceGuDisable(GU_ALPHA_TEST);
        sceGuEnable(GU_TEXTURE_2D);
        sceGuTexFunc(GU_TFX_MODULATE,GU_TCC_RGBA);
        sceGuTexWrap(GU_CLAMP,GU_CLAMP);
        sceGuTexFilter(GU_LINEAR,GU_LINEAR);
        sceGuEnable(GU_BLEND);
        sceGuBlendFunc(GU_ADD,GU_SRC_ALPHA,GU_ONE_MINUS_SRC_ALPHA,0,0);
        if (s.hud_countdown[0].active) {
            // Same finite HUD elements as the 44AE40 mode dispatch.
            const bool challenge=s.level.game_type==3,trial=s.level.game_type==4;
            position_and_gear(!trial && !challenge);
            if (challenge) remaining();
            else times_and_laps(!trial);
            gauge();
            if (!trial) score();
            if (!trial && !challenge) progress();
        }
        messages();
        popups();
        flush();
        notice();
        sceGuTexWrap(GU_REPEAT,GU_REPEAT);
        sceGuDisable(GU_BLEND);
        sceGuEnable(GU_DEPTH_TEST);
        sceGuDepthMask(GU_FALSE);
        return draws;
    }
};
} // namespace

void hud_init(Session &session) {
    awards={};
    battery={};
    sgpplay::init_race_overlay(session);
    for (unsigned i=0;i<SheetCount;++i) {
        auto &t=sheets[i];
        if (t.width) continue;
        const auto key=std::string(i==Flare?"misc\\":"overlays\\")+names[i];
        if (i>=Go && i<=Three) countdown_sheet(session,key,t);
        else if (!load_texture(session,key,t) || (i!=Flare && (t.width!=256 || t.height!=256)))
            throw sgn::FormatError("missing HUD sheet "+key);
        sceKernelDcacheWritebackRange(t.pixels.data(),t.pixels.size());
    }
}
void hud_tick(Session &session) {
    auto &s=session.state();
    if (!s.hud_countdown[0].active) return;
    const unsigned slot=s.controls.controllers[0].vehicle;
    const auto &car=s.vehicles.physics.at(slot);
    // Vita stars_448480 retains each slot's phase after a chain expires.
    // Advance on 60 Hz HUD ticks so drawing fewer frames cannot slow it.
    awards.stars=s.level.game_type==4 ? 0u : std::min(car.stunt.displayed_chain_count,10u);
    for (unsigned i=0;i<awards.stars;++i) {
        auto &phase=s.ui.stars.phase[i];
        if (phase<8) ++phase;
    }
    if (awards.stars) {
        awards.stars_peak=std::max(awards.stars_peak,awards.stars);
        if (!awards.star_tick) awards.star_tick=s.simulation_tick;
        if (!awards.star_full && s.ui.stars.phase[0]==8) awards.star_full=s.simulation_tick;
    }
    // Vita energy_4493e0 owns a separate countdown in the last HUD element.
    // VehicleTickState::low_energy_phase only drives the small progress icon.
    auto &phase=s.hud_layout[0].elements[17].word_1c;
    battery.ratio=0;
    battery.low=battery.visible=false;
    if (!(car.energy>0) || !(car.energy_capacity>0)) return;
    const float ratio=car.energy/car.energy_capacity;
    const float threshold=s.vehicles.parameters[slot].turbo_energy_threshold;
    battery.ratio=std::min(ratio,1.f);
    // Vita compares before rounding the ratio to float. Only a rounded
    // tie needs a wider comparison. The product of two floats is exact.
    battery.low=ratio<threshold ||
        (ratio==threshold && car.energy<double(car.energy_capacity)*threshold);
    if (!battery.low) {
        battery.visible=true;
        return;
    }
    ++battery.low_ticks;
    if (std::bit_cast<std::int32_t>(--phase)<=0) {
        phase=std::max(24u,unsigned(double(ratio)*200));
        battery.phase=phase;
        return; // the reload tick itself has no fill
    }
    battery.phase=phase;
    battery.visible=car.energy_exempt || phase>=16;
    if (!battery.visible && phase==1 && !s.frame_pause && !sgpplay::paused()) {
        const unsigned volume=unsigned((double(threshold)-ratio)*256+32);
        auto audio=session.audio_view();
        audio_start(audio,22,0,0,volume,0,1,nullptr);
        if (!battery.first_warning) battery.first_warning=s.simulation_tick;
        ++battery.warnings;
    }
}
unsigned hud_draw(Session &session) { return Hud(session.state()).draw(); }
void hud_report(char *out,unsigned size) {
    std::snprintf(out,size,
        "AWARDS frames=%u numbers=%u digits=%u notices=%u first=%u points=%u medal=%u bonus=%u final=%u total=%u "
        "stars=%u stars_peak=%u star_tick=%u star_full=%u "
        "battery_low=%u battery_on=%u battery_off=%u battery_warn=%u battery_beeps=%u battery_phase=%u battery_pct=%u",
        awards.frames,awards.numbers,awards.digits,awards.notices,awards.first,awards.points,
        awards.medal,awards.bonus,awards.final,awards.total,
        awards.stars,awards.stars_peak,awards.star_tick,awards.star_full,battery.low_ticks,battery.first_on,battery.first_off,
        battery.first_warning,battery.warnings,battery.phase,unsigned(battery.ratio*10000+.5f));
}
void hud_shutdown() { sheets={}; }
} // namespace sgpgu
