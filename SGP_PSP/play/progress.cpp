#include "progress.hpp"
#include "catalog.hpp"
#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstring>
#include <type_traits>
#if defined(__PSP__) || defined(__psp__)
#include <pspiofilemgr.h>
#elif defined(_WIN32)
#include <direct.h>
#else
#include <sys/stat.h>
#endif

namespace sgpplay {
namespace {
struct Limits { unsigned stock, low, high; };
struct Model { unsigned price, type, livery; Limits parts[11]; };
struct Part { unsigned price, livery, mass, first, count; };
struct Patch { unsigned index, bits; };
struct Sponsor { unsigned budget, livery; };
struct Prize { unsigned points, money, seconds, final_money; };
struct Round { unsigned track, laps; };
struct Node { unsigned laps, needed, track; };
struct Driver { unsigned char model, livery; signed char mode; unsigned char skill; };
#include "progress_data.inc"
constexpr char sponsors_names[][4]={"TGR","RLN","ITX","CAL","TTN","MYS"};
constexpr unsigned first_child[]={1,2,3,4,5,7,8,9,10,12,13,14}; // 437930
constexpr unsigned final_car[]={2,6,3,14,16,5}; // 4378C0
constexpr unsigned slot_count=8;
constexpr const char* default_folder="ms0:/PSP/SAVEDATA/SGPPSP01";

// Only scalar state goes on the card. The authored calendars, grids and
// assembled tuning words are rebuilt when loading, never trusted from disk.
struct Season {
    unsigned active, round, model, sponsor, credits, used, bonus;
    unsigned parts[11];
    Standing teams[6]; // player, followed by the other sponsors in source order
    char name[4];
};
struct Arcade {
    unsigned active, round, model, node, points, grid, branch, wins;
    char name[4];
};
struct Profile {
    Settings options;
    unsigned unlocked_cars, unlocked_tracks, routes, trials;
    unsigned score[5], furthest[5];
    Record records[5][26];
    Season slots[slot_count];
    Arcade arcade;
};
struct File {
    unsigned magic, version, length, checksum;
    Profile body;
};
static_assert(sizeof(unsigned)==4 && sizeof(Settings)==24 && std::is_trivially_copyable_v<File>);
constexpr unsigned magic=0x50504753, version=1;
char folder[384]="ms0:/PSP/SAVEDATA/SGPPSP01";
Profile profile{};
File buffer{}; // shared staging area, off the PSP game thread's stack
Series views[slot_count]{}, arcade_view{};
constexpr Series empty_series{};
constexpr Record empty_record{};
Mode current=Mode::exhibition;
Commit recent{};
bool primary_valid=false;

unsigned limit(unsigned kind) {return kind==6?3u:5u;}
const Part& component(unsigned kind,unsigned level) {
    const unsigned start=kind*5-(kind>6?2:0);
    return components[start+(level?level:limit(kind))-1];
}
unsigned cost(unsigned kind,unsigned level,unsigned sponsor,bool used) {
    const auto& p=component(kind,level);
    unsigned price=p.price;
    if(level) {
        if(used) price-=price*used_discount/100;
        if(sponsor && sponsors[sponsor-1].livery==p.livery) price-=price*sponsor_discount/100;
    }
    return price;
}
unsigned vehicle_cost(unsigned model,unsigned sponsor,const Season* owned=nullptr) {
    if(!model || model>20 || sponsor>6) return 0;
    const auto& car=models[model-1];
    unsigned price=car.price;
    if(owned && owned->used) price-=price*used_discount/100;
    for(unsigned k=0;k<11;k++) {
        const auto level=owned?owned->parts[k]:car.parts[k].stock;
        price+=cost(k,level,sponsor,owned && (owned->used & (2u<<k)));
    }
    return price;
}
// 436490 -> 4365D0 -> 43A4A0. The selector sequence matches carsetup.csv.
// Patches use the final tuning destinations to avoid copying the PC's
// intermediate configuration, UI, and material fields on every launch.
GridCar assemble(unsigned model,unsigned livery,const unsigned* parts,const char* name) {
    GridCar car{};
    if(!model || model>21) return car;
    car.model=model;
    car.livery=livery?livery:models[model-1].livery;
    std::memcpy(car.name,name,3);
    const auto* base=base_tuning[model-1];
    std::copy_n(base,64,car.tuning);
    car.tyre=base[64];
    float mass=std::bit_cast<float>(base[1]);
    for(unsigned k=0;k<11;k++) {
        const auto level=parts?parts[k]:models[model-1].parts[k].stock;
        const auto& p=component(k,level);
        mass+=std::bit_cast<float>(p.mass);
        if(!level) continue;
        for(unsigned j=0;j<p.count;j++) {
            const auto& patch=overrides[p.first+j];
            if(patch.index==64) car.tyre=patch.bits;
            else car.tuning[patch.index]=patch.bits;
        }
    }
    car.tuning[1]=std::bit_cast<unsigned>(mass);
    return car;
}
GridCar opponent(const Driver& driver,unsigned index,unsigned sponsor=0) {
    const char cpu[]={'C','P',char('1'+index),0};
    auto car=assemble(driver.model,sponsor?sponsors[sponsor-1].livery:driver.livery,
                      nullptr,sponsor?sponsors_names[sponsor-1]:cpu);
    car.ai_skill=driver.skill;
    car.ai_mode=unsigned(driver.mode);
    return car;
}
unsigned slot_index() {return std::clamp(settings().slot,1u,slot_count)-1;}
void build_season(unsigned index) {
    const auto& saved=profile.slots[index];
    auto& view=views[index];
    view={};
    if(!saved.round) return;
    view.active=saved.active;
    view.model=saved.model;
    view.round=saved.round;
    view.total=std::max(20u,saved.round);
    view.track=rounds[saved.round-1].track;
    view.laps=rounds[saved.round-1].laps;
    view.credits=saved.credits;
    view.sponsor=saved.sponsor;
    view.grid=saved.teams[0].grid;
    view.points=saved.teams[0].points;
    view.wins=saved.teams[0].wins;
    std::copy_n(saved.parts,11,view.parts);
    std::copy_n(saved.teams,6,view.standings);
    // 44BE80 breaks ties on wins and then on last race position.
    std::sort(view.standings,view.standings+6,[](const Standing& a,const Standing& b) {
        if(a.points!=b.points) return a.points>b.points;
        if(a.wins!=b.wins) return a.wins>b.wins;
        return a.grid>b.grid;
    });
    for(unsigned i=0;i<6;i++) if(view.standings[i].sponsor==saved.sponsor) view.rank=i+1;
    if(saved.bonus) {
        view.bonus=true;
        view.model=21;
        view.track=25;
        view.grid=view.laps=1;
        view.challenge_seconds=prizes[view.rank-1].seconds;
        view.roster[0]=assemble(21,8,nullptr,saved.name);
        return;
    }
    view.roster[view.grid-1]=assemble(saved.model,sponsors[saved.sponsor-1].livery,saved.parts,saved.name);
    for(unsigned i=0;i<5;i++) {
        const auto& team=saved.teams[i+1];
        view.roster[team.grid-1]=opponent(campaign_ai[(view.round-1)*5+i],i,team.sponsor);
    }
}
void build_arcade() {
    auto& v=arcade_view;
    v={};
    const auto& a=profile.arcade;
    if(!a.node) return;
    const auto& node=nodes[a.node-1];
    v.active=a.active;
    v.model=a.model;
    v.track=node.track;
    v.laps=node.laps;
    v.needed=node.needed;
    v.branch=a.branch;
    v.round=a.round;
    v.total=4;
    v.points=a.points;
    v.wins=a.wins;
    v.grid=a.grid;
    v.roster[a.grid-1]=assemble(a.model,0,nullptr,a.name);
    for(unsigned i=0,j=0;i<6;i++) if(i+1!=a.grid) {
        v.roster[i]=opponent(arcade_ai[(a.node-1)*5+j],j);
        ++j;
    }
}
bool is_bonus_round(unsigned round) {
    for(auto number:bonus_rounds) if(round==number) return true;
    return false;
}
bool valid(const Profile& p) {
    const auto& o=p.options;
    if(o.detail>1 || (o.fps && o.fps!=30))return false;
    if(o.slot<1 || o.slot>slot_count || !o.sponsor || o.sponsor>6 || o.difficulty>2 || o.audio>2 || o.name[3]) return false;
    for(const auto& s:p.slots) {
        if(!s.round && !s.active) continue;
        if(!s.round || s.round>21 || !s.model || s.model>20 || !s.sponsor || s.sponsor>6 ||
           s.name[3] || s.teams[0].sponsor!=s.sponsor || (s.bonus && !is_bonus_round(s.round))) return false;
        unsigned grids=0,teams=0;
        for(auto& row:s.teams) {
            if(row.grid<1 || row.grid>6 || row.sponsor<1 || row.sponsor>6) return false;
            grids|=1u<<row.grid;
            teams|=1u<<row.sponsor;
        }
        if(grids!=126 || teams!=126) return false;
        for(unsigned k=0;k<11;k++) if(s.parts[k]>limit(k)) return false;
    }
    auto& a=p.arcade;
    return (!a.active && !a.node) || (a.node>=1 && a.node<=18 && a.grid>=1 && a.grid<=6 &&
           a.model>=1 && a.model<=20 && a.round>=1 && a.round<=4 && (!a.branch || a.node>=7) && !a.name[3]);
}
unsigned checksum(const Profile& p) {
    const auto* bytes=reinterpret_cast<const unsigned char*>(&p);
    unsigned sum=2166136261u;
    for(unsigned i=0;i<sizeof(p);i++) sum=(sum^bytes[i])*16777619u;
    return sum;
}
struct Path {
    char name[400];
    Path(const char* ext) {std::snprintf(name,sizeof(name),"%s/profile.%s",folder,ext);}
};
void create_folder() {
#if defined(__PSP__) || defined(__psp__)
    if(std::strcmp(folder,default_folder)==0) sceIoMkdir("ms0:/PSP/SAVEDATA",0777);
    sceIoMkdir(folder,0777);
#elif defined(_WIN32)
    _mkdir(folder);
#else
    mkdir(folder,0777);
#endif
}
bool read_file(const Path& path) {
    std::FILE* file=std::fopen(path.name,"rb");
    if(!file) return false;
    const bool full=std::fread(&buffer,sizeof(buffer),1,file)==1 && std::fgetc(file)==EOF && !std::ferror(file);
    std::fclose(file);
    return full && buffer.magic==magic && buffer.version==version && buffer.length==sizeof(Profile)
        && buffer.checksum==checksum(buffer.body) && valid(buffer.body);
}
} // namespace

const char* profile_folder() {return folder;}
void prepare_profile_folder() {if(*folder)create_folder();}
void set_save_folder(const char* path) {
    if(!path) path=default_folder;
    if(std::strlen(path)>=sizeof(folder)) folder[0]=0;
    else std::strcpy(folder,path);
    primary_valid=false;
}
void load_progress() {
    current=Mode::exhibition;
    recent={};
    primary_valid=folder[0] && read_file("dat");
    if(primary_valid || (folder[0] && (read_file("tmp") || read_file("bak")))) {
        profile=buffer.body;
    } else {
        profile={};
        for(const auto& c:cars) if(!c.locked) profile.unlocked_cars|=1u<<c.model;
        for(const auto& t:tracks) if(!t.locked) profile.unlocked_tracks|=1u<<t.id;
    }
    for(unsigned i=0;i<slot_count;i++) build_season(i);
    build_arcade();
}
bool save_progress() {
    if(!folder[0] || !valid(profile)) return false;
    create_folder();
    const Path main("dat"), copy("bak"), tmp("tmp");
    buffer={magic,version,sizeof(Profile),checksum(profile),profile};
    auto* out=std::fopen(tmp.name,"wb");
    if(!out) return false;
    const bool written=std::fwrite(&buffer,sizeof(buffer),1,out)==1 && std::fflush(out)==0;
    if(std::fclose(out)!=0 || !written || !read_file(tmp)) return false;
    // Never rotate a broken primary over a valid backup. A complete tmp can
    // also be recovered after power loss in the gap between the two renames.
    if(primary_valid && read_file(main)) {
        std::remove(copy.name);
        if(std::rename(main.name,copy.name)!=0) return false;
    } else {
        // A bad main is not allowed to displace the last known good backup.
        // If neither copy reads back, keep the old bytes for manual recovery.
        auto* existing=std::fopen(main.name,"rb");
        if(existing) {
            std::fclose(existing);
            if(read_file(copy)) std::remove(main.name);
            else if(std::rename(main.name,Path("bad").name)!=0) return false;
        }
    }
    primary_valid=std::rename(tmp.name,main.name)==0;
    return primary_valid;
}
Settings& settings() {return profile.options;}
Mode mode() {return current;}
void set_mode(Mode value) {current=value;}
bool car_unlocked(unsigned model) {return model && model<=20 && (profile.unlocked_cars & (1u<<model));}
bool track_unlocked(unsigned id) {return id && id<=24 && (profile.unlocked_tracks & (1u<<id));}
bool car_available(unsigned model) {
    if(current==Mode::stunt) return model==21;
    if(!car_unlocked(model)) return false;
    const auto type=models[model-1].type;
    switch(current) { // source_selection_data.cpp 437230
    case Mode::arcade: return type==1 || type==2;
    case Mode::time_trial: return type==2 || type==3;
    case Mode::championship: return type==1 || type==2 || type==3 || type==6;
    default: return true;
    }
}
bool track_available(unsigned id) {
    if(current==Mode::stunt) return id==25;
    return track_unlocked(id) && (current!=Mode::time_trial || reference_ticks[id]);
}
GridCar stock_car(unsigned model,unsigned livery) {return assemble(model,livery,nullptr,settings().name);}
Series exhibition_grid(unsigned model) {
    Series grid{};
    if(!model || model>20) return grid;
    const unsigned opponents=std::min(exhibition.opponents,5u);
    grid.grid=opponents+1;
    grid.model=model;
    grid.roster[opponents]=stock_car(model);
    const unsigned skill=exhibition.laps?exhibition.difficulty:settings().difficulty;
    unsigned at=((model-1)*3+std::min(skill,2u))*5;
    for(unsigned i=0;i<opponents;i++) grid.roster[opponents-1-i]=opponent(practice_ai[at+i],i);
    return grid;
}
const Series& slot_series(unsigned slot) {return slot && slot<=slot_count?views[slot-1]:empty_series;}
const Series& series() {
    if(current==Mode::arcade) return arcade_view;
    if(current==Mode::championship) return views[slot_index()];
    return empty_series;
}
bool has_series() {return series().active;}
bool resume_series() {
    if(!has_series()) return false;
    if(current==Mode::championship) settings().sponsor=series().sponsor;
    return true;
}
unsigned campaign_track(unsigned round) {return round && round<=21?rounds[round-1].track:0;}
unsigned sponsor_budget(unsigned sponsor) {return sponsor && sponsor<=6?sponsors[sponsor-1].budget:0;}
unsigned car_price(unsigned model) {return vehicle_cost(model,settings().sponsor);}
namespace {
void fit_stock(Season& s,unsigned model) {
    s.model=model;
    s.used=0;
    for(unsigned k=0;k<11;k++) s.parts[k]=models[model-1].parts[k].stock;
}
}
bool begin_series(unsigned model) {
    if(!car_available(model)) return false;
    if(current==Mode::arcade) {
        unsigned node=0;
        for(const auto& c:cars) if(c.model==model) node=c.category==1?16:c.category==3?18:17;
        if(!node) return false;
        auto& a=profile.arcade;
        a={1,1,model,node,0,6,0,0,{}};
        std::memcpy(a.name,settings().name,3);
        build_arcade();
    } else if(current==Mode::championship) {
        const auto sponsor=settings().sponsor, budget=sponsor_budget(sponsor), price=car_price(model);
        if(!budget || price>budget) return false;
        auto& s=profile.slots[slot_index()];
        s={};
        s.active=s.round=1;
        s.sponsor=sponsor;
        s.credits=budget-price;
        std::memcpy(s.name,settings().name,3);
        fit_stock(s,model);
        s.teams[0]={sponsor,0,0,6};
        for(unsigned i=1;i<=5;i++) s.teams[i]={i>=sponsor?i+1:i,0,0,i};
        build_season(slot_index());
    } else return false;
    clear_result();
    save_progress();
    return true;
}
unsigned arcade_branch(unsigned choice) {
    const auto& a=profile.arcade;
    if(current!=Mode::arcade || !a.active || !a.branch || choice>1) return 0;
    return nodes[first_child[a.node-7]+choice-1].track;
}
bool choose_branch(unsigned choice) {
    if(!arcade_branch(choice)) return false;
    auto& a=profile.arcade;
    profile.routes|=1u<<(2*(a.node-7)+choice);
    a.node=first_child[a.node-7]+choice;
    ++a.round;
    a.branch=0;
    build_arcade();
    save_progress();
    return true;
}
unsigned garage_value() {
    if(current!=Mode::championship || !has_series()) return 0;
    const auto& s=profile.slots[slot_index()];
    return vehicle_cost(s.model,s.sponsor,&s);
}
bool buy_car(unsigned model) {
    if(current!=Mode::championship || !has_series() || series().bonus || !car_available(model)) return false;
    auto& s=profile.slots[slot_index()];
    unsigned funds=s.credits+garage_value(), price=vehicle_cost(model,s.sponsor);
    if(model==s.model || price>funds) return false;
    s.credits=funds-price;
    fit_stock(s,model);
    build_season(slot_index());
    save_progress();
    return true;
}
const char* part_name(unsigned kind) {return kind<11?part_names[kind]:"";}
unsigned part_min(unsigned kind) {
    return kind<11 && series().parts[kind]?models[series().model-1].parts[kind].low:0;
}
unsigned part_max(unsigned kind) {
    return kind<11 && series().parts[kind]?models[series().model-1].parts[kind].high:0;
}
unsigned part_price(unsigned kind,unsigned level) {
    if(kind>=11 || level>limit(kind)) return 0;
    return cost(kind,level,series().sponsor,false);
}
unsigned part_trade_in(unsigned kind) {
    if(kind>=11 || current!=Mode::championship || !has_series()) return 0;
    const auto& s=profile.slots[slot_index()];
    return cost(kind,s.parts[kind],s.sponsor,s.used&(2u<<kind));
}
int part_cost(unsigned kind,unsigned level) {
    if(kind>=11 || level>limit(kind) || current!=Mode::championship || !has_series()) return 0;
    if(series().parts[kind]==level) return 0;
    return int(part_price(kind,level))-int(part_trade_in(kind));
}
std::array<unsigned,3> part_ratings(unsigned kind,unsigned preview) {
    // Vita 453680 previews a single replacement over *all* fitted components.
    const auto &s=series();
    if(current!=Mode::championship || !s.model || s.model>20) return {};
    const auto fitted=[&](unsigned k) {
        const unsigned level=k==kind?preview:s.parts[k];
        return level?level:limit(k);
    };
    constexpr unsigned base[][3]={{15,40,5},{40,20,10},{25,15,30}};
    const auto &v=base[rating_class[s.model-1]-1];
    const auto motor=fitted(0)+fitted(10),boost=fitted(8);
    return {v[0]+2*(motor+4*boost),v[1]+2*(fitted(9)+3*(6-fitted(2))+2*fitted(3)),
            v[2]+6*boost+4*motor};
}
bool buy_part(unsigned kind,unsigned level) {
    // 453680 only offers fitted components whose range contains a choice.
    if(current!=Mode::championship || !has_series() || series().bonus || kind>=11 ||
       !level || part_min(kind)>=part_max(kind) || level<part_min(kind) || level>part_max(kind)) return false;
    auto& s=profile.slots[slot_index()];
    const int price=part_cost(kind,level);
    if(level==s.parts[kind] || price>int(s.credits)) return false;
    s.credits=unsigned(int(s.credits)-price);
    s.parts[kind]=level;
    s.used&=~(2u<<kind);
    build_season(slot_index());
    save_progress();
    return true;
}
const Record& records(Mode m,unsigned track) {
    return track<=25?profile.records[unsigned(m)][track]:empty_record;
}
const Record& records(unsigned track) {return records(current,track);}
unsigned best_score(Mode m) {return profile.score[unsigned(m)];}
unsigned best_round(Mode m) {return profile.furthest[unsigned(m)];}
unsigned trial_target_ms(unsigned track) {
    // capture_finish also truncates. A tied tick must not count as a win.
    return track<=24?reference_ticks[track]*1000/60:0;
}
const Commit& result() {return recent;}
void clear_result() {recent={};}
namespace {
void unlock_car(unsigned model) {profile.unlocked_cars|=1u<<model;}
unsigned update_records(const Result& r) {
    auto& rec=profile.records[unsigned(current)][r.track];
    unsigned improved=0;
    if(r.time_ms && (!rec.time_ms || rec.time_ms>r.time_ms)) {rec.time_ms=r.time_ms; improved|=1;}
    if(r.lap_ms && (!rec.lap_ms || rec.lap_ms>r.lap_ms)) {rec.lap_ms=r.lap_ms; improved|=2;}
    if(r.speed>rec.speed) {rec.speed=r.speed; improved|=4;}
    if(r.score>rec.score) {rec.score=r.score; improved|=8;}
    if(r.place==1 && r.track!=25 && current!=Mode::time_trial) ++rec.wins;
    return improved;
}
void update_score(unsigned value) {
    auto& score=profile.score[unsigned(current)];
    score=std::max(value,score);
}
void finish_arcade(unsigned improved) {
    auto& a=profile.arcade;
    const auto& node=nodes[a.node-1];
    recent.points=arcade_prizes[recent.place-1]+recent.score;
    // 459A00: record beats field-best, which beats no medal.
    for(unsigned bit=1;bit<=8;bit*=2) {
        recent.points+=medals[(improved&bit)?2:(recent.best_mask&bit)?1:0];
    }
    a.points+=recent.points;
    a.grid=7-recent.place;
    if(recent.place==1) {
        ++a.wins;
        profile.unlocked_tracks|=1u<<node.track;
        if(a.node<=6) unlock_car(final_car[a.node-1]);
    }
    recent.failed=recent.place>node.needed;
    recent.completed=!recent.failed && node.needed==1;
    a.active=a.branch=recent.advanced=!recent.failed && !recent.completed;
    if(!a.active) {
        update_score(a.points);
        bool complete=profile.routes==0xffffff;
        for(const auto& n:nodes) if(!track_unlocked(n.track)) complete=false;
        if(complete) {unlock_car(12);unlock_car(13);unlock_car(17);}
    }
    build_arcade();
}
void finish_trial(bool already_won) {
    const unsigned target=trial_target_ms(recent.track);
    if(target && recent.lap_ms && recent.lap_ms<target) {
        if(!already_won) ++profile.records[unsigned(current)][recent.track].wins;
        profile.trials|=1u<<recent.track;
        unlock_car(19);
        bool all=true;
        for(unsigned id=1;id<=24;id++)
            if(reference_ticks[id] && !(profile.trials & (1u<<id))) all=false;
        if(all) unlock_car(20);
        recent.completed=true;
    }
}
void finish_season() {
    const auto index=slot_index();
    auto& s=profile.slots[index];
    if(s.bonus) {
        recent.prize=recent.score;
        s.credits+=recent.prize;
        s.bonus=0;
        recent.advanced=true;
        build_season(index);
        return;
    }
    const bool final=s.round==21;
    const auto& prize=prizes[recent.place-1];
    recent.prize=recent.score+(final?prize.final_money:prize.money);
    recent.points=prize.points*(final?3:1);
    s.credits+=recent.prize;
    s.used=0xfff; // 44BF10: all currently installed parts are used after the race
    for(unsigned i=0;i<6;i++) {
        auto& row=s.teams[i];
        const auto place=recent.places[row.grid-1];
        if(!final || !i) {
            row.points+=prizes[place-1].points*(final?3:1);
            if(place==1) ++row.wins;
        }
        row.grid=7-place;
    }
    if(final) unlock_car(recent.place==1?18:17);
    if(s.round==20) build_season(index);
    if(final || (s.round==20 && views[index].rank!=1)) {
        s.active=0;
        recent.completed=true;
        update_score(s.teams[0].points);
    } else {
        ++s.round;
        s.bonus=is_bonus_round(s.round); // 44C0A0 increments before the test
        recent.advanced=true;
    }
    build_season(index);
}
bool valid_finish(const Result& r) {
    if(current==Mode::stunt || (current==Mode::championship && series().active && series().bonus))
        return r.track==25 && r.model==21;
    if(!r.track || r.track>24 || !r.model || r.model>20) return false;
    if(current==Mode::time_trial) return trial_target_ms(r.track) && r.lap_ms;
    if(!r.place || r.place>6) return false;
    if(current==Mode::exhibition) return true;
    const auto& v=series();
    if(!v.active || v.branch || r.model!=v.model || r.track!=v.track) return false;
    if(current==Mode::championship) {
        unsigned seen=0;
        for(unsigned place:r.places) {
            if(!place || place>6) return false;
            seen|=1u<<place;
        }
        if(seen!=126 || r.places[v.grid-1]!=r.place) return false;
    }
    return true;
}
} // namespace
Commit finish_race(const Result& r,bool continuing_trial) {
    if(!valid_finish(r)) return {};
    const auto old_cars=profile.unlocked_cars, old_tracks=profile.unlocked_tracks;
    // A continuous time trial has one result. Preserve earlier unlocks
    // without adding a victory for every successive personal best.
    const auto prior=continuing_trial && current==Mode::time_trial &&
                     recent.valid && recent.track==r.track ? recent : Commit{};
    recent={};
    static_cast<Result&>(recent)=r;
    recent.valid=true;
    recent.round=series().round;
    const auto improved=update_records(r);
    recent.record=improved!=0;
    auto& furthest=profile.furthest[unsigned(current)];
    if(!series().bonus) furthest=std::max(furthest,recent.round);
    switch(current) {
    case Mode::arcade: finish_arcade(improved); break;
    case Mode::championship: finish_season(); break;
    case Mode::time_trial: finish_trial(prior.completed); recent.record=(improved&2)!=0; break;
    case Mode::stunt:
        recent.record=(improved&8)!=0;
        recent.completed=r.score>=stunt_threshold;
        if(recent.completed) unlock_car(18);
        update_score(r.score);
        break;
    case Mode::exhibition: update_score(r.score); break;
    }
    recent.new_cars=prior.new_cars|(profile.unlocked_cars&~old_cars);
    recent.new_tracks=prior.new_tracks|(profile.unlocked_tracks&~old_tracks);
    recent.saved=save_progress();
    return recent;
}
} // namespace sgpplay
