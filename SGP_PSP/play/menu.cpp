#include "player.hpp"
#include "gui.hpp"
#include "sgn/race_session.hpp"
#include "retail_race_hud_tables.hpp"
#include <algorithm>
#include <bit>
#include <cstdio>
#include <memory>

namespace sgpplay {
namespace {
using gui::white;
using sgn::retail::GameTextId;
using sgn::retail::RaceSessionState;
// Same 640x480 HUD transform as the race. Only the two flag tabs follow
// the outer screen edges in the Vita widescreen layout.
constexpr float unit=272.f/480.f, middle=240.f-320.f*unit;
constexpr unsigned yellow=0xff00ffff, dim=0xff004040;
unsigned avg_fps{},game_speed{},sim_us{},draw_us{};

struct Overlay : gui::Canvas {
    gui::Image pause_box,finish;
    unsigned last_pause=~0u,pause_frames{},finish_frames{};
    bool podium_loaded{};

    explicit Overlay(sgpgu::Session &session) {
        const auto &assets=session.assets();
        font.load(assets);
        pause_box.load(assets,"overlays\\boxback");
        // The WAD typeface uses rows 0..319 of its 512x512 atlas. The
        // remaining rows fit the result strips and all six position marks.
        // No second Gear texture, car previews or menu skins stay resident.
        auto pack=[&](const char *name,bool gear) {
            gui::Image sheet;
            sheet.load(assets,name);
            if(sheet.w!=256 || sheet.h!=256 || font.atlas.w!=512 || font.atlas.h!=512)
                throw sgn::FormatError("unexpected race overlay dimensions");
            auto *dst=font.atlas.pixels()+321*512+(gear?0:256);
            for(unsigned y=0;y<(gear?172u:144u);++y)
                std::copy_n(sheet.pixels()+y*256,256,dst+y*512);
            // Gear rows 88..171 hold the ordinal suffixes at x >= 155.
            // Use their left half for the 4, 5 and 6 digits from row 185.
            if(gear)for(unsigned y=0;y<70;++y)
                std::copy_n(sheet.pixels()+(185+y)*256,128,dst+(90+y)*512);
        };
        pack("overlays\\boxback2",false);
        if(session.state().level.game_type==2)pack("overlays\\gear",true);
        else finish.load(assets,"overlays\\finish");
        font.atlas.publish();
    }

    float width(const char *s,float height) const {
        float w=0;
        for(;*s;++s)w+=advance(*s);
        return w*height/32.f;
    }
    void pause_page(const RaceSessionState &s) {
        if(last_pause!=s.simulation_tick) {
            last_pause=s.simulation_tick;
            pause_frames=0;
        }
        // 4473F0: BoxBack already contains the PAUSE artwork. The 446C20
        // selected row cycles four steps each frame in the red channel.
        image(pause_box,middle+192*unit,120*unit,256*unit,240*unit,white,.25f,.25f,255.5f,255.5f);
        text(240,96*unit,s.game_text.required(GameTextId::player_1_paused).data(),32*unit,yellow);
        const unsigned phase=(pause_frames++*4)%255;
        const unsigned pulse=0xff000000u|((phase<127?127-phase:phase-127)*2);
        const GameTextId labels[]={GameTextId::pause_continue,GameTextId::pause_restart,
            s.level.game_type==2?GameTextId::pause_exitrace:GameTextId::pause_retire};
        constexpr float left=middle+204*unit,right=middle+436*unit;
        constexpr const char *keys[]={"O / START","TRIANGLE","SELECT"};
        for(unsigned i=0;i<3;++i) {
            const auto *label=s.game_text.required(labels[i]).data();
            constexpr float size=20*unit;
            const float y=(179+20*i)*unit;
            text(left+width(label,size)*.5f,y,label,size,i==pause_choice()?pulse:white);
            if(avg_fps)text(right-width(keys[i],18*unit)*.5f,y,keys[i],18*unit,white);
        }
        // Show shortcuts until timing data is available.
        auto row=[&](unsigned i,const char *label,const char *value) {
            const float y=(259+20*i)*unit;
            constexpr float size=18*unit;
            text(left+width(label,size)*.5f,y,label,size,white);
            text(right-width(value,size)*.5f,y,value,size,yellow);
        };
        if(avg_fps) {
            char stat[32];
            std::snprintf(stat,sizeof stat,"%u FPS",avg_fps);
            row(0,"FRAME RATE",stat);
            std::snprintf(stat,sizeof stat,"%u%%",game_speed);
            row(1,"SPEED",stat);
            std::snprintf(stat,sizeof stat,"%u.%02u MS",sim_us/1000,sim_us/10%100);
            row(2,"SIM",stat);
            std::snprintf(stat,sizeof stat,"%u.%02u MS",draw_us/1000,draw_us/10%100);
            row(3,"DRAW",stat);
        } else {
            row(0,"CONFIRM","X");
            row(1,"RESUME","O / START");
            row(2,"RESTART","TRIANGLE");
            row(3,"EXIT","SELECT");
        }
    }

    enum Strip { name_box,prompt_box,left_tab,right_tab };
    // 4476C0: fixed end caps with stretchable centres. The right flag
    // uses the same WAD pixels as the left one with descending U.
    void box(Strip kind,float x,float y,float inside,float h) {
        constexpr float uv[][6]={
            {110,143,  0, 18, 91,109}, {110,143,109,127,200,218},
            {  0, 63,  0, 18,237,255}, {  0, 63,255,237, 18,  0}
        };
        const auto *r=uv[kind];
        const float edge=18*unit;
        if(x>=480 || x+inside+2*edge<=0)return;
        if(bound!=&font.atlas) {
            bound=&font.atlas;
            sceGuEnable(GU_TEXTURE_2D);
            sceGuTexMode(GU_PSM_4444,0,0,0);
            sceGuTexImage(0,bound->w,bound->h,bound->w,bound->pixels());
        }
        auto *v=static_cast<gui::Point*>(sceGuGetMemory(6*sizeof(gui::Point)));
        const float inset=kind==right_tab?-.25f:.25f;
        for(unsigned i=0;i<3;++i) {
            v[2*i]={256+r[2+i]+inset,321+r[0]+.25f,white,x,y,0};
            x+=i==1?inside:edge;
            v[2*i+1]={256+r[3+i]-inset,321+r[1]-.25f,white,x,y+h,0};
        }
        sceGuDrawArray(GU_SPRITES,GU_TEXTURE_32BITF|GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_2D,6,nullptr,v);
    }
    void position(unsigned place,float x,float y) {
        // Same 4487D0 marks and suffix offsets as the live HUD.
        auto mark=[&](unsigned id,float dx,float dy) {
            const auto *r=sgn::retail::hud_source::place.data()+id*6;
            const float v=r[1]==185?90.f:float(r[1]);
            image(font.atlas,x+(dx+r[2])*unit,y+(dy+r[3])*unit,r[4]*.8f*unit,r[5]*.8f*unit,
                  white,r[0]+.25f,321+v+.25f,r[4]-.5f,r[5]-.5f);
        };
        mark(place,0,0);
        if(place<3)mark(place+9,0,0);
        else mark(8,44,10);
    }
    void headings(const RaceSessionState &s,GameTextId category,float offset,float left=0) {
        constexpr float h=25.6f*unit;
        const auto *heading=s.game_text.required(GameTextId::race_results).data();
        const float w=width(heading,h);
        box(left_tab,left-21.2f*unit,13.6f*unit,w+16*unit,51.2f*unit);
        text(left+12.8f*unit+w*.5f,38.4f*unit,heading,h,yellow);
        const auto *title=s.game_text.required(category).data();
        const float tw=width(title,h),right=480-16*unit+offset;
        box(right_tab,right-tw-18*unit,20*unit,tw,51.2f*unit);
        text(right-tw*.5f,44.8f*unit,title,h,yellow);
    }
    static void clock(char (&value)[32],unsigned ms) {
        std::snprintf(value,sizeof value,"%u:%02u:%02u",ms/60000,ms/1000%60,ms/10%100);
    }
    void field(float x,float y,const char *str,unsigned color,float size) {
        box(name_box,x-(size*.5f+18*unit),y-4*unit,size,35.2f*unit);
        text(x,y+12.8f*unit,str,25.6f*unit,color,size+15*unit);
    }
    void standings(const RaceSessionState &s) {
        // 444390 owns timing, row identities, formatted values and motion.
        // 447FA0 uses the prompt's factor for the left heading as well.
        const auto slot=s.controls.controllers[0].vehicle;
        const auto &f=s.vehicles.startup[slot].fields_768c;
        const auto &hud=s.hud_layout[0];
        const auto motion=[&](unsigned element) {
            return std::min(100.f,hud.value[element-1]+hud.value[7])*.01f;
        };
        const unsigned page=f[17];
        const float offset=230*unit*motion(10);
        constexpr GameTextId titles[]={GameTextId::race_racetimes,GameTextId::race_fastestlaptimes,GameTextId::race_aeromiles};
        for(unsigned i=0;i<s.normal_finish.visible_rows;++i) {
            const auto row=s.normal_finish.result_rows[i];
            if(!row)continue;
            const auto *name=s.cars[*row].name.data();
            const auto &layout=hud.elements[12+i];
            const auto fraction=motion(12+i);
            // Same Hor+ extension as Vita, mirrored for the value column.
            const float slide=(layout.word_14*unit+middle)*fraction;
            const float x=middle+layout.x*unit+slide,y=(layout.y+51.2f*i)*unit;
            const unsigned color=*row==slot && f[8]>30 && !fraction ? dim:yellow;
            position(i,x-76.8f*unit,y-19.2f*unit);
            const float w=width(name,25.6f*unit);
            field(x+w*.5f,y,name,color,w);
            const float at=middle+521.6f*unit-slide+(f[16]?offset*(5.5f+i*.5f):0.f);
            if(at>-40 && at<520)field(at,y,name+16*(1+page),color,(page==2?89.6f:70.4f)*unit);
        }
        headings(s,titles[page],offset,-288*unit*motion(11));
        const auto prompt=s.game_text.required(s.clock.phase==2 ? GameTextId::please_wait : GameTextId::press_start).data();
        const float y=(440+128*motion(11))*unit;
        const float w=width(prompt,16*unit);
        box(prompt_box,240-w*.5f-18*unit,y-5*unit,w,26.4f*unit);
        text(240,y+8*unit,prompt,16*unit,f[8]>30 && !motion(11)?dim:yellow);
    }
    void solo(const RaceSessionState &s,const Result &result) {
        const bool stunt=s.level.game_type==3;
        headings(s,stunt?GameTextId::race_aeromiles:GameTextId::race_fastestlaptimes,0);
        image(finish,middle+217.6f*unit,73.6f*unit,204.8f*unit,204.8f*unit);
        char number[32];
        if(stunt)std::snprintf(number,sizeof number,"%u",result.score);
        else clock(number,result.lap_ms);
        field(240,291*unit,number,yellow,110*unit);
        if(stunt) {
            clock(number,result.time_ms);
            field(240,344*unit,number,white,110*unit);
        }
    }
    void results(sgpgu::Session &session) {
        const auto &s=session.state();
        // 4428A0 applies the track fade underneath the podium and rows.
        const auto &fade=s.overlays[0];
        if(fade.active && fade.initial_value)
            rect(0,0,480,272,std::min(255u,fade.initial_value*265u/100u)<<24);
        if(s.level.game_type==2) {
            const auto &f=s.vehicles.startup[s.controls.controllers[0].vehicle].fields_768c;
            if(f[6] && f[10]<=120) standings(s);
            else if(f[11] && s.source_overlay_selection_61b634>=21 && s.source_overlay_selection_61b634<=23) {
                // 449D70 displays one of the three original award sheets.
                // Pausing is disabled after the line, so reuse its 256² page.
                if(!podium_loaded) {
                    pause_box.load(session.assets(),"overlays\\result"+std::to_string(s.source_overlay_selection_61b634-20));
                    podium_loaded=true;
                }
                const unsigned ticks=std::min(240u,f[12]);
                const unsigned alpha=std::min({ticks,240u-ticks,60u})*255/60;
                const float y=(86.4f-std::bit_cast<float>(f[13]))*unit;
                image(pause_box,middle+166.4f*unit,y,307.2f*unit,307.2f*unit,0xffffff|(alpha<<24));
            }
            return;
        }
        solo(s,race_result());
        if(s.level.game_type==3)return;
        constexpr auto prompt="X / O / START    CONTINUE";
        const float w=width(prompt,17*unit);
        box(prompt_box,240-w*.5f-18*unit,435*unit,w,26.4f*unit);
        text(240,448*unit,prompt,17*unit,finish_frames%60<30?white:yellow);
        ++finish_frames;
    }
    void paint(sgpgu::Session &session) {
        bound=nullptr;
        sceGuDisable(GU_DEPTH_TEST);
        sceGuDepthMask(GU_TRUE);
        sceGuDisable(GU_ALPHA_TEST);
        sceGuDisable(GU_CULL_FACE);
        sceGuEnable(GU_BLEND);
        sceGuBlendFunc(GU_ADD,GU_SRC_ALPHA,GU_ONE_MINUS_SRC_ALPHA,0,0);
        sceGuDisable(GU_TEXTURE_2D);
        sceGuTexFunc(GU_TFX_MODULATE,GU_TCC_RGBA);
        sceGuTexFilter(GU_LINEAR,GU_LINEAR);
        sceGuTexWrap(GU_CLAMP,GU_CLAMP);
        if(finished())results(session);
        else pause_page(session.state());
    }
};
std::unique_ptr<Overlay> panel;
}
void init_race_overlay(sgpgu::Session &session) {
    panel=std::make_unique<Overlay>(session);
}
void draw_notice(const char *text,float y,unsigned color) {
    panel->bound=nullptr;
    panel->text(240,y,text,18,color,380);
}
void draw_menu(sgpgu::Session &session) {
    if(!panel)init_race_overlay(session);
    panel->paint(session);
}
void pause_speed(unsigned fps,unsigned speed,unsigned sim,unsigned draw) {
    avg_fps=fps;game_speed=speed;sim_us=sim;draw_us=draw;
}
void release_menu() {panel.reset();avg_fps=game_speed=0;}
} // namespace sgpplay
