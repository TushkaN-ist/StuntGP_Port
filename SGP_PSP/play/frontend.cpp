// PSP frontend. The session, the vehicle catalogue and the save
// slots all use retail IDs, while the car / track cursors use Vita sort order.
#include "frontend.hpp"
#include "network.hpp"
#include "catalog.hpp"
#include "choices.hpp"
#include "effects.hpp"
#include "music.hpp"
#include "progress.hpp"
#include "gui.hpp"
#include "workshop.hpp"
#include "../gu/renderer.hpp"
#include "sgn/platform_audio.hpp"
#include <pspdisplay.h>
#include <pspctrl.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <memory>

namespace sgpplay {
namespace {
using gui::white;
using gui::gold;
using gui::Image;
constexpr int W=480,H=272,stride=512,frame_bytes=stride*H*4;
constexpr unsigned ice=0xffffd6a5, mint=0xff8aff86, coral=0xff7c91ff;
constexpr unsigned navy=0xff722f13, dim=0xffffc8c8;
constexpr unsigned okay=PSP_CTRL_CROSS|PSP_CTRL_START;
alignas(64) unsigned list[48*1024];
constexpr unsigned distances[]{3,5,9};
enum class Page {
    boot,title,network,lobby,net_result,modes,options,name,controls,collection,records,slots,sponsor,
    vehicle,track,stunt,series,branch,garage,standings,results,unlocks,launch
};
constexpr Mode modes[]{Mode::arcade,Mode::exhibition,Mode::time_trial,Mode::stunt,Mode::championship};
constexpr const char *titles[]{"ARCADE","EXHIBITION","TIME TRIAL","STUNT CHALLENGE","CHAMPIONSHIP"};
// Indices into four 2-by-2 icon sheets, in the WAD's native order.
constexpr unsigned symbols[]{0,8,3,12,11};
constexpr const char *companies[]{"TGR","R-LINE","ITEX","CALTEX","TITAN","MYSUKO"};
constexpr const char *brands[]{"tgr","rline","itex","caltex","titan","mysuko"};
constexpr const char *difficulty[]{"Easy","Medium","Hard"};
constexpr const char *audio[]{"OFF","EFFECTS","MUSIC + EFFECTS"};
template<class ...Args> std::string fmt(const char *format,Args... args) {
    char text[96];
    std::snprintf(text,sizeof text,format,args...);
    return text;
}
std::string time_string(unsigned ms) {
    return ms?fmt("%u:%02u.%02u",ms/60000,ms/1000%60,ms/10%100):"--:--.--";
}
unsigned cycle(unsigned value,int delta,unsigned count) {
    return (int(value)+delta+int(count))%int(count);
}
unsigned car_index(unsigned id) {
    for(unsigned n=0;n<cars.size();++n) if(cars[n].model==id)return n;
    // Car21 aliases Sky Hawk in the original Stunt Bowl.
    for(unsigned n=0;n<cars.size();++n) if(cars[n].model==4)return n;
    return 0;
}
unsigned track_index(unsigned id) {
    for(unsigned n=0;n<tracks.size();++n) if(tracks[n].id==id)return n;
    return 0;
}
unsigned mode_index() {
    for(unsigned i=0;i<std::size(modes);++i) if(modes[i]==mode())return i;
    return 1;
}
bool career() {return mode()==Mode::championship;}
bool tour() {return career() || mode()==Mode::arcade;}
const char *track_name(unsigned id) {return id==25?"STUNT BOWL":tracks[track_index(id)].name;}

struct Menu : gui::Canvas {
    sgn::AssetStore assets{"ms0:/PSP/GAME/SGPPLAY/retail"};
    sgn::WindowsAudioDevice sound{.36f};
    sgn::retail::AudioDriverState samples{};
    Image tile,backdrop,crimson,inner,info,frame,stats_sheet,sponsor_tile,record_tile,prize_tile;
    Workshop workshop;
    std::array<Image,4> title,logo,icons;
    std::array<Image,3> boxes;
    VehicleChoices vehicles;
    TrackChoices circuits,collection,record_tracks;
    std::array<Image,6> sponsors;
    std::array<Image,2> preview,mini,letters;
    Image trophy,adjust;
    Page page{Page::title};
    unsigned car{},track{},tick{},age{},buffer{},held{},hold_ticks{},last_song{};
    unsigned row{},part_level{},tab{},earned{},earned_count{};
    std::array<unsigned,44> prizes{}; // bit 7 denotes a track
    bool initialized{},started{},trading{},exit{},after_race{},dirty{};
    const char *notice{};
    unsigned notice_time{};
    char initials[4]{};
    float dx{},dy{},scroll_x{},scroll_y{},opening{};
    std::array<float,12> row_slide{};
    float bars[3]{},slide{1.f},phase{};
    // The WAD stores RGB strips, their inverted masks and a shadow strip
    // vertically. Preserve each end cap when stretching the centre.
    static void mask(Image &atlas,unsigned height,unsigned variants=1) {
        if(atlas.w!=256 || atlas.h!=256)throw sgn::FormatError("frontend strip size");
        auto *p=atlas.pixels();
        for(unsigned n=0;n<variants;++n)for(unsigned i=0;i<height*256;++i) {
            const auto alpha=15-(p[height*256+i]&15);
            auto &dst=p[(n?3+n:0)*256*height+i];
            dst=(dst&4095)|(alpha<<12);
        }
        atlas.publish();
    }
    void start() {
        skins(assets);
        oblique=true;
        tile.load(assets,"frontend\\tiles\\tile13");
        backdrop.load(assets,"frontend\\tiles\\tile10");
        crimson.load(assets,"frontend\\tiles\\tile31");
        inner.load(assets,"frontend\\tiles\\tile03");
        sponsor_tile.load(assets,"frontend\\tiles\\tile33");
        record_tile.load(assets,"frontend\\tiles\\tile11");
        prize_tile.load(assets,"frontend\\tiles\\tile00");
        // Keep only the four 15x15 lights from descriptors 61..64.
        {
            const auto lights=assets.texture("frontend\\dialog\\1234ups");
            stats_sheet.allocate(128,16);
            for(unsigned y=0;y<16;++y)for(unsigned x=0;x<68;++x) {
                const auto *c=lights.rgba.data()+4*((y+193)*lights.width+x);
                stats_sheet.pixels()[128*y+x]=(c[0]>>4)|((c[1]>>4)<<4)|((c[2]>>4)<<8)|((c[3]>>4)<<12);
            }
            stats_sheet.publish();
        }
        frame.load(assets,"frontend\\dialog\\softedge");
        info.load(assets,"frontend\\dialog\\boxes3");
        adjust.load(assets,"frontend\\dialog\\boxes4");
        mask(adjust,32,4);
        mask(blue,32,4);mask(info,32);mask(frame,64);
        for(unsigned i=0;i<4;++i) {
            logo[i].load(assets,car_logos[i].add,car_logos[i].sub);
            auto stem=fmt("frontend\\icons\\bank%u",i+1);
            icons[i].load(assets,stem+"-add",stem+"-sub");
        }
        car=car_index(model_id());
        track=track_index(track_id());
        sceCtrlSetSamplingCycle(0); sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
        sceGuInit();
        initialized=true;
        sceGuStart(GU_DIRECT,list);
        sceGuDrawBuffer(GU_PSM_8888,nullptr,stride);
        sceGuDispBuffer(W,H,reinterpret_cast<void*>(frame_bytes),stride);
        sceGuOffset(2048-W/2,2048-H/2);
        sceGuViewport(2048,2048,W,H);
        sceGuScissor(0,0,W,H);sceGuEnable(GU_SCISSOR_TEST);
        sceGuDisable(GU_DEPTH_TEST);sceGuDepthMask(GU_TRUE);
        sceGuDisable(GU_CULL_FACE);sceGuDisable(GU_LIGHTING);sceGuDisable(GU_ALPHA_TEST);
        sceGuEnable(GU_BLEND);
        sceGuBlendFunc(GU_ADD,GU_SRC_ALPHA,GU_ONE_MINUS_SRC_ALPHA,0,0);
        sceGuTexFunc(GU_TFX_MODULATE,GU_TCC_RGBA);
        sceGuTexFilter(GU_LINEAR,GU_LINEAR);sceGuTexWrap(GU_CLAMP,GU_CLAMP);
        sceGuClearColor(0xff100704);
        sceGuFinish(); sceGuSync(0,0);
        sceDisplayWaitVblankStart();
        sceGuDisplay(1);
    }
    ~Menu() {
        sgpmusic::stop(); sgpaudio::stop();
        if(initialized) {
            // The GU race uses the same 8888 display surfaces. Leave the
            // last loading frame visible until the first network draw.
            if(!net::active())sceGuDisplay(0);
            sceGuTerm();
        }
    }
    void music() {
        if(sgpaudio::mode && !started) {
            sound.load_catalog(assets,samples,false);
            sgpaudio::start();
            started=true;
        }
        if(started)sgpaudio::pause(!sgpaudio::mode);
        unsigned song=page==Page::boot?title_music:
            (page==Page::vehicle || page==Page::garage)?car_music:
            (page==Page::track || page==Page::series || page==Page::branch)?track_music:main_music;
        if(sgpaudio::mode!=2) song=0;
        if(last_song!=song && page!=Page::launch) {
            if(song)sgpmusic::start(song); else sgpmusic::stop();
            last_song=song;
        }
    }
    void sound_event(unsigned id) {
        if(started && sgpaudio::mode)sgpaudio::menu_sound(samples.samples[id].buffer);
    }
    void note(const char *message) {notice=message;notice_time=96;}
    void save() {
        if(dirty) {
            dirty=!save_progress();
            if(dirty)note("SAVE FAILED - CHECK MEMORY STICK");
        }
    }
    void load_car(std::array<Image,2> &img,unsigned index) {
        img[0].load(assets,cars[index].image_a); img[1].load(assets,cars[index].image_b);
    }
    void load_track(std::array<Image,2> &img,unsigned index) {
        img[0].load(assets,tracks[index].image_a); img[1].load(assets,tracks[index].image_b);
    }
    void load_sponsors() {
        for(unsigned i=0;i<6;++i) if(!sponsors[i].w)
            sponsors[i].load(assets,std::string("frontend\\pages\\sponsor\\")+brands[i]);
    }
    unsigned box_count() const {
        return tab==0?cars.size():tab==1?tracks.size():catalogue_groups[tab-2].count;
    }
    void load_boxes() {
        if(tab<2)collection=catalogue_order(tab==1);
        for(unsigned i=0;i<boxes.size();++i) {
            const auto n=cycle(row,int(i)-1,box_count());
            const char *key=nullptr;
            if(tab>=2)key=catalogue_parts[catalogue_groups[tab-2].start+n].thumbnail;
            else if(n<collection.count) {
                const auto index=collection.indices[n];
                key=tab?tracks[index].thumbnail:cars[index].thumbnail;
            }
            boxes[i].load(assets,key?key:"frontend\\pages\\catalog\\secret");
        }
    }
    void load_records() {
        record_tracks={};
        const auto m=modes[tab];
        for(unsigned i=0;i<tracks.size();++i) {
            const unsigned id=tracks[i].id;
            if(m==Mode::time_trial && !trial_target_ms(id))continue;
            // A series can visit a route before a win opens it for free play.
            const auto &r=records(m,id);
            if(track_unlocked(id) || r.time_ms || r.lap_ms)record_tracks.add(i,0);
        }
        row=0;
    }
    void refresh() {
        if(page==Page::vehicle)load_car(preview,car);
        if(page==Page::track)load_track(preview,track);
        if(page==Page::collection)load_boxes();
        if(page==Page::unlocks) {
            const unsigned id=prizes[earned];
            if(id&128)load_track(preview,track_index(id&127)); else load_car(preview,car_index(id));
        }
    }
    void change(Page next,unsigned cursor=0) {
        if(page==Page::garage && next!=Page::garage)workshop.atlas={};
        page=next;row=cursor;age=0;dx=dy=opening=0;notice_time=0;slide=1;phase=0;
        row_slide.fill(1);
        switch(page) {
        case Page::boot:
            for(unsigned i=0;i<4;++i)title[i].load(assets,title_logo_add[i],title_logo_sub[i]);
            break;
        case Page::title:
            title={}; // release the four 256-square textures after the opening screen
            break;
        case Page::name:
            next_letter=0;
            if(!letters[0].w) {
                letters[0].load(assets,"frontend\\dialog\\font64a");
                letters[1].load(assets,"frontend\\dialog\\font64b");
                for(auto &sheet:letters) {
                    for(unsigned i=0;i<sheet.w*sheet.h;++i)
                        if(!(sheet.pixels()[i]&4095))sheet.pixels()[i]=0;
                    sheet.publish();
                }
            }
            break;
        case Page::records:load_records();break;
        case Page::slots: case Page::sponsor: case Page::standings: load_sponsors(); break;
        case Page::stunt: load_car(preview,car_index(4)); break;
        case Page::garage:
            part_level=series().parts[workshop.rows[row].kind];
            std::fill_n(bars,3,0.f);
            break;
        case Page::vehicle:
            std::fill_n(bars,3,0.f);
            break;
        case Page::series: {
            const auto &s=series();
            car=car_index(s.model);track=track_index(s.track);
            if(s.bonus)load_car(preview,car); else load_track(preview,track);
            break;
        }
        case Page::branch:
            load_track(preview,track_index(arcade_branch(0)));
            load_track(mini,track_index(arcade_branch(1)));
            break;
        case Page::results: {
            const auto &r=result();
            if(r.place && r.place<=3 && r.track!=25)
                trophy.load(assets, r.place==1?"frontend\\dialog\\result1st":
                            r.place==2?"frontend\\dialog\\result2nd":"frontend\\dialog\\result3rd");
            else load_car(preview,car_index(r.model));
            if(mode()==Mode::arcade && (r.failed || r.completed)) {
                std::string base="frontend\\pages\\single\\arcade\\";
                base+=r.failed?"failed-":"complete-";
                mini[0].load(assets,base+"a");mini[1].load(assets,base+"b");
            }
            for(unsigned id=1;id<=20;++id) if(r.new_cars&(1u<<id))prizes[earned_count++]=id;
            for(unsigned id=1;id<=24;++id) if(r.new_tracks&(1u<<id))prizes[earned_count++]=id|128;
            break;
        }
        case Page::launch:
            car=car_index(model_id());track=track_index(track_id());
            load_car(mini,car);
            if(track_id()!=25)load_track(preview,track);
            break;
        default: break;
        }
        refresh();
        music();
    }
    unsigned funds() const {
        return trading?series().credits+garage_value():sponsor_budget(settings().sponsor);
    }
    bool selectable(unsigned index) const {
        return offered_car(index,trading,career()?funds():0);
    }
    void choose_car(bool exchange=false) {
        trading=exchange;
        vehicles=race_cars(car,trading,career()?funds():0);
        if(!vehicles.count) {note(exchange?"NO TRADE AVAILABLE":"NO VEHICLE AVAILABLE");return;}
        car=vehicles.selected();
        change(Page::vehicle);
    }
    void next_series() {
        if(series().branch)change(Page::branch);
        else change(Page::series);
    }
    void launch(unsigned level,unsigned model) {
        if(!multi)net::race={};
        select_race(level,model);
        save();
        change(Page::launch);
    }
    void label(float x,float y,const std::string &s,float height=18,unsigned color=white,float limit=445) {
        text(x,y,s.c_str(),height,color,limit);
    }
    // SoftEdge uses 64x64 cells. Keep corners at native aspect and only
    // stretch the narrow spans between them. The centre is the page content.
    void rim(int x,int y,int w,int h,unsigned cell=0) {
        const int c=std::min({14,w/2,h/2});
        const int xs[]{x,x+c,x+w-c,x+w},ys[]{y,y+c,y+h-c,y+h};
        constexpr int uv[]{0,28,36,64};
        for(int j=0;j<3;++j)for(int i=0;i<3;++i) {
            if(i==1 && j==1)continue;
            image(frame,xs[i],ys[j],xs[i+1]-xs[i],ys[j+1]-ys[j],white,
                64*cell+uv[i],uv[j],uv[i+1]-uv[i],uv[j+1]-uv[j]);
        }
    }
    void panel(int x,int y,int w,int h,unsigned fill=navy,unsigned cell=0) {
        rect(x+7,y+8,w-5,h-5,0x80000000);
        rect(x+5,y+5,w-10,h-10,fill);
        rim(x,y,w,h,cell);
    }
    // Boxes1 contains unselected, white, red and disabled cursor variants.
    // Boxes2/3 are the page title and contextual help respectively.
    void pill(Image &sheet,int cx,int cy,int w,int h,int v=0) {
        const bool option=&sheet==&blue || &sheet==&adjust;
        const int a=option?26:32,b=option?16:32;
        const int left=h*a/32,right=h*b/32,x=cx-w/2,y=cy-h/2;
        for(int pass=1;pass>=0;--pass) {
            const unsigned tint=pass?0x87000000:white;
            int l=x+3*pass,t=y+3*pass;
            image(sheet,l,t,left,h,tint,0,v,a,32);
            image(sheet,l+left,t,w-left-right,h,tint,a,v,256-a-b,32);
            image(sheet,l+w-right,t,right,h,tint,256-b,v,b,32);
        }
    }
    float width(const char *s,float height) const {
        float total=0;
        for(;*s;++s)total+=advance(*s);
        return total*height/32.f;
    }
    void choice(int cx,int y,int w,int h,const char *name,bool selected,bool disabled=false,bool adjustable=false) {
        pill(adjustable?adjust:blue,cx,y,w,h,disabled?192:selected?128:0);
        const float tw=std::min(width(name,h*.77f),float(w-h-8));
        text(cx+w/2-h*.58f-tw/2,y,name,h*.77f,disabled?0xffba9294:selected?white:dim,tw);
    }
    void button(int cx,int y,int w,int h,const char *name,bool selected) {
        pill(blue,cx,y,w,h,selected?128:0);
        text(cx+4,y,name,h*.75f,selected?white:dim,w-h-8);
    }
    void ratings(int x,int y,int w,int pitch,std::array<unsigned,3> values) {
        constexpr const char *names[]{"STUNT","GRIP","POWER"};
        constexpr int u[]{35,1,18};
        for(unsigned i=0;i<3;++i,y+=pitch) {
            bars[i]=approach_menu(bars[i],float(values[i]),.1f);
            text(x-32,y,names[i],14,white,53);
            float n=(w-10)*std::min(bars[i]*.01f,1.f);
            image(stats_sheet,x,y-5,5,10,white,u[i],0,7.5f,15);
            image(stats_sheet,x+5,y-5,n,10,white,u[i]+7,0,1,15);
            image(stats_sheet,x+5+n,y-5,5,10,white,u[i]+7.5f,0,7.5f,15);
        }
    }
    void icon(unsigned n,int cx,int cy,int size) {
        auto &atlas=icons[n/4];
        float u=(n%2)*128+1,v=(n%4/2)*128+1;
        image(atlas,cx-size/2+4,cy-size/2+4,size,size,0x87000000,u,v,126,126);
        image(atlas,cx-size/2,cy-size/2,size,size,white,u,v,126,126);
    }
    void brand(unsigned id,int cx,int cy,int w) {
        if(id>=1 && id<=6)image(sponsors[id-1],cx-w/2,cy-w/4,w,w/2,white,1,65,254,126);
    }
    void heading(const char *caption,const std::string &detail={}) {
        bool main=page==Page::title || page==Page::modes;
        int y=main?28:20;
        int w=detail.empty()?(main?176:200):328;
        pill(red,240,y,w,21);
        if(detail.empty())text(240,y,caption,16,white,w-22);
        else {
            text(162,y,caption,16,white,147);
            label(318,y,detail,15,0xffd5ecff,143);
        }
    }
    void footer(const char *help) {
        bool main=page==Page::title || page==Page::modes || page==Page::boot;
        bool warning=notice_time>0;
        int w=main?268:std::clamp(int(width(help,15)+42),260,460);
        if(warning){--notice_time;w=366;}
        int y=page==Page::boot?251:main?238:257;
        pill(info,240,y,w,21);
        text(245,y,warning?notice:help,15,warning?gold:white,w-32);
    }
    int entry_offset(unsigned index,unsigned count,int distance) {
        auto &t=row_slide[index];
        if(age>count-index-1)t=approach_menu(t,0);
        return int(distance*t+.5f);
    }
    void menu_row(unsigned index,int cx,int y,int w,const char *name,int h=29) {
        choice(cx,y,w,h,name,index==row);
    }
    void clipped(Image &img,int x,int y,int w,int h,int left,int right,float u,float du) {
        const int a=std::max(left,x),b=std::min(right,x+w);
        if(b>a)image(img,a,y,b-a,h,white,u+du*(a-x)/w,0,du*(b-a)/w,img.h);
    }
    void arrows(int cx,int y,int w) {
        int d=w/2+10+int(std::sin(tick*.12f)*2);
        text(cx-d,y,"<",22,white); text(cx+d,y,">",22,white);
    }
    // Each selection picture is a single 344x256 image across two WAD
    // textures. Keep the outgoing image in the other existing strip.
    void strip(std::array<Image,2> &img,int cx,int cy,int w,int h,int shift=0) {
        int left=cx-w/2,top=cy-h/2;
        const bool selection=page==Page::vehicle || page==Page::track;
        const int offset=page==Page::vehicle?int(dy):0;
        int cw=w,ch=h;
        if(selection) {
            opening=approach_menu(opening,1,.005f);
            cw=16+int((w-16)*opening);
            ch=16+int((h-16)*opening);
        }
        rect(cx-cw/2+1,cy-ch/2+1,cw+7,ch+7,0x90000000);
        rect(cx-cw/2,cy-ch/2,cw,ch,0xff120905);
        sceGuScissor(cx-cw/2,cy-ch/2,cw,ch);
        auto picture=[&](auto &parts,int x,int y) {
            clipped(parts[0],left+x,top+y,w/2,h,left,left+w,84,171);
            clipped(parts[1],cx+x,top+y,w/2,h,left,left+w,1,171);
        };
        if(selection && (shift || offset) && mini[0].w)
            picture(mini,shift+(shift>0?-w:shift<0?w:0),offset+(offset>0?-h:offset<0?h:0));
        picture(img,shift,offset);
        sceGuScissor(0,0,W,H);
        rim(cx-cw/2-6,cy-ch/2-6,cw+12,ch+12);
    }
    void main_icon(unsigned index) {
        slide=std::max(0.f,slide*.9f-.001f);
        phase+=.015f;
        if(phase>=1)phase-=1;
        icon(index,155-int(slide*181),147-int(23*std::sin(phase*3.14159265f)),76);
    }
    void boot_page() {
        text(240,19,"STUNT GP (C)2001 TEAM17 SOFTWARE LTD.",13);
        text(240,33,"Stunt GP and Team17 are registered trademarks of Team17 Software Limited.",13,white,422);
        slide=approach_menu(slide,0);
        if(age>600){phase+=.03f;if(phase>=8.f)phase-=8.f;}
        const unsigned cycle=unsigned(phase);
        const float frac=phase-cycle;
        const int offset_y=int(slide*272+17*std::sin(frac*3.14159265f));
        for(unsigned copy=0;copy<=(cycle==7?1u:0u);++copy)for(unsigned i=0;i<4;++i) {
            const int x=115+125*int(i%2)+(cycle==7?int((float(copy)-frac)*480):0);
            const int y=14+125*int(i/2)-offset_y;
            image(title[i],x,y,125,125);
        }
        pill(info,240,251,268,21);
        text(245,251,"PRESS START TO CONTINUE",15,cycle&1?0xff6060ff:white);
    }
    // Multi Player uses the same unlocked vehicle and track pickers as
    // Exhibition. The guest has no course page. The host supplies the grid.
    bool multi{},editing{};
    enum RoomAction : unsigned { room_vehicle,room_track,room_ready };
    int lobby_state{};
    unsigned digit{};
    char digits[20]{};
    enum NetRow : unsigned {
        net_link,net_role,net_players,net_room,net_ip,net_port,net_wifi,net_smooth,net_next
    };
    bool available(unsigned i) const {
        const auto &o=net::options;
        if(i==net_ip)return o.link!=net::adhoc && (!o.host || o.link==net::relay);
        if(i==net_port || i==net_wifi)return o.link!=net::adhoc;
        if(i==net_players || i==net_smooth)return o.host;
        return true;
    }
    // Exhibition counts all opponents. The host can fill the slots left
    // after the other humans have reserved their places with CPU cars.
    unsigned human_opponents() const {return multi?net::options.players-1:0;}
    void setup() {
        multi=true;editing=false;
        set_mode(Mode::exhibition);
        exhibition={3,0,human_opponents()};
        change(Page::network);
    }
    void enter_room() {
        // A previous race may have used a locked guest course or a special
        // vehicle. Advertise only entries offered by the local Exhibition.
        vehicles=race_cars(car,false,0);
        if(!vehicles.count){note("NO VEHICLE AVAILABLE");return;}
        car=vehicles.selected();
        if(net::options.host) {
            circuits=race_tracks(track);
            if(!circuits.count){note("NO CIRCUIT AVAILABLE");return;}
            track=circuits.selected();
        }
        if(net::connect(cars[car].model,net::options.host?tracks[track].id:0)) {
            lobby_state=0;change(Page::lobby,room_vehicle);
        } else change(Page::net_result);
    }
    unsigned occupied() const {
        unsigned count=0;
        for(unsigned i=0;i<net::race.players;++i)count+=net::race.model[i]!=0;
        return count;
    }
    void lobby_input(unsigned keys) {
        if(keys&PSP_CTRL_CIRCLE) {
            net::cancel();net::close();change(Page::network,net_next);
            return;
        }
        if(!net::joined() || net::busy() || lobby_state)return;
        const auto &r=net::race;
        if(net::is_ready(r.local)) {
            if(keys&okay)net::set_ready(false);
            return;
        }
        const int step=keys&(PSP_CTRL_LEFT|PSP_CTRL_UP)?-1:keys&(PSP_CTRL_RIGHT|PSP_CTRL_DOWN)?1:0;
        if(step) {
            do {row=cycle(row,step,3);}while(row==room_track && !net::options.host);
        } else if(keys&okay) {
            if(row==room_ready)net::set_ready(true);
            else if(row==room_vehicle)choose_car();
            else if(row==room_track && net::options.host) {
                circuits=race_tracks(track);
                if(!circuits.count){note("NO CIRCUIT AVAILABLE");return;}
                track=circuits.selected();
                change(Page::track);
            }
        }
    }
    void update_room() {
        // Keep sending heartbeats and receiving changes while a driver is
        // browsing either picker. Only confirmed choices leave this PSP.
        lobby_state=net::lobby();
        const auto &r=net::race;
        if(lobby_state<0) {
            net::close();change(Page::net_result);
        } else if(lobby_state==2) {
            launch(r.track,r.model[r.local]);
        } else if(page!=Page::lobby && (!net::joined() || net::busy() || lobby_state)) {
            change(Page::lobby,room_ready);
        }
    }
    void network_input(unsigned keys) {
        auto &o=net::options;
        int h=(keys&PSP_CTRL_LEFT)?-1:(keys&PSP_CTRL_RIGHT)?1:0;
        int v=(keys&PSP_CTRL_UP)?-1:(keys&PSP_CTRL_DOWN)?1:0;
        if(editing) {
            if(keys&PSP_CTRL_CIRCLE){editing=false;return;}
            if(keys&okay) {
                unsigned n=0,a[4]{};
                if(row==net_ip) {
                    if(std::sscanf(digits,"%u.%u.%u.%u",a,a+1,a+2,a+3)!=4 || !a[0] ||
                       a[0]>=224 || a[1]>255 || a[2]>255 || a[3]>255) {
                        note("CHECK IP ADDRESS");return;
                    }
                    std::copy_n(a,4,o.ip);
                } else {
                    std::sscanf(digits,"%u",&n);
                    if(row==net_room) {
                        if(!n){note("USE ROOM 000001 TO 999999");return;}
                        o.room=n;
                    } else {
                        if(n<1024 || n>55535){note("USE PORT 1024 TO 55535");return;}
                        o.port=n;
                    }
                }
                editing=false;notice_time=0;return;
            }
            if(h)do {digit=cycle(digit,h,std::strlen(digits));}while(digits[digit]=='.');
            if(v)digits[digit]=char('0'+cycle(digits[digit]-'0',-v,10));
            return;
        }
        if(keys&PSP_CTRL_CIRCLE){multi=false;change(Page::title,1);return;}
        if(v){do {row=cycle(row,v,net_next+1);}while(!available(row));return;}
        if(keys&PSP_CTRL_START || (row==net_next && keys&okay)) {
            enter_room();return;
        }
        if(keys&okay)h=1;
        if(!h)return;
        switch(row) {
        case net_link:o.link=cycle(o.link,h,3);break;
        case net_role:o.host=!o.host;break;
        case net_players: {
            const unsigned cpu=exhibition.opponents-human_opponents();
            o.players=2+cycle(o.players-2,h,5);
            exhibition.opponents=std::min(5u,cpu+human_opponents());
            break;
        }
        case net_room:case net_ip:case net_port:
            if(row==net_ip)std::snprintf(digits,sizeof digits,"%03u.%03u.%03u.%03u",o.ip[0],o.ip[1],o.ip[2],o.ip[3]);
            else std::snprintf(digits,sizeof digits,row==net_room?"%06u":"%05u",row==net_room?o.room:o.port);
            digit=0;editing=true;break;
        case net_wifi:o.profile=1+cycle(o.profile-1,h,99);break;
        case net_smooth:o.smooth=2+cycle(o.smooth-2,h,11);break;
        }
    }
    void network_page() {
        const auto &o=net::options;
        heading("MULTI PLAYER",o.host?"HOST RACE":"JOIN RACE");
        constexpr const char *methods[]{"AD HOC","INTERNET DIRECT","INTERNET RELAY"};
        const char *keys[]{"CONNECTION","ROLE","MAX PLAYERS","ROOM CODE",o.link==net::relay?"RELAY IP":"HOST IP",
                           "UDP PORT","WIFI PROFILE","SMOOTHING"};
        const std::string values[]{methods[o.link],o.host?"HOST":"JOIN",fmt("%u PLAYERS",o.players),fmt("%06u",o.room),
            fmt("%u.%u.%u.%u",o.ip[0],o.ip[1],o.ip[2],o.ip[3]),fmt("%u",o.port),fmt("%u",o.profile),
            fmt("%u TICKS   %u MS",o.smooth,(1000*o.smooth+30)/60)};
        panel(51,36,378,171);
        for(unsigned i=0;i<net_next;++i) {
            const int y=51+20*i;
            bool enabled=available(i);
            text(143,y,keys[i],16,!enabled?0xffba9294:i==row?gold:white,146);
            if(i==row && editing) {
                const int start=316-(int(std::strlen(digits))-1)*5;
                for(int k=0;digits[k];++k) {
                    char glyph[]{digits[k],0};
                    if(k==int(digit))rect(start+10*k-5,y-9,11,18,0xff322edd);
                    text(start+10*k,y,glyph,16,k==int(digit)?gold:white,11);
                }
            } else {
                const char *inactive=i==net_players?"AUTO":i==net_smooth?"HOST SETS":"---";
                choice(312,y,196,18,enabled?values[i].c_str():inactive,i==row,!enabled,true);
            }
        }
        button(240,225,207,24,o.host?"CREATE ROOM":"JOIN ROOM",row==net_next);
        footer(editing?"LEFT / RIGHT   DIGIT   UP / DOWN   VALUE   X   OK   O   CANCEL":
               "UP / DOWN   OPTION   X   CHANGE   START   CONNECT   O   BACK");
    }
    void network_lobby() {
        const auto &r=net::race;
        const bool host=net::options.host;
        heading(host?"HOST":"JOIN",fmt("ROOM  %06u",net::options.room));
        panel(32,37,416,169);
        if(net::busy() || !net::joined()) {
            text(240,66,net::status(),16,ice,375);
            if(net::busy()) {
                button(240,111,250,26,"RACE IN PROGRESS",true);
                text(240,154,"WAITING FOR THE NEXT RACE...",17);
            } else {
                text(240,104,"YOUR VEHICLE",16,gold);
                button(240,130,231,24,cars[car].name,true);
                text(240,173,host?"CREATING ROOM...":"SEARCHING FOR HOST...",17);
            }
            button(240,226,172,23,"PLEASE WAIT",false);
            footer("O   BACK");
            return;
        }
        text(190,51,net::status(),15,ice,272);
        label(380,51,fmt("%u / %u PLAYERS",occupied(),r.players),15,gold,106);
        const int pitch=std::min(27u,108/r.players);
        for(unsigned i=0;i<r.players;++i) {
            const bool local=i==r.local;
            const bool present=r.model[i]!=0;
            const bool ready=present && net::is_ready(i);
            const int y=114+(2*int(i)+1-int(r.players))*pitch/2;
            const auto role=local?"YOU":!present?"OPEN":!i?"HOST":"GUEST";
            label(94,y,fmt("P%u   %s",i+1,role),15,local?gold:present?white:dim,92);
            button(236,y,186,pitch-2,present?cars[car_index(r.model[i])].name:"---",local);
            text(382,y,!present?"OPEN":ready?"READY":"NOT READY",15,ready?mint:present?ice:dim,96);
        }
        label(240,176,fmt("%s    %u LAPS",track_name(r.track),r.laps),16,gold,372);
        const unsigned ms=(r.smooth*1000+30)/60;
        label(240,192,r.cpu?fmt("%u CPU    %s    SMOOTH %u MS",r.cpu,difficulty[r.skill],ms):
                            fmt("NO CPU    SMOOTH %u MS",ms),14,ice,365);
        if(lobby_state) {
            button(240,226,204,23,"STARTING RACE",true);
            footer("O   LEAVE ROOM");
        } else if(net::is_ready(r.local)) {
            button(240,226,204,23,"CANCEL READY",true);
            footer("X   CANCEL READY      O   LEAVE ROOM");
        } else {
            button(host?106:158,226,128,23,"VEHICLE",row==room_vehicle);
            if(host)button(240,226,128,23,"TRACK",row==room_track);
            button(host?374:322,226,128,23,"READY",row==room_ready);
            footer("LEFT / RIGHT   OPTION      X   SELECT      O   LEAVE ROOM");
        }
    }
    void network_result() {
        const auto &r=net::race;
        heading("MULTI PLAYER",r.done?"RESULTS":"DISCONNECTED");
        panel(36,37,408,172);
        if(!r.done)text(240,125,r.message,19,coral,370);
        else {
            text(166,54,track_name(r.track),18,gold,215);
            label(357,54,fmt("%u LAPS    %u CPU",r.laps,r.cpu+std::popcount(r.bots)),15,white,136);
            text(82,76,"POS",15,ice);text(175,76,"DRIVER",15,ice);
            text(290,76,"TIME",15,ice);text(381,76,"BEST LAP",15,ice);
            // Report overall positions (including CPU cars). Unclassified
            // drivers follow the finishers, in player-number order.
            unsigned order[]{0,1,2,3,4,5};
            const auto rank=[&](unsigned p){return r.place[p]?r.place[p]:7u+p;};
            std::sort(order,order+r.players,[&](unsigned a,unsigned b){return rank(a)<rank(b);});
            const int pitch=std::min(28u,111/r.players);
            for(unsigned i=0;i<r.players;++i) {
                const unsigned p=order[i];
                const unsigned color=p==r.local?gold:white;
                const int y=142+(2*int(i)+1-int(r.players))*pitch/2;
                label(82,y,r.place[p]?fmt("%u",r.place[p]):"DNF",18,color,45);
                label(175,y,fmt((r.bots&(1u<<p))?"CPU%u   %s":"P%u   %s",p+1,cars[car_index(r.model[p])].name),16,color,137);
                label(290,y,time_string(r.ms[p]),16,color,80);
                label(381,y,time_string(r.best[p]),16,color,80);
            }
        }
        button(240,227,187,24,"CONTINUE",true);
        footer("X   MULTI PLAYER      O   MAIN MENU");
    }
    void title_page() {
        heading("MAIN MENU");
        constexpr const char *names[]{"SINGLE PLAYER","MULTI PLAYER","CATALOGUE","RECORDS","OPTIONS","QUIT"};
        constexpr const char *help[]{"Select a Single Player game.","Race via Ad Hoc or Internet.",
            "View the Stunt GP component catalogue.","View Stunt GP records and statistics.",
            "Configure Stunt GP options.","Quit Stunt GP."};
        constexpr unsigned item[]{10,9,4,1,2};
        if(row<std::size(item))main_icon(item[row]);
        for(unsigned i=0;i<6;++i)
            choice(286+entry_offset(i,6,363),86+int(i)*20,144,20,names[i],i==row);
        footer(help[row]);
    }
    void modes_page() {
        heading("SINGLE PLAYER");
        constexpr const char *help[]{"Quick Race Action.","Configure your own Race details.",
            "Race the Clock.","Freestyle Stunt action.","Race an entire Stunt GP Season."};
        main_icon(symbols[row]);
        for(unsigned i=0;i<5;++i)menu_row(i,286+entry_offset(i,5,363),96+20*i,144,titles[i],20);
        footer(help[row]);
    }
    void options_page() {
        heading("OPTIONS",dirty?"UNSAVED CHANGES":"DRIVER PROFILE");
        auto &s=settings();
        const char *names[]{"SOUND","FRAME RATE","CAR DETAIL","INITIALS","CONTROLS"};
        const char *values[]{audio[sgpaudio::mode],s.fps?"30 FPS":"AUTO 60",s.detail?"LOW":"FULL",s.name,"VIEW"};
        panel(17,44,446,187);
        for(unsigned i=0;i<5;++i) {
            int y=69+34*i;
            if(row==i)rect(25,y-12,430,25,0xc96a3620);
            text(128,y,names[i],18,row==i?gold:white);
            button(345,y,178,25,values[i],i==row);
            if(i==row && i<3)arrows(345,y,178);
        }
        footer("UP / DOWN   CHOOSE     LEFT / RIGHT   CHANGE     O   SAVE & BACK");
    }
    static constexpr char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    unsigned next_letter{};
    void keycap(unsigned i,int x,int y,int size,unsigned tint=white) {
        if(i<26 || i>35) {
            unsigned k=i<26?i:i-6;
            image(letters[k/16],x-size/2,y-size/2,size,size,tint,(k%4)*64,(k%16/4)*64,64,64);
        } else {
            const char ch[]{alphabet[i],0};
            oblique=false;text(x,y,ch,size*.91f,tint);oblique=true;
        }
    }
    void name_page() {
        heading("ENTER YOUR NAME");
        panel(71,38,338,153,0xff000000);
        for(unsigned i=0;i<38;++i) {
            int x=i<36?100+40*(i%8):i==36?280:360,y=59+28*(i/8);
            if(i==row)panel(x-(i>=36?23:18),y-17,i>=36?46:36,34,0xffb1220b,1);
            keycap(i,x,y,i<36?32:38);
        }
        panel(151,194,178,48,0xff000000,1);
        for(unsigned i=0;i<3;++i) {
            int x=197+i*43;
            if(next_letter==i)panel(x-20,198,40,40,0xff1010bf,2);
            const auto *p=std::find(alphabet,alphabet+36,initials[i]);
            if(p!=alphabet+36)keycap(unsigned(p-alphabet),x,218,36);
            else text(x,218,"_",19);
        }
        footer("X   TYPE       SQUARE   DELETE       START   SAVE       O   CANCEL");
    }
    void erase_letter() {
        if(next_letter)--next_letter;
        initials[next_letter]=' ';
    }
    void save_name() {
        if(std::all_of(initials,initials+3,[](char c){return c==' ';})) {note("ENTER YOUR INITIALS");return;}
        std::copy_n(initials,4,settings().name);dirty=true;change(Page::options,3);
    }
    void controls_page() {
        heading("CONTROLS","PSP");
        constexpr const char *pairs[][2]{
            {"L / R","Brake / Gas"},{"LEFT / RIGHT","Steer"},{"SQUARE","Turbo"},{"TRIANGLE","Stunt"},
            {"UP","Camera"},{"SELECT","Reset car"},{"START","Pause"},{"X","Confirm"}};
        for(unsigned i=0;i<8;++i) {
            int x=12+233*(i/4),y=45+48*(i%4);
            panel(x,y,222,42);
            text(x+56,y+20,pairs[i][0],17,gold,100);
            text(x+161,y+20,pairs[i][1],19,white,111);
        }
        footer("X    OK            O    BACK");
    }
    void collection_page() {
        heading("CATALOGUE");
        const auto count=box_count();
        for(unsigned n=0;n<2+std::size(catalogue_groups);++n) {
            const char *name=n==0?"Cars":n==1?"Tracks":catalogue_groups[n-2].name;
            choice(62,51+16*n,104,16,name,n==tab);
        }
        // Three neighbouring boxes scroll under the cut-out. Load just this
        // window even for the 24-track category on a 32 MB PSP.
        rect(128,47,334,140,0x91000000);
        sceGuTexWrap(GU_REPEAT,GU_REPEAT);
        image(inner,129,45,328,136,white,scroll_x*.5f,scroll_y*.5f,580,240);
        sceGuTexWrap(GU_CLAMP,GU_CLAMP);
        for(int i=0;i<3;++i)clipped(boxes[i],210+(i-1)*154+dx,30,166,166,129,457,0,256);
        rim(123,39,340,148);
        rect(135,175,316,5,0xff110603);
        rect(135+316*row/count,176,316/count,3,white);
        panel(123,193,340,50);
        const auto *part=tab>=2?&catalogue_parts[catalogue_groups[tab-2].start+row]:nullptr;
        const char *name=part?part->name:"LOCKED";
        if(!part && row<collection.count) {
            unsigned index=collection.indices[row];
            name=tab?tracks[index].name:cars[index].name;
        }
        text(293,210,name,17,white,310);
        if(part)text(293,225,part->description,14,dim,310);
        else {
            label(293,225,fmt("%u / %u UNLOCKED",collection.count,count),14,dim);
        }
        footer("UP / DOWN   CATEGORY      LEFT / RIGHT   BROWSE      O   BACK");
    }
    void records_page() {
        heading("RECORDS",titles[tab]);
        const bool trial=modes[tab]==Mode::time_trial;
        if(modes[tab]==Mode::stunt) {
            icon(12,240,102,107);
            label(240,180,"STUNT BOWL",24,gold);
            label(240,212,fmt("HIGH SCORE   %u",best_score(Mode::stunt)),22);
        } else {
            panel(10,45,460,189);
            text(114,61,"CIRCUIT",16,ice);
            text(268,61,"BEST LAP",16,ice);
            text(357,61,trial?"TARGET":"TIME",16,ice);
            text(434,61,trial?"BEAT":"WINS",16,ice);
            for(unsigned i=0;i<6;++i) {
                unsigned n=row/6*6+i;
                if(n>=record_tracks.count)break;
                int y=87+25*i;
                if(row==n)rect(18,y-11,444,23,0xff97532e);
                const auto &t=tracks[record_tracks.indices[n]];
                const auto &rec=records(modes[tab],t.id);
                text(114,y,t.name,17,row==n?gold:white,195);
                label(268,y,time_string(rec.lap_ms),17,white,80);
                const auto target=trial?trial_target_ms(t.id):0u;
                label(357,y,time_string(trial?target:rec.time_ms),17,white,80);
                if(trial) {
                    bool beat=rec.lap_ms && rec.lap_ms<target;
                    text(434,y,beat?"YES":target?"NO":"--",17,beat?mint:ice);
                } else label(434,y,fmt("%u",rec.wins),17,row==n?gold:ice);
            }
        }
        footer("L / R    MODE        UP / DOWN    TRACK        O    BACK");
    }
    void slots_page() {
        heading("CHAMPIONSHIP","SAVE SLOTS");
        for(unsigned i=0;i<8;++i) {
            int x=13+231*(i/4),y=45+49*(i%4);
            const auto &s=slot_series(i+1);
            panel(x,y,222,42,i==row?0xff471972:navy,i==row?2:0);
            label(x+17,y+20,fmt("%02u",i+1),19,i==row?gold:ice);
            if(s.active) {
                brand(s.sponsor,x+64,y+21,60);
                label(x+157,y+12,fmt("ROUND %02u    %u PTS",s.round,s.points),16,gold,115);
                text(x+157,y+30,track_name(s.track),15,white,117);
            } else text(x+126,y+21,"NEW SEASON",18,i==row?gold:white);
        }
        footer(slot_series(row+1).active?"X    CONTINUE        SQUARE    NEW SEASON        O    BACK":
                                         "D-PAD   SLOT           X   NEW SEASON           O   BACK");
    }
    void sponsor_page() {
        heading("CHOOSE SPONSOR",fmt("SAVE SLOT   %02u",settings().slot));
        for(unsigned i=0;i<6;++i) {
            int x=14+153*(i%3),y=44+99*(i/3);
            panel(x,y,146,90,i==row?0xff471972:navy,i==row?2:0);
            brand(i+1,x+73,y+37,116);
            label(x+73,y+76,fmt("%u CR",sponsor_budget(i+1)),18,i==row?gold:white);
        }
        footer("D-PAD    SPONSOR          X    CHOOSE CAR          O    BACK");
    }
    void description(const char *name,const char *copy,const std::string &status) {
        panel(280,39,156,151);
        // Original language strings vary from a few words to 100 characters.
        // Wrap using the actual glyph widths, leaving room for the launch state.
        std::array<std::string,9> lines;
        unsigned n=0;
        const std::string s=copy;
        for(size_t i=0;i<s.size();) {
            size_t end=s.find(' ',i);
            if(end==s.npos)end=s.size();
            auto word=s.substr(i,end-i);
            i=end+1;
            if(word.empty())continue;
            if(!lines[n].empty() && n+1<lines.size() &&
               width(lines[n].c_str(),15)+width(word.c_str(),15)+5>130)++n;
            if(!lines[n].empty())lines[n]+=' ';
            lines[n]+=word;
        }
        const int pitch=std::min(14u,86u/(n+1));
        const int y=105-((n+1)*pitch+19)/2;
        text(358,y,name,16,white,132);
        for(unsigned i=0;i<=n;++i)label(358,y+23+i*pitch,lines[i],pitch+1,white,130);
        label(358,171,status,14,ice,132);
    }
    void selection_strip(unsigned index,unsigned count) {
        strip(preview,157,114,192,142,dx);
        if(opening<.98f)return;
        int x=66,w=182;
        rect(x,177,w,6,0xff0a0303);
        rect(x+w*index/count,178,w/count,4,0xffebebeb);
        if(count>1)arrows(157,114,206);
    }
    void car_page() {
        const auto &c=cars[car];
        heading(trading?"CHANGE VEHICLE":"SELECT VEHICLE",career()?fmt("FUNDS   %u CR",funds()):"");
        const auto &group=vehicles.group();
        selection_strip(group.cursor,group.count);
        auto &badge=logo[c.category-1];
        image(badge,42,9,65,65,0xac000000);
        image(badge,39,6,65,65);
        const auto state=career()?fmt("%u CR",car_price(c.model)):fmt("%02u / %02u",group.cursor+1,group.count);
        description(c.name,c.description,state);
        panel(49,193,216,51,0xff000000,1);
        ratings(126,206,123,12,{c.stunt,c.grip,c.power});
        const unsigned start=vehicles.active==3?1:0;
        const unsigned rows=std::min(vehicles.count,3u);
        for(unsigned i=0;i<rows;++i) {
            const auto category=vehicles.groups[start+i].category;
            choice(358,201+8*(3-rows)+17*i,142,17,car_categories[category-1],category==c.category);
        }
        footer("LEFT / RIGHT   CAR      UP / DOWN   CLASS      X   SELECT      O   BACK");
    }
    void track_page() {
        const auto &t=tracks[track];
        heading(circuits.count>1?"SELECT TRACK":"TRACK PREVIEW");
        const bool trial=mode()==Mode::time_trial;
        if(!trial) {
            // Track page 4892A0. Reserve the four control rows under the image.
            strip(preview,157,101,166,122,int(dx));
            if(circuits.count>1)arrows(157,101,184);
            if(opening>=.98f) {
                rect(81,155,152,5,0xff0a0303);
                rect(81+152*circuits.cursor/circuits.count,156,152/circuits.count,3,white);
            }
            constexpr const char *lengths[]{"3 Laps (Short)","5 Laps (Medium)","9 Laps (Long)"};
            const unsigned n=exhibition.opponents-human_opponents();
            const bool full=human_opponents()==5;
            const std::string labels[]{multi?"CONFIRM TRACK":"RACE",lengths[exhibition.laps==9?2:exhibition.laps==5?1:0],
                full?"6 PLAYERS":fmt("Level: %s",difficulty[exhibition.difficulty]),
                n?fmt(n==1?"%u CPU Opponent":"%u CPU Opponents",n):
                    !multi?"NO Opponents":net::options.players==2?"HEAD TO HEAD":"NO CPU"};
            for(unsigned i=0;i<4;++i)
                choice(157,180+17*i+entry_offset(i,4,272),166,17,labels[i].c_str(),row==i,
                       full && i>=2,i!=0 && (!full || i==1));
        } else {
            selection_strip(circuits.cursor,circuits.count);
            button(157,217,168,22,"RACE",true);
        }
        description(t.name,t.description,trial?"TARGET  "+time_string(trial_target_ms(t.id)):
                    fmt("%02u / %02u",circuits.cursor+1,circuits.count));
        panel(280,196,156,41);
        text(358,210,cars[car].name,15,white,132);
        label(358,224,multi?fmt("%u PLAYERS MAX",net::options.players):titles[mode_index()],13,dim,132);
        footer(trial?"LEFT / RIGHT    TRACK           X    RACE           O    BACK":
            row?"UP / DOWN   OPTION      X   CHANGE      LEFT / RIGHT   TRACK      O   BACK":
            multi?"LEFT / RIGHT   TRACK      UP / DOWN   OPTIONS      X   SELECT      O   BACK":
                "LEFT / RIGHT   TRACK      UP / DOWN   OPTIONS      X   RACE      O   BACK");
    }
    void stunt_page() {
        heading("STUNT CHALLENGE","STUNT BOWL");
        strip(preview,130,129,218,162);
        text(130,227,"SKY HAWK",22,gold);
        panel(257,45,208,193);
        icon(12,361,85,70);
        text(361,137,"90 SEC   /   60000 PTS",20,gold,192);
        text(361,162,"Hold TRIANGLE in the air.",17,white,195);
        text(361,181,"Land to score points.",17,white,195);
        button(361,215,173,29,"START",true);
        footer("X    START           O    BACK");
    }
    void series_page() {
        const auto &s=series();
        heading(titles[mode_index()],fmt("ROUND   %02u / %02u",s.round,s.total));
        strip(preview,133,126,216,160);
        text(133,225,track_name(s.track),20,gold,222);
        const bool full=career() && !s.bonus;
        panel(257,45,207,191);
        if(full) {
            label(360,62,fmt("%u LAPS     %u PTS     %u CR",s.laps,s.points,s.credits),16,ice,199);
            text(360,86,cars[car].name,19,gold,195);
            const char *actions[]{s.round==1?"FIRST RACE":"NEXT RACE","MODIFY VEHICLE","CHANGE CAR","STANDINGS"};
            for(unsigned i=0;i<4;++i)menu_row(i,360,114+31*i,163,actions[i],26);
        } else {
            icon(s.bonus?5:1,360,89,75);
            label(360,143,s.bonus?"BONUS ROUND":s.needed==1?"FINISH FIRST":fmt("FINISH IN TOP %u",s.needed),20,gold,191);
            label(360,170,s.bonus?fmt("%u SECONDS",s.challenge_seconds):fmt("%u LAPS",s.laps),18);
            button(360,209,165,29,"START",true);
        }
        footer(full?"UP / DOWN   CHOOSE      X   SELECT      O   SAVE & BACK":
                    "X    START             O    SAVE & BACK");
    }
    void branch_page() {
        heading("ARCADE","CHOOSE A ROUTE");
        for(unsigned i=0;i<2;++i) {
            const unsigned id=arcade_branch(i);
            int x=125+i*230;
            if(row==i)rect(x-109,49,218,165,gold);
            strip(i?mini:preview,x,131,208,154);
            text(x,228,track_name(id),19,row==i?gold:white,213);
        }
        footer("LEFT / RIGHT   ROUTE          X    SELECT          O    SAVE & BACK");
    }
    void garage_page() {
        const auto &s=series();
        auto &g=workshop;
        g.tick(row,part_level);
        const auto &selected=g.rows[row];
        const unsigned k=selected.kind;
        const int delta=int(part_level)-int(s.parts[k]);
        const int cash=int(s.credits)-part_cost(k,part_level);
        // 453B50: each row centres its own fitted level. The same offset
        // then moves the whole grid so the candidate comes to the centre.
        constexpr int left=123,top=43,w=338,h=120,cx=left+w/2,cy=top+h/2,pitch=76;
        opening=approach_menu(opening,1,.005f);
        int half_w=8+int((w/2-8)*opening),half_h=8+int((h/2-8)*opening);
        sceGuScissor(cx-half_w,cy-half_h,2*half_w,2*half_h);
        sceGuTexWrap(GU_REPEAT,GU_REPEAT);
        image(inner,left,top,w,h,white,scroll_x*.5f,scroll_y*.5f,596,212);
        sceGuTexWrap(GU_CLAMP,GU_CLAMP);
        const int fitted=cx-int(g.x*pitch);
        rect(left,top,w,h,0x64000000);
        rect(fitted-37,top,74,h,0x67427b26);
        for(unsigned i=0;i<g.count;++i) {
            const auto &r=g.rows[i];
            const int y=cy+int((float(i)-g.y)*pitch);
            if(y+38<top || y-38>top+h)continue;
            for(unsigned level=r.low;level<=r.high;++level) {
                const int x=cx+int((float(level)-g.x-r.fitted)*pitch);
                if(x+38<left || x-38>left+w)continue;
                const auto n=r.tile+level-r.low;
                const float u=64*(n%8)+.5f,v=64*(n/8)+.5f;
                const bool current=i==row && level==part_level;
                if(current)rect(x-37,y-37,74,74,0x68000000);
                image(g.atlas,x-32,y-31,70,70,0x90000000,u,v,63,63);
                image(g.atlas,x-35,y-35,70,70,current?white:0xffe6e6e6,u,v,63,63);
                if(current)for(int side:{-37,37}) {
                    image(stats_sheet,x-37,y+side-3,74,6,white,59,0,1,15);
                    image(stats_sheet,x+side-3,y-37,6,74,white,52,7,15,1);
                }
            }
        }
        sceGuScissor(0,0,W,H);
        rim(cx-half_w-6,cy-half_h-6,2*half_w+12,2*half_h+12);
        rect(left+6,top+h-5,w-12,5,0xff150a08);
        const int step=(w-12)/int(selected.high-selected.low+1);
        rect(left+6+step*int(part_level-selected.low),top+h-4,step,3,white);
        rect(left+w-5,top+6,5,h-12,0xff150a08);
        rect(left+w-4,top+6+int(row)*(h-12)/int(g.count),3,(h-12)/int(g.count),white);
        heading("GARAGE (Vehicle Modification)");
        for(unsigned i=0;i<g.count;++i)
            choice(60-entry_offset(i,g.count,200),139+int(i)*18-int(g.count)*9,104,18,
                   catalogue_groups[g.rows[i].group].name,row==i);
        panel(116,172,352,72,0xff100a08);
        const unsigned alt=0xff807fff;
        const unsigned tint=delta?alt:dim;
        const auto &part=Workshop::part(selected,part_level);
        text(173,185,"Component",16,white,84);
        text(336,185,part.name,16,tint,239);
        text(173,201,"Price New",15,white,84);
        text(173,216,"Cash Balance",15,white,84);
        text(173,231,"Trade In",15,white,84);
        label(254,201,fmt("$ %u",part_price(k,part_level)),16,tint,74);
        label(254,216,fmt("$ %d",cash),16,cash<0?alt:dim,74);
        label(254,231,fmt("$ %u",part_trade_in(k)),16,dim,74);
        ratings(356,201,95,15,part_ratings(k,part_level));
        footer(cash<0?"Sorry, you do not have enough Credits to buy this Component.":
               delta>0?"Press X to Upgrade to this Component":
               delta<0?"Press X to Downgrade to this Component":
               "Press LEFT to Downgrade or RIGHT to Upgrade.");
    }
    void standings_page() {
        const auto &s=series();
        heading("STANDINGS",fmt("ROUND   %02u    /    %u PTS",after_race?result().round:s.round,s.points));
        panel(21,42,438,197);
        text(56,56,"POS",16,ice);text(180,56,"SPONSOR",16,ice);
        text(320,56,"WINS",16,ice);text(405,56,"POINTS",16,ice);
        for(unsigned i=0;i<6;++i) {
            const auto &line=s.standings[i];
            int y=81+28*i;
            bool player=line.sponsor==s.sponsor;
            if(player)rect(29,y-13,422,26,0xff97532e);
            unsigned color=player?gold:white;
            label(56,y,fmt("%u",i+1),18,color);
            brand(line.sponsor,113,y,50);
            text(200,y,line.sponsor>=1&&line.sponsor<=6?companies[line.sponsor-1]:"---",18,color,113);
            label(320,y,fmt("%u",line.wins),18,color);
            label(405,y,fmt("%u",line.points),18,color);
            if(player)text(259,y,"YOU",14,mint);
        }
        footer(after_race?"X    CONTINUE           O    MAIN MENU":"X    OK            O    BACK");
    }
    void results_page() {
        const auto &r=result();
        const bool stunt=r.track==25;
        const bool trial=mode()==Mode::time_trial;
        const auto &record=records(r.track);
        const char *title=r.completed?(trial?"TARGET BEATEN":stunt?"CHALLENGE COMPLETE":"SERIES COMPLETE"):
                         r.failed?"SERIES OVER":r.advanced && mode()==Mode::arcade?"QUALIFIED":"RESULTS";
        heading(title,track_name(r.track));
        panel(15,46,207,191);
        if(mode()==Mode::arcade && (r.failed || r.completed)) {
            if(trophy.w)image(trophy,71,49,96,96);
            else strip(preview,119,97,124,92);
            for(unsigned i=0;i<2;++i)image(mini[i],23+i*96,146,96,58,white,0,45,256,156);
        } else if(trial && !r.completed)icon(3,119,124,138);
        else if(trophy.w)image(trophy,41,49,154,154);
        else strip(preview,119,124,170,126);
        auto caption=stunt?fmt("%u POINTS",r.score):trial?std::string("TIME TRIAL"):fmt("PLACE %u",r.place);
        if(r.record)caption+="   /   NEW RECORD";
        label(118,216,caption,20,gold,193);
        panel(235,46,229,191);
        auto line=[&](int n,const char *label,const std::string &value) {
            int y=70+30*n;
            if(n&1)rect(243,y-14,213,28,0x684d3526);
            text(292,y,label,17,ice,103);
            text(400,y,value.c_str(),19,white,110);
        };
        if(stunt) {
            line(0,"SCORE",fmt("%u",r.score));
            line(1,"TIME",time_string(r.time_ms));
        } else if(trial) {
            line(0,"LAP",time_string(r.lap_ms));
            line(1,"TARGET",time_string(trial_target_ms(r.track)));
        } else {
            line(0,"RACE",time_string(r.time_ms));
            line(1,"BEST LAP",time_string(r.lap_ms));
        }
        if(career()) {
            line(2,"POINTS",fmt("+%u",r.points)); line(3,"PRIZE",fmt("%u CR",r.prize));
        } else if(trial) {
            int gap=int(r.lap_ms)-int(trial_target_ms(r.track));
            line(2,"GAP",std::string(gap<0?"-":"+")+(gap?time_string(unsigned(std::abs(gap))):"0:00.00"));
            line(3,"BEST",time_string(record.lap_ms));
        } else if(stunt) {
            line(2,"TARGET","60000");line(3,"BEST",fmt("%u",best_score(Mode::stunt)));
        } else if(mode()==Mode::arcade) {
            line(2,"POINTS",fmt("+%u",r.points));line(3,"TOTAL",fmt("%u",series().points));
        } else {
            line(2,"SCORE",fmt("%u",r.score));line(3,"WINS",fmt("%u",record.wins));
        }
        label(350,193,r.saved?"PROGRESS SAVED":"SAVE FAILED",16,r.saved?mint:coral);
        if(earned_count)label(350,217,fmt(earned_count==1?"%u NEW UNLOCK":"%u NEW UNLOCKS",earned_count),17,gold);
        else text(350,217,titles[mode_index()],17,gold);
        footer("X    CONTINUE            O    MAIN MENU");
    }
    void unlocks_page() {
        const unsigned n=prizes[earned];
        heading("UNLOCKED",fmt("%02u / %02u",earned+1,earned_count));
        strip(preview,240,128,228,170);
        icon(1,63,128,84);icon(1,417,128,84);
        text(240,230,n&128?track_name(n&127):cars[car_index(n)].name,21,gold);
        footer("X    CONTINUE            O    SKIP");
    }
    void launch_page() {
        heading(multi?"MULTI PLAYER":titles[mode_index()],"LOADING...");
        if(track_id()==25) {
            strip(mini,240,127,226,168);
            text(240,230,"STUNT BOWL",21,gold);
        } else {
            strip(mini,125,132,208,156);
            strip(preview,355,132,208,156);
            text(125,228,cars[car].name,19,white,212);
            text(355,228,track_title(),19,gold,214);
        }
        footer(multi?"HOLD START TO LEAVE THE RACE":"GET READY");
    }
    enum class Dialog { none,quit,replace,exchange,arcade } dialog{};
    void draw() {
        ++tick; ++age;
        sceGuStart(GU_DIRECT,list);
        bound=nullptr;
        sceGuClear(GU_COLOR_BUFFER_BIT);
        sceGuTexWrap(GU_REPEAT,GU_REPEAT);
        Image *paper=&backdrop;
        float vx=-.3f,vy=-.5f;
        switch(page) {
        case Page::boot:vx=.5f;vy=.3f;break;
        case Page::title:case Page::modes:case Page::options:case Page::controls:paper=&tile;vx=.3f;break;
        case Page::garage:case Page::collection:paper=&crimson;vy=.5f;break;
        case Page::sponsor:paper=&sponsor_tile;vx=.3f;break;
        case Page::unlocks:paper=&prize_tile;vx=-.4f;vy=.3f;break;
        case Page::records:paper=&record_tile;vx=-.4f;vy=.3f;break;
        case Page::slots:case Page::series:case Page::standings:paper=&inner;vx=.3f;break;
        case Page::results:if(mode()==Mode::arcade){paper=&inner;vx=.3f;}break;
        default:break;
        }
        scroll_x-=vx*(64.f/60);scroll_y-=vy*(64.f/60);
        if(scroll_x>=128)scroll_x-=128;
        if(scroll_y>=128)scroll_y-=128;
        if(scroll_x<0)scroll_x+=128;
        if(scroll_y<0)scroll_y+=128;
        image(*paper,0,0,W,H,white,scroll_x,scroll_y,W*480.f/H,480);
        sceGuTexWrap(GU_CLAMP,GU_CLAMP);
        switch(page) {
        case Page::boot: boot_page();break;
        case Page::title: title_page();break;
        case Page::network: network_page();break;
        case Page::lobby: network_lobby();break;
        case Page::net_result: network_result();break;
        case Page::modes: modes_page();break;
        case Page::options: options_page();break;
        case Page::name: name_page();break;
        case Page::controls: controls_page();break;
        case Page::collection: collection_page();break;
        case Page::records: records_page();break;
        case Page::slots: slots_page();break;
        case Page::sponsor: sponsor_page();break;
        case Page::vehicle: car_page();break;
        case Page::track: track_page();break;
        case Page::stunt: stunt_page();break;
        case Page::series: series_page();break;
        case Page::branch: branch_page();break;
        case Page::garage: garage_page();break;
        case Page::standings: standings_page();break;
        case Page::results: results_page();break;
        case Page::unlocks: unlocks_page();break;
        case Page::launch: launch_page();break;
        }
        if(dialog!=Dialog::none) {
            rect(0,0,W,H,0xb0000000);panel(56,81,368,110);
            const char *question=dialog==Dialog::quit?"QUIT STUNT GP?":
                dialog==Dialog::exchange?"TRADE IN YOUR CAR AND PARTS?":
                dialog==Dialog::arcade?"CONTINUE ARCADE?":"REPLACE THIS SEASON?";
            text(240,110,question,22,gold,350);
            button(161,151,140,28,dialog==Dialog::arcade?"X   CONTINUE":"X   YES",true);
            button(320,151,140,28,"O   CANCEL",false);
            if(dialog==Dialog::arcade)text(240,178,"SQUARE    NEW ARCADE",15);
        } else if(age<7 && page!=Page::launch) {
            rect(0,0,W,H,(7-age)*19u<<24);
        }
        dx=approach_menu(dx,0,.2f);dy=approach_menu(dy,0,.2f);
        sceGuFinish();sceGuSync(0,0);
        sceDisplayWaitVblankStart();
        buffer=unsigned(uintptr_t(sceGuSwapBuffers()));
    }

    void open_mode() {
        set_mode(modes[row]);
        switch(mode()) {
        case Mode::exhibition:exhibition={3,0,3};choose_car();break;
        case Mode::stunt:change(Page::stunt);break;
        case Mode::championship:change(Page::slots,settings().slot-1);break;
        case Mode::arcade:
            if(has_series())dialog=Dialog::arcade; else choose_car();
            break;
        default:choose_car();break;
        }
    }
    void open_slot(bool replace) {
        auto &s=settings();
        s.slot=row+1;
        if(!replace && resume_series()) {
            s.sponsor=series().sponsor;
            dirty=true;
            next_series();save();
        } else change(Page::sponsor,s.sponsor-1);
    }
    void accept_car() {
        auto id=cars[car].model;
        if(!car_available(id)) {note(car_unlocked(id)?"NOT ELIGIBLE FOR THIS MODE":"CAR LOCKED");return;}
        if(!selectable(car)) {note("NOT ENOUGH CREDITS");return;}
        if(multi) {
            net::select_car(id);
            change(Page::lobby,room_vehicle);
            return;
        }
        if(trading) {
            if(series().model!=id)dialog=Dialog::exchange;
            else next_series();
        } else if(tour()) {
            if(begin_series(id))next_series();else note("CANNOT START SERIES");
        } else {
            circuits=race_tracks(track);
            if(!circuits.count) {note("NO CIRCUIT AVAILABLE");return;}
            track=circuits.selected();
            change(Page::track);
        }
    }
    void resume_exhibition() {
        car=car_index(model_id());
        vehicles=race_cars(car,false,0);
        circuits=race_tracks(track_index(track_id()));
        if(!vehicles.count || !circuits.count){change(Page::modes,mode_index());return;}
        car=vehicles.selected();
        track=circuits.selected();
        change(Page::track);
    }
    void resume_or_main() {
        clear_result();after_race=false;
        if(tour() && resume_series())next_series();
        else if(mode()==Mode::exhibition)resume_exhibition();
        else change(Page::modes,mode_index());
    }
    void review() {
        if(career())change(Page::standings);
        else resume_or_main();
    }
    void adjust_option(int d) {
        auto &s=settings();
        if(row==0) {sgpaudio::mode=cycle(sgpaudio::mode,d,3);s.audio=sgpaudio::mode;music();}
        else if(row==1)s.fps=s.fps?0:30;
        else if(row==2)s.detail^=1;
        else return;
        dirty=true;
    }
    void accept() {
        switch(page) {
        case Page::boot:change(Page::title);break;
        case Page::title:
            tab=0;
            if(row==0)change(Page::modes,mode_index());
            else if(row==1)setup();
            else if(row==2)change(Page::collection);
            else if(row==3){tab=mode_index();change(Page::records);}
            else if(row==4)change(Page::options);
            else dialog=Dialog::quit;
            break;
        case Page::modes:open_mode();break;
        case Page::options:
            if(row<3)adjust_option(1);
            else if(row==3) {std::copy_n(settings().name,4,initials);change(Page::name);}
            else change(Page::controls);
            break;
        case Page::name:
            if(row==37)save_name();
            else if(row==36)erase_letter();
            else {
                if(next_letter>=3)next_letter=0;
                initials[next_letter++]=alphabet[row];
                if(next_letter==3)row=37;
            }
            break;
        case Page::controls:change(Page::options,4);break;
        case Page::slots:open_slot(false);break;
        case Page::sponsor:settings().sponsor=row+1;choose_car();break;
        case Page::vehicle:accept_car(); break;
        case Page::track:
            if(mode()==Mode::exhibition && row) {
                if(row==1)exhibition.laps=exhibition.laps==3?5:exhibition.laps==5?9:3;
                if(row==2)exhibition.difficulty=(exhibition.difficulty+1)%3;
                if(row==3)exhibition.opponents=exhibition.opponents==5?human_opponents():exhibition.opponents+1;
            } else if(track_available(tracks[track].id)) {
                if(multi) {
                    net::select_track(tracks[track].id,exhibition.laps,
                                      exhibition.opponents-human_opponents(),exhibition.difficulty);
                    change(Page::lobby,room_track);
                } else launch(tracks[track].id,cars[car].model);
            }
            else note(track_unlocked(tracks[track].id)?"NO TRIAL ON THIS TRACK":"TRACK LOCKED");
            break;
        case Page::stunt:launch(25,21);break;
        case Page::branch:
            if(choose_branch(row))next_series();
            else note("ROUTE UNAVAILABLE");
            break;
        case Page::series:
            if(!row)launch(series().track,series().model);
            else if(row==1) {
                if(workshop.open(assets))change(Page::garage);
                else note("NO MODIFIABLE COMPONENTS");
            }
            else if(row==2)choose_car(true);
            else change(Page::standings);
            break;
        case Page::garage: {
            const auto k=workshop.rows[row].kind;
            if(part_level!=series().parts[k]) {
                if(buy_part(k,part_level)) note("COMPONENT FITTED");
                else note("NOT ENOUGH CREDITS");
            }
            break;
        }
        case Page::results:
            if(earned_count)change(Page::unlocks);else review();
            break;
        case Page::unlocks:
            if(++earned<earned_count)refresh();else review();
            break;
        case Page::standings:
            if(after_race)resume_or_main();else change(Page::series,3);
            break;
        default:break;
        }
    }
    void back() {
        switch(page) {
        case Page::boot:change(Page::title);break;
        case Page::title: dialog=Dialog::quit;break;
        case Page::modes:change(Page::title);break;
        case Page::options:change(Page::title,4);save();break;
        case Page::name:change(Page::options,3);break;
        case Page::controls:change(Page::options,4);break;
        case Page::collection:change(Page::title,2);break;
        case Page::records:change(Page::title,3);break;
        case Page::sponsor:change(Page::slots,settings().slot-1);break;
        case Page::vehicle:
            if(multi) {
                car=car_index(net::race.model[net::race.local]);
                change(Page::lobby,room_vehicle);
            } else if(trading)change(Page::series,2);
            else if(career())change(Page::sponsor,settings().sponsor-1);
            else change(Page::modes,mode_index());
            break;
        case Page::track:
            if(multi) {
                const auto &r=net::race;
                track=track_index(r.track);
                exhibition={r.laps,r.skill,r.cpu+human_opponents()};
                change(Page::lobby,room_track);
            } else change(Page::vehicle);
            break;
        case Page::garage:change(Page::series,1);break;
        case Page::standings:
            if(!after_race){change(Page::series,3);break;}
            [[fallthrough]];
        case Page::results:clear_result();after_race=false;change(Page::title);break;
        case Page::unlocks:review();break;
        case Page::series: case Page::branch:
            change(Page::modes,mode_index());dirty=true;save();break;
        default:change(Page::modes,mode_index());break;
        }
    }
    void move(int h,int v,int trigger) {
        int d=v?v:h?h:trigger;
        switch(page) {
        case Page::title:case Page::modes:row=cycle(row,d,page==Page::title?6:5);slide=1;phase=0;break;
        case Page::options:if(v)row=cycle(row,v,5);else adjust_option(d);break;
        case Page::name:
            if(v) {
                unsigned x=row<36?row%8:row==36?4:6;
                unsigned y=cycle(row/8,v,5);
                row=y<4?y*8+x:x<4?32+x:36+(x-4)/2;
            } else row=row/8*8+cycle(row%8,d,row<32?8:6);
            break;
        case Page::collection: {
            if(v || trigger) {tab=cycle(tab,d,2+std::size(catalogue_groups));row=0;dx=0;}
            else {row=cycle(row,h,box_count());dx=h*154;}
            refresh();
            break;
        }
        case Page::records:
            if(v) {if(record_tracks.count)row=cycle(row,v,record_tracks.count);}
            else {tab=cycle(tab,d,5);load_records();}
            break;
        case Page::slots:row=cycle(row,v?v:4*d,8);break;
        case Page::sponsor:row=cycle(row,v?v*3:d,6);break;
        case Page::vehicle: {
            vehicles.step(d,v);
            if(car==vehicles.selected())break;
            mini.swap(preview);
            car=vehicles.selected();
            dx=v?0:d*192;dy=v*142;refresh();break;
        }
        case Page::track:
            if(v && mode()==Mode::exhibition){row=cycle(row,v,human_opponents()==5?2:4);break;}
            circuits.step(d);
            if(track==circuits.selected())break;
            mini.swap(preview);
            track=circuits.selected();dx=d*(mode()==Mode::time_trial?192:166);refresh();break;
        case Page::branch:row^=1;break;
        case Page::series:
            if(career() && !series().bonus)row=cycle(row,d,4);
            break;
        case Page::garage: {
            const auto &r=workshop.rows[row];
            notice_time=0;
            if(v) {
                row=std::clamp(int(row)+v,0,int(workshop.count)-1);
                part_level=series().parts[workshop.rows[row].kind];
            } else part_level=std::clamp(int(part_level)+d,int(r.low),int(r.high));
            break;
        }
        default:break;
        }
    }
    void event(unsigned keys) {
        if(!keys)return;
        sound_event(keys&PSP_CTRL_CIRCLE?52:(keys&okay)?53:51);
        if(page==Page::network){network_input(keys);return;}
        if(page==Page::lobby){lobby_input(keys);return;}
        if(page==Page::net_result) {
            if(keys&PSP_CTRL_CIRCLE){multi=false;change(Page::title,1);}
            else if(keys&okay)setup();
            return;
        }
        if(dialog!=Dialog::none) {
            auto chosen=dialog;
            if(keys&PSP_CTRL_CIRCLE) {dialog=Dialog::none;return;}
            if(chosen==Dialog::arcade && (keys&PSP_CTRL_SQUARE)) {
                dialog=Dialog::none;choose_car();return;
            }
            if(!(keys&okay))return;
            dialog=Dialog::none;
            if(chosen==Dialog::quit)exit=true;
            if(chosen==Dialog::replace)open_slot(true);
            if(chosen==Dialog::arcade)next_series();
            if(chosen==Dialog::exchange) {
                if(buy_car(cars[car].model))next_series();
                else note("TRADE UNAVAILABLE");
            }
            return;
        }
        if(keys&PSP_CTRL_CIRCLE)back();
        else if(page==Page::name && (keys&PSP_CTRL_START))save_name();
        else if(page==Page::name && (keys&PSP_CTRL_SQUARE))erase_letter();
        else if(keys&okay)accept();
        else if(page==Page::slots && keys&PSP_CTRL_SQUARE && slot_series(row+1).active)dialog=Dialog::replace;
        else {
            int h=(keys&PSP_CTRL_RIGHT)?1:(keys&PSP_CTRL_LEFT)?-1:0;
            int v=(keys&PSP_CTRL_UP)?-1:(keys&PSP_CTRL_DOWN)?1:0;
            int t=(keys&PSP_CTRL_RTRIGGER)?1:(keys&PSP_CTRL_LTRIGGER)?-1:0;
            if(h || v || t)move(h,v,t);
        }
    }
    unsigned input() {
        SceCtrlData pad{};
        if(sceCtrlPeekBufferPositive(&pad,1)<=0)return 0;
        unsigned now=pad.Buttons;
        if(pad.Lx<65)now|=PSP_CTRL_LEFT;
        if(pad.Lx>191)now|=PSP_CTRL_RIGHT;
        if(pad.Ly<65)now|=PSP_CTRL_UP;
        if(pad.Ly>191)now|=PSP_CTRL_DOWN;
        unsigned pressed=now&~held;
        if(now==held && now) {
            if (++hold_ticks>=22 && hold_ticks%7==0)
                pressed|=now&(PSP_CTRL_LEFT|PSP_CTRL_RIGHT|PSP_CTRL_UP|PSP_CTRL_DOWN);
        } else hold_ticks=0;
        held=now;
        return pressed;
    }

    bool run(bool returning) {
        start();
        // 44CD70 returns straight to the course selector after Exhibition.
        // The live table already showed the result. Keep the separate report
        // for an unsuccessful save so it cannot pass unnoticed.
        if(returning && (net::race.done || net::race.message[0])) {
            multi=true;change(Page::net_result);
        } else if(returning && mode()==Mode::exhibition && result().valid && result().saved) {
            clear_result();
            resume_exhibition();
        } else if(returning && result().valid) {
            after_race=true;
            change(Page::results);
        } else if(returning && tour() && resume_series())next_series();
        else if(returning && mode()==Mode::exhibition)resume_exhibition();
        else if(returning)change(Page::modes,mode_index());
        else change(Page::boot);
        SceCtrlData pad{};sceCtrlPeekBufferPositive(&pad,1);held=pad.Buttons;
        while(page!=Page::launch) {
            event(input());
            if(multi && (page==Page::lobby || page==Page::vehicle || page==Page::track))
                update_room();
            if(exit)return false;
            draw();
            if(page==Page::launch && net::active()) {
                // Race GU starts with buffer 0 for drawing, buffer 1 on screen.
                if(buffer)draw();
                net::load_stage("loading screen");
            }
        }
        return true;
    }
};
}
bool frontend(bool returning) {
    return std::make_unique<Menu>()->run(returning);
}
} // namespace sgpplay
