// SGPN v5 Ad Hoc, v4 UDP. Each PSP owns its car, the host also owns the CPU
// cars and the classification. Remote cars are corrected from snapshots.
// There is no shared simulation clock, controller stream or per-step barrier.
#include "network.hpp"
#include "link.hpp"
#include "drivers.hpp"
#include "snapshot.hpp"
#include "sgn/playable_driver.hpp"
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspiofilemgr.h>
#include <malloc.h>
#include <reent.h>
#include <algorithm>
#include <bit>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace sgpplay::net {
using sgn::retail::RaceSessionState;
namespace {
using u8=std::uint8_t;
using u32=std::uint32_t;
enum Kind : u8 { hello=1, ready, drive, finish, leave, occupied };
constexpr unsigned seats=6, locked=1, confirmed=2;
// SGPN v5 only on Ad Hoc. UDP and the relay keep the v4 wire format.
unsigned protocol() {return options.link==adhoc?5u:4u;}
constexpr unsigned horizon=12; // Never project velocity more than 200 ms.
struct Result {
    u32 line{},ms{},best{},place{};
};
struct Row {
    snapshot::Car car{};
    Result result{};
};
// Little-endian, see relay.py. Guest: one row. Host: one row per car,
// including CPU. The largest datagram fits in a single ordinary UDP frame.
struct Packet {
    char magic[4]={'S','G','P','N'};
    u8 version=protocol(),kind{},side{},players{};
    u32 room{},sender{},host{};
    // Byte 27 was reserved. The host repeats the full replacement mask
    // so a lost datagram cannot leave anyone waiting for an absent driver.
    u8 car{},track{},laps{},cpu{},skill{},smooth{},flags{},bots{};
    u32 tick{},signature{},id[seats]{};
    u8 model[seats]{},padding[2]{};
    Row rows[seats]{};
};
constexpr unsigned header=offsetof(Packet,rows);
static_assert(header==68 && offsetof(snapshot::Car,tick)==0 && sizeof(Row)==160 && sizeof(Packet)==1028);
// Only the original host distributes addresses, after the roster locks.
// HELLO and READY have no car rows, so reuse their empty payload.
bool has_routes(const Packet &p) {
    return p.version==5 && !p.side && p.players>=3 && (p.flags&locked) &&
           (p.kind==hello || p.kind==ready);
}
unsigned size(const Packet &p) {
    if(has_routes(p))return header+sizeof(sgplink::Routes);
    const unsigned rows=p.sender==p.host?p.players+p.cpu:1u;
    return header+((p.kind==drive || p.kind==finish)?rows*sizeof(Row):0);
}
struct Seat {
    unsigned id{},last{},arrived{};
    bool acknowledged{},loaded{},ended{},chosen{},awaiting{};
    unsigned sequence{};
    Row row{};
    // Future samples are common during emulation stalls. Use the closest
    // past one when possible instead of displaying a car ahead of its time.
    snapshot::Car earlier[8]{};
    unsigned head{};
    const snapshot::Car &at(unsigned tick) const {
        const auto *v=&row.car;
        for(unsigned n=1;n<=8 && v->tick>tick;++n) {
            const auto &previous=earlier[(head-n)&7];
            if(!previous.tick)break;
            v=&previous;
        }
        return *v;
    }
};
struct Metrics {
    unsigned remote{},moved{},updates{},applied{},stale{},invalid{},gap{},predicted{},held{};
};
struct Connection {
    bool open{},ready{},matched{},launched{},driving{},stop{},verified{};
    unsigned start{},sent{},matched_time{},my{},car{},tick{},waiting_since{},started{};
    unsigned tx{},rx{},errors{},waits{},first_finish{},quit_start{},end_tick{},signature{};
    unsigned extra{},rtt=120;
    unsigned revision{},sequence=1,all_since{},departed[12]{},removed{};
    bool willing{},busy{};
    // Seats never move during a race. Apply changes between physics steps.
    unsigned pending{},replaced{};
    unsigned leader{},changed{};
    bool routed{},connected{},solo{};
    sgplink::Routes routes{};
    Seat seats[6]{};
    Metrics stats{};
} c;
unsigned grid() {return race.players+race.cpu;}
bool leading() {return race.local==c.leader;}
unsigned survivors(unsigned bots) {return ((1u<<race.players)-1u)&~bots;}
bool human(unsigned index) {return index<race.players && !(race.bots&(1u<<index));}
bool owner(unsigned index) {return index==race.local || (leading() && !human(index));}
bool can_replace() {
    if(!c.driving || !c.tick || c.end_tick || c.solo)return false;
    // Either of the last two drivers can finish locally, on any transport.
    // A replacement leader only needs peer routes if other humans remain.
    if(std::popcount(survivors(race.bots))==2)return true;
    return leading() || (c.routed && (!c.leader || c.connected));
}
void (*write_log)(const char*);
template<class... T> void log(const char *format,T... args) {
    char msg[384];std::snprintf(msg,sizeof msg,format,args...);write_log(msg);
}
unsigned now() {return sceKernelGetSystemTimeLow();}
void list(char *out,unsigned length,const unsigned *items) {
    std::size_t n=0;
    for(unsigned i=0;i<race.players && n<length;++i)
        n+=std::snprintf(out+n,length-n,"%s%u",i?",":"",items[i]);
}
void fail(const char *why) {
    if(c.stop)return;
    std::snprintf(race.message,sizeof race.message,"%s",why);
    log("NET stop=%s tick=%u",race.message,c.tick);
    c.stop=true;
}
void link_error() {
    // A physical radio can report an error before the silence timer runs.
    // Defer controller changes until the next simulation step.
    const unsigned peers=survivors(race.bots)&~(1u<<race.local);
    if(!c.stop && can_replace() && std::has_single_bit(peers)) {
        log("NET peer lost=%s tick=%u",sgplink::status(),c.tick);
        c.pending|=peers;
        c.ready=false;
    } else fail(sgplink::status());
}
void send_now(const Packet &p) {
    if(sgplink::send(&p,size(p)))++c.tx;
    else {++c.errors;link_error();}
}
void transmit(Kind kind) {
    if(!c.ready)return;
    Packet p;
    p.kind=kind;p.side=race.local;p.players=race.players;
    p.room=options.room;p.sender=c.my;p.host=c.seats[c.leader].id;
    p.car=c.car;
    if(leading()) {
        if(kind==drive || kind==finish || kind==leave)p.bots=race.bots;
        p.track=race.track;p.laps=race.laps;p.cpu=race.cpu;p.skill=race.skill;p.smooth=race.smooth;
        p.flags=(c.matched?locked:0) | (c.verified?confirmed:0);
        for(unsigned i=0;i<race.players;++i) {
            p.id[i]=c.seats[i].id;p.model[i]=race.model[i];
        }
    }
    if(kind==hello) {
        p.tick=c.revision;
        if(options.host) {
            for(unsigned i=0;i<race.players;++i)
                if(c.seats[i].chosen)p.flags|=4u<<i;
        } else {
            p.signature=c.sequence;
            if(c.willing)p.flags=4;
        }
    }
    if(kind==drive || kind==finish) {
        p.tick=c.seats[race.local].row.car.tick;
        if(kind==finish)p.signature=c.signature;
        for(unsigned row=0;row<(leading()?grid():1u);++row)
            p.rows[row]=c.seats[leading()?row:race.local].row;
    }
    if(has_routes(p))std::memcpy(reinterpret_cast<u8*>(&p)+header,&c.routes,sizeof c.routes);
    c.sent=now();
    send_now(p);
}
bool all_guests(bool Seat::*field) {
    for(unsigned i=c.leader+1;i<race.players;++i)
        if(human(i) && !(c.seats[i].*field))return false;
    return true;
}
void match() {
    if(c.matched)return;
    if(options.link==adhoc && options.host && race.players>=3) {
        if(!sgplink::export_routes(c.routes,race.players)) {fail("AD HOC ROSTER");return;}
        c.routed=true;
    }
    c.matched=true;c.matched_time=now();
    char cars[32]{};
    list(cars,sizeof cars,race.model);
    log("NET match host=%u local=%u players=%u track=%u cars=%s cpu=%u laps=%u smooth=%u",
        unsigned(options.host),race.local,race.players,race.track,cars,race.cpu,race.laps,race.smooth);
}
// HELLO carries the host's roster/settings revision in tick. A guest
// acknowledges that revision and numbers its own edits with signature.
// These fields have their normal simulation meaning after the grid locks.
void revise(bool clear_ready) {
    ++c.revision;
    c.all_since=0;
    for(unsigned i=0;i<race.players;++i) {
        c.seats[i].acknowledged=i==0;
        if(clear_ready)c.seats[i].chosen=false;
    }
}
void remove_guest(unsigned i) {
    c.departed[c.removed++%std::size(c.departed)]=c.seats[i].id;
    sgplink::remove_peer(i);
    log("NET lobby left=P%u",i+1);
    for(;i+1<race.players;++i) {
        c.seats[i]=c.seats[i+1];
        race.model[i]=race.model[i+1];
    }
    c.seats[i]={};race.model[i]=0;
    revise(false);
}
void lock_if_ready() {
    unsigned used=0;
    while(used<race.players && c.seats[used].id) {
        const auto &s=c.seats[used];
        if(!s.chosen || (used && !s.acknowledged)) {c.all_since=0;return;}
        ++used;
    }
    if(used<2) {c.all_since=0;return;}
    if(!c.all_since)c.all_since=now();
    if(now()-c.all_since<350000)return;
    race.players=used;
    match();
    transmit(hello);
}
unsigned guest_packet(const Packet &p) {
    if(!p.side || p.sender==c.my || (p.host && p.host!=c.my))return seats;
    const bool searching=p.kind==hello && p.side==seats && !p.host && !p.players && !p.flags && !p.tick;
    if(p.kind==hello && !p.signature)return seats;
    unsigned i=c.leader+1;
    while(i<race.players && c.seats[i].id && c.seats[i].id!=p.sender)++i;
    if(i==race.players) {
        // A late join must never evict a driver or disturb the race.
        if(searching && options.link!=relay) {
            Packet reply=p;
            reply.kind=occupied;
            sgplink::reply(&reply,header);
        }
        return seats;
    }
    auto &guest=c.seats[i];
    if(!guest.id) {
        if(c.matched || !searching)return seats;
        for(auto id:c.departed)if(p.sender==id)return seats;
        if(!sgplink::accept_peer(i))return seats;
        guest.id=p.sender;race.model[i]=p.car;
        revise(false);
        log("NET lobby joined=P%u car=%u",i+1,p.car);
    }
    if(!human(i) || !sgplink::matches(i))return seats;
    if(searching)return !guest.acknowledged && !c.matched?i:seats;
    if(p.host!=c.my)return seats;
    if(!c.matched && p.kind==leave) {
        remove_guest(i);
        return seats;
    }
    if(p.side!=i || p.players!=race.players)return seats;
    if(c.matched)return race.model[i]==p.car?i:seats;
    if(p.kind!=hello || p.tick!=c.revision || p.signature<guest.sequence)return seats;
    guest.acknowledged=true;
    guest.sequence=p.signature;
    guest.chosen=(p.flags&4)!=0;
    race.model[i]=p.car;
    return i;
}
bool host_packet(const Packet &p) {
    if(p.side!=c.leader || p.players<2 || p.players>seats || p.host!=p.sender || p.id[c.leader]!=p.host ||
       p.model[c.leader]!=p.car || p.cpu>seats-p.players || p.track<1 || p.track>24 || p.skill>2 ||
       (p.laps!=3 && p.laps!=5 && p.laps!=9) || p.smooth<2 || p.smooth>12 ||
       (p.kind!=hello && p.kind!=leave && !(p.flags&locked)))return false;
    const bool fixed=(p.flags&locked)!=0;
    if(p.kind==hello && (!p.tick || p.signature || p.tick<c.revision || (p.flags&confirmed) ||
       (unsigned(p.flags)>>(p.players+2))))return false;
    if(c.matched && (!fixed || p.players!=race.players))return false;
    if(race.local!=seats && (p.host!=c.seats[c.leader].id || !sgplink::matches(c.leader)))return false;
    if(p.kind==drive || p.kind==finish || p.kind==leave) {
        // Never roll back ownership on a reordered packet. Keep the leader,
        // this console and at least two active humans on the locked grid.
        const unsigned known=race.bots|c.pending;
        if((p.bots&known)!=known || (p.bots>>p.players) ||
           (p.bots&((1u<<c.leader)|(1u<<race.local))) || (c.end_tick && p.bots!=race.bots) ||
           (p.bots && (!c.matched || std::popcount(survivors(p.bots))<2)))return false;
    }
    unsigned local=seats;
    for(unsigned i=0;i<p.players;++i) {
        if(!p.id[i]) {
            if(p.model[i] || fixed || (p.kind==hello && (p.flags&(4u<<i))))return false;
            continue;
        }
        if(!p.model[i] || p.model[i]>20)return false;
        for(unsigned j=0;j<i;++j)if(p.id[j]==p.id[i])return false;
        if(c.matched && (c.seats[i].id!=p.id[i] || race.model[i]!=p.model[i]))return false;
        if(p.id[i]==c.my)local=i;
    }
    if(!local || local==seats)return false;
    if(race.local==seats) {
        if(p.kind!=hello || fixed || !sgplink::accept_peer(0))return false;
        c.busy=false;
        log("NET lobby joined=P%u car=%u",local+1,c.car);
    } else {
        const bool changed=p.track!=race.track || p.cpu!=race.cpu || p.skill!=race.skill ||
                           p.laps!=race.laps || p.smooth!=race.smooth;
        if(c.matched && (local!=race.local || changed))return false;
        if(!c.matched && changed) {c.willing=false;++c.sequence;}
    }
    if(!c.matched) {
        if(p.kind==leave)return true;
        if(p.kind!=hello && p.kind!=ready)return false;
        if(fixed && (!c.willing || p.model[local]!=c.car))return false;
        if(p.kind==hello)c.revision=p.tick;
        race.local=local;race.players=p.players;race.track=p.track;
        race.cpu=p.cpu;race.skill=p.skill;race.laps=p.laps;race.smooth=p.smooth;
        for(unsigned i=0;i<race.players;++i) {
            c.seats[i].id=p.id[i];race.model[i]=i==local?c.car:p.model[i];
            c.seats[i].chosen=fixed || (p.flags&(4u<<i));
        }
        c.seats[local].chosen=c.willing;
        if(fixed)match();
    }
    if(has_routes(p) && !c.routed) {
        std::memcpy(&c.routes,reinterpret_cast<const u8*>(&p)+header,sizeof c.routes);
        c.routed=sgplink::import_routes(c.routes,race.players,race.local);
        if(!c.routed) {fail("AD HOC ROSTER");return false;}
    }
    return true;
}
// Sort recorded times, never packet arrival times. Each finish stays in
// its owner's subsequent snapshots so a lost crossing needs no special RPC.
void classify() {
    for(unsigned i=0;i<grid();++i) {
        auto &r=c.seats[i].row.result;
        if(!r.line)continue;
        r.place=1;
        for(unsigned j=0;j<grid();++j) {
            const auto &b=c.seats[j].row.result;
            if(b.line && (b.ms<r.ms || (b.ms==r.ms && j<i)))++r.place;
        }
    }
}
unsigned signature(unsigned tick,const Row *wire=nullptr) {
    unsigned h=2166136261u;
    auto mix=[&](unsigned x){h=(h^x)*16777619u;};
    mix(tick);mix(race.track);mix(race.laps);mix(grid());
    for(unsigned i=0;i<grid();++i) {
        const auto &r=wire?wire[i].result:c.seats[i].row.result;
        mix(c.seats[i].id);mix(r.line);mix(r.ms);mix(r.best);mix(r.place);
    }
    return h;
}
void publish_results(const Row *wire=nullptr) {
    for(unsigned i=0;i<race.players;++i) {
        const auto &r=wire?wire[i].result:c.seats[i].row.result;
        race.place[i]=r.place;race.ms[i]=r.ms;race.best[i]=r.best;
        if(r.line)log("NET line=%u player=%u place=%u ms=%u best=%u",r.line,i+1,r.place,r.ms,r.best);
    }
}
bool valid_result(const Row &r,bool host) {
    const auto &v=r.result;
    if(!v.line)return !(v.ms || v.best || v.place);
    return v.line<=r.car.tick && v.line>=240 && v.ms && v.ms<=v.line*17 &&
           v.best<=v.ms && (host?(v.place && v.place<=grid()):v.place==0);
}
bool read_state(const Packet &p,unsigned sender) {
    if(!p.tick || p.rows[leading()?0:c.leader].car.tick!=p.tick || (p.kind==drive && p.signature))return false;
    auto &source=c.seats[sender];
    const unsigned count=leading()?1:grid();
    if(c.end_tick) {
        // Keep the final table immutable while all consoles acknowledge it.
        if(p.kind==finish && p.signature==c.signature) {
            if(leading()) {
                source.ended=true;
                c.verified=all_guests(&Seat::ended);
            } else if(p.tick==c.end_tick && (p.flags&confirmed))c.verified=true;
        }
        return true;
    }
    if(leading() && p.kind==finish)return false;
    unsigned places=0;
    for(unsigned row=0;row<count;++row) {
        const auto &v=p.rows[row];
        if(!v.car.tick && row && p.kind==drive && !v.result.line)continue;
        // Only accept finite physical data within the supported ranges.
        if(!v.car.tick || v.car.tick>c.tick+3600 || !snapshot::valid(v.car) ||
           !valid_result(v,!leading())) {
            return false;
        }
        if(v.result.place) {
            if(places&(1u<<v.result.place))return false;
            places|=1u<<v.result.place;
        }
    }
    if(p.kind==finish) {
        if(p.signature!=signature(p.tick,p.rows))return false;
        c.signature=p.signature;c.end_tick=p.tick;
        publish_results(p.rows);
        return true;
    }
    auto &m=c.stats;
    if(!leading()) {
        // Host packets echo the guest's own sample. Take the lowest round
        // trip in the countdown to exclude batching, loss and reordering.
        const unsigned echo=p.rows[race.local].car.tick;
        if(echo && echo<=c.tick)c.rtt=std::min(c.rtt,c.tick-echo);
    }
    for(unsigned row=0;row<count;++row) {
        const auto index=leading()?sender:row;
        if(owner(index))continue; // includes a guest's own echo in a host packet
        auto &seat=c.seats[index];
        const auto &next=p.rows[row];
        const auto &old=seat.row.car;
        if(!next.car.tick)continue;
        if(next.car.tick<=old.tick){++m.stale;continue;}
        if(old.tick) {
            seat.earlier[seat.head++ & 7]=old;
            m.gap=std::max(m.gap,next.car.tick-old.tick);
            if(old.x!=next.car.x || old.y!=next.car.y || old.z!=next.car.z)m.moved|=1u<<index;
        }
        // A guest cannot withdraw or replace an already recorded crossing.
        const auto recorded=seat.row.result;
        seat.row=next;
        if(leading() && recorded.line)seat.row.result=recorded;
        if(human(index) && seat.row.result.line && !c.first_finish)c.first_finish=std::max(c.tick,1u);
        seat.arrived=c.tick;
        m.remote|=1u<<index;
        ++m.updates;
    }
    return true;
}
void receive() {
    for(int count=0;count<48 && c.ready && !c.stop;++count) {
        Packet p;
        int n=sgplink::receive(&p,sizeof p);
        if(n<0){link_error();return;}
        if(!n)return;
        if(n<int(header) || std::memcmp(p.magic,"SGPN",4) || p.version!=protocol() ||
           p.kind<hello || p.kind>occupied || p.side>seats || p.players+p.cpu>seats ||
           p.room!=options.room || !p.sender || p.car<1 || p.car>20 ||
           unsigned(n)!=size(p))continue;
        if(p.kind==occupied) {
            if(!options.host && race.local==seats && p.sender==c.my && p.side==seats && !p.host) {
                if(!c.busy)log("NET lobby busy - waiting for next race");
                c.busy=true;
            }
            continue;
        }
        if(p.bots && (p.side!=c.leader || (p.kind!=drive && p.kind!=finish && p.kind!=leave)))continue;
        if(p.side!=c.leader && ((p.flags && (p.kind!=hello || p.flags!=4)) ||
            p.track || p.laps || p.cpu || p.skill || p.smooth))continue;
        unsigned sender=c.leader;
        if(leading()) {
            sender=guest_packet(p);
            if(sender==seats)continue;
        } else if(!host_packet(p))continue;
        auto &s=c.seats[sender];
        if(p.kind==leave) {
            if(can_replace())c.pending|=p.bots|(1u<<sender);
            else fail("PLAYER LEFT");
            return;
        }
        if(p.kind==hello || !c.matched) {
            if(!c.driving)s.last=now();
            continue;
        }
        if(p.kind!=ready && !read_state(p,sender)){++c.stats.invalid;continue;}
        if(!leading() && (p.kind==drive || p.kind==finish)) {
            if(p.kind==finish)race.bots=p.bots;
            else c.pending|=p.bots&~race.bots;
        }
        if(p.kind!=ready || !s.loaded)s.last=now();
        ++c.rx;
        s.loaded=true;
        if(p.kind==drive) {c.connected=true;s.awaiting=false;}
        if((leading() && all_guests(&Seat::loaded)) || (!leading() && p.kind==drive))
            c.driving=true;
    }
}
unsigned number(const char *v,unsigned lo,unsigned hi,unsigned fallback) {
    unsigned n;
    return std::sscanf(v,"%u",&n)==1 && n>=lo && n<=hi?n:fallback;
}
}
// Keep the last load across a reboot. No persistent descriptor, allocations
// for log storage, or file traffic in the running simulation.
void load_stage(const char *stage) {
    if(!c.open)return;
    const auto heap=mallinfo();
    // mallinfo().fordblks counts holes in the current arena only. Record
    // its high address and a live stack address as well on real hardware.
    char line[448];
    std::snprintf(line,sizeof line,
        "%u mode=%u role=%s track=%u players=%u cpu=%u sys=%u largest=%u heap_used=%u heap_free=%u stack=%d brk=%08x stack_addr=%08x stage=%.150s\n",
        now(),options.link,options.host?"host":"join",race.track,race.players,race.cpu,
        unsigned(sceKernelTotalFreeMemSize()),unsigned(sceKernelMaxFreeMemSize()),
        unsigned(heap.uordblks),unsigned(heap.fordblks),
        sceKernelGetThreadStackFreeSize(sceKernelGetThreadId()),
        unsigned(reinterpret_cast<std::uintptr_t>(_sbrk_r(_REENT,0))),
        unsigned(reinterpret_cast<std::uintptr_t>(line)),stage);
    const int fd=sceIoOpen("ms0:/PSP/GAME/SGPPLAY/netload.log",PSP_O_WRONLY|PSP_O_CREAT|PSP_O_APPEND,0777);
    if(fd<0)return;
    sceIoWrite(fd,line,std::strlen(line));
    sceIoClose(fd);
}
void load_failed(const char *reason) {
    load_stage(reason);
    fail("RACE LOAD FAILED - SEE NETLOAD.LOG");
}
void initialize(void (*logger)(const char*)) {
    write_log=logger;
    options.host=true;
    auto *f=std::fopen("ms0:/PSP/GAME/SGPPLAY/net.ini","r");
    if(!f)return;
    char line[128];
    while(std::fgets(line,sizeof line,f)) {
        char k[24],v[48];
        if(std::sscanf(line," %23[^= ] = %47s",k,v)!=2)continue;
        auto eq=[&](const char *name){return !std::strcmp(k,name);};
        auto &o=options;
        if(eq("mode"))o.link=!std::strcmp(v,"relay")?relay:!std::strcmp(v,"direct")?direct:adhoc;
        if(eq("players"))o.players=number(v,2,6,o.players);
        if(eq("profile"))o.profile=number(v,1,99,o.profile);
        if(eq("port"))o.port=number(v,1024,55535,o.port);
        if(eq("room"))o.room=number(v,1,999999,o.room);
        if(eq("smooth"))o.smooth=number(v,2,12,o.smooth);
        if(eq("ip")) {
            unsigned ip[4];
            if(std::sscanf(v,"%u.%u.%u.%u",ip,ip+1,ip+2,ip+3)==4 && ip[0] && ip[0]<224 &&
               ip[1]<256 && ip[2]<256 && ip[3]<256)std::copy_n(ip,4,o.ip);
        }
    }
    std::fclose(f);
}
bool connect(unsigned car,unsigned track) {
    c={};race={};c.car=car;
    const auto &o=options;
    if(o.host) {
        c.revision=1;race.players=o.players;
        if(race.players<2 || race.players>seats || exhibition.opponents>=seats ||
           exhibition.opponents+1<race.players) {fail("CHECK GRID SIZE");return false;}
        race.track=track;race.local=0;race.model[0]=car;
        race.laps=exhibition.laps;race.skill=exhibition.difficulty;
        race.cpu=exhibition.opponents+1-race.players;race.smooth=o.smooth;
    }
    const auto *ip=o.ip;
    char address[24];std::snprintf(address,sizeof address,"%u.%u.%u.%u",ip[0],ip[1],ip[2],ip[3]);
    log("NET open mode=%u host=%u port=%u profile=%u",o.link,unsigned(o.host),o.port,o.profile);
    c.start=now();
    c.open=true;
    load_stage("connect");
    if(!sgplink::open(o.link==adhoc,o.host,address,o.port,o.profile,o.link==relay)) {
        fail(sgplink::status());close();return false;
    }
    return true;
}
const char *status() {return c.stop?race.message:sgplink::status();}
bool joined() {return c.open && c.ready && race.local<race.players && !c.stop;}
bool busy() {return c.open && c.busy && !joined();}
bool is_ready(unsigned i) {return i<race.players && c.seats[i].chosen;}
void set_ready(bool value) {
    if(!joined() || c.matched || value==is_ready(race.local))return;
    c.seats[race.local].chosen=c.willing=value;
    ++c.sequence;c.all_since=0;
    log("NET lobby P%u ready=%u car=%u track=%u rev=%u",race.local+1,unsigned(value),c.car,race.track,c.revision);
    transmit(hello);
}
void select_car(unsigned model) {
    if(!joined() || c.matched || !model || model>20 || c.car==model)return;
    set_ready(false);
    race.model[race.local]=c.car=model;
    ++c.sequence;
    log("NET lobby P%u car=%u",race.local+1,model);
    transmit(hello);
}
void select_track(unsigned track,unsigned laps,unsigned cpu,unsigned skill) {
    if(!options.host || !joined() || c.matched || !track || track>24 ||
       (laps!=3 && laps!=5 && laps!=9) || cpu>seats-race.players || skill>2)return;
    if(race.track==track && race.laps==laps && race.cpu==cpu && race.skill==skill)return;
    race.track=track;race.laps=laps;race.cpu=cpu;race.skill=skill;
    c.willing=false;
    revise(true);
    log("NET lobby track=%u laps=%u cpu=%u skill=%u rev=%u",track,laps,cpu,skill,c.revision);
    transmit(hello);
}
int lobby() {
    if(!c.ready) {
        const int result=sgplink::poll();
        if(result<0)fail(sgplink::status());
        if(result>0) {
            c.ready=true;c.my=sgplink::session_id();
            load_stage("lobby");
            if(options.host)c.seats[0].id=c.my;
            log("NET ready %s",status());transmit(hello);
        }
    }
    if(c.ready) {
        receive();
        if(!c.stop && !c.matched) {
            if(options.host) {
                for(unsigned i=race.players-1;i>0;--i)
                    if(c.seats[i].last && now()-c.seats[i].last>12000000)remove_guest(i);
                lock_if_ready();
            } else if(joined() && now()-c.seats[0].last>15000000)fail("HOST DISCONNECTED");
            else if(!joined() && !c.busy && now()-c.start>180000000)fail("LOBBY TIMED OUT");
        }
        if(!c.stop && now()-c.sent>=(c.busy?800000u:100000u))transmit(hello);
    }
    if(c.stop)return -1;
    if(!c.matched)return 0;
    if(now()-c.matched_time<1600000)return 1;
    exhibition={race.laps,race.skill,race.cpu+race.players-1};
    drivers::configure(race.local,race.players,race.model);
    c.launched=true;
    load_stage("matched");
    transmit(hello);
    return 2;
}
bool active() {return c.launched;}
void cancel() {fail("RACE CANCELLED");}
void close() {
    if(c.open) {
        if(c.ready && race.local<seats && !c.verified && !c.errors)
            for(int i=0;i<3 && !c.errors;++i)transmit(leave);
        sgplink::close();
    }
    c.open=c.launched=false;drivers::reset();
}
unsigned extra_step(unsigned due) {
    // A console can lose time during a stall (especially six emulators on
    // one PC). Catch up one fixed step at a time, never block other drivers
    // or skip simulating a tick. Do not fast-forward on an old packet.
    if(!c.tick || due>2)return 0;
    unsigned target=c.tick;
    for(unsigned i=c.leader;i<race.players;++i)if(i!=race.local && human(i)) {
        const auto &peer=c.seats[i];
        if(c.tick-peer.arrived>4)continue;
        unsigned lead=0;
        if(i==c.leader && c.rtt<60 && c.tick<210)lead=c.rtt/2;
        target=std::max(target,peer.row.car.tick+lead);
    }
    if(target<=c.tick+1)return 0;
    ++c.extra;
    return 1;
}
// The leader times out its own guests. A follower only monitors the leader,
// even when another car's snapshots are stale. A promoted leader gives
// guests that missed the old leader's LEAVE time to switch their routes.
bool update_drivers(RaceSessionState &s) {
    if(can_replace()) {
        const auto time=now();
        for(unsigned i=c.leader;i<race.players;++i) {
            if(!human(i) || i==race.local || (!leading() && i!=c.leader))continue;
            const auto &seat=c.seats[i];
            const unsigned last=seat.row.car.tick?seat.last:c.started;
            if(time-last>=(seat.awaiting?6000000u:2500000u))c.pending|=1u<<i;
        }
    }
    if(!c.pending)return true;
    const unsigned bots=race.bots|c.pending, active=survivors(bots);
    c.pending=0;
    if(!(active&(1u<<race.local))) {fail("PLAYER LEFT");return false;}
    const unsigned next=std::countr_zero(active);
    const bool new_leader=next!=c.leader;
    if(std::has_single_bit(active)) {
        // Release the old room using its original host ID and roster.
        // Keep the live race, controllers, camera and lap counters intact.
        if(options.link==relay)
            for(unsigned i=0;i<3 && c.ready;++i)transmit(leave);
        sgplink::close();
        c.open=c.ready=false;
        c.solo=true;
        log("NET solo tick=%u local=%u bots=%02x sent=%u received=%u",
            c.tick,race.local+1,bots,c.tx,c.rx);
    } else if(options.link==adhoc) {
        if(!sgplink::migrate(next,bots)) {fail("AD HOC HANDOVER");return false;}
    } else if(leading() && options.link==direct)sgplink::exclude(bots);
    c.replaced=bots&~race.bots;
    c.leader=next;
    race.bots=bots;
    c.changed=now();
    if(new_leader) {c.connected=false;c.rtt=120;}
    unsigned finished=0;
    for(unsigned i=0;i<grid();++i) {
        auto &seat=c.seats[i];
        if(seat.row.result.line)finished|=1u<<i;
        if(human(i)) {
            if(new_leader) {
                seat.last=c.changed;
                seat.awaiting=leading() && i!=race.local;
            }
        } else if(leading() && seat.row.car.tick && (new_leader || (c.replaced&(1u<<i)))) {
            // Recover velocity from the last real sample. Existing bots on
            // the same leader must never be rewound on a guest departure.
            const auto &car=seat.row.car;
            const auto slot=drivers::slot(i);
            snapshot::apply(s,slot,car,0,2);
            // The pose stopped arriving while the race clock kept running.
            // Count that time once without moving the car through the track.
            if(!seat.row.result.line && !car.finish && c.tick>car.tick) {
                auto &driver=s.vehicles.race[slot];
                const int gap=int(std::min(c.tick-car.tick,864000u));
                if(car.race_timer>=0)driver.race_timer=std::min(864000,car.race_timer+gap);
                else driver.race_timer=s.vehicles.race[drivers::slot(race.local)].race_timer;
                if(car.lap_timer>=0)driver.lap_timer=std::min(864000,car.lap_timer+gap);
            }
        }
    }
    if(!(finished&active))c.first_finish=0;
    drivers::takeover(s,next,bots,finished);
    log("NET migration tick=%u leader=%u bots=%02x local=%u",c.tick,next+1,bots,race.local+1);
    return true;
}
bool step(unsigned tick,RaceSessionState &s) {
    if(!c.waiting_since) {
        load_stage("ready");
        c.waiting_since=now();
        transmit(ready);
    }
    receive();
    if(c.stop || c.end_tick)return false;
    SceCtrlData pad{};
    if(sceCtrlPeekBufferPositive(&pad,1)>0 && (pad.Buttons&PSP_CTRL_START)) {
        if(!c.quit_start)c.quit_start=now();
        if(now()-c.quit_start>1000000)cancel();
    } else c.quit_start=0;
    if(c.stop)return false;
    if(!c.driving) {
        if(c.tick)++c.waits;
        if(now()-c.waiting_since>45000000)fail("CONNECTION LOST");
        if(now()-c.sent>=50000)transmit(ready);
        return false;
    }
    if(!c.started)c.started=now();
    if(!update_drivers(s))return false;
    for(unsigned i=0;i<grid();++i) {
        if(owner(i))continue;
        const auto &seat=c.seats[i];
        const auto &car=seat.at(c.tick);
        if((leading() || i==c.leader) && now()-(car.tick?seat.last:c.started)>10000000) {
            fail("CONNECTION LOST");return false;
        }
        if(!car.tick)continue;
        // A slow peer or a long round trip does not imply a silent peer.
        // Freeze only when the stream actually goes silent for 200 ms.
        const unsigned silence=c.tick-seat.arrived;
        const unsigned age=silence>=horizon ? horizon :
            std::min(horizon-1,c.tick-std::min(car.tick,c.tick));
        const auto slot=drivers::slot(i);
        auto &m=c.stats;
        snapshot::apply(s,slot,car,age,race.smooth);
        ++m.applied;
        m.predicted+=age>0 && age<horizon;
        m.held+=age>=horizon;
    }
    c.tick=tick;
    return true;
}
void after_tick(const RaceSessionState &s) {
    const unsigned tick=c.tick;
    for(unsigned n=0;n<s.finish.count && n<s.finish.order.size();++n) {
        const auto slot=s.finish.order[n];
        if(!slot || *slot>=grid())continue;
        const unsigned i=grid()-1-*slot;
        if(!owner(i))continue;
        auto &r=c.seats[i].row.result;
        if(r.line)continue;
        const auto &v=s.vehicles.race[*slot];
        r.line=tick;
        r.ms=unsigned(std::max(0,v.race_timer))*1000u/60;
        r.best=v.best_lap_ticks<216000?v.best_lap_ticks*1000u/60:0;
        if(human(i) && !c.first_finish)c.first_finish=tick;
    }
    if(leading()) {
        classify();
        bool complete=true;
        for(unsigned i=c.leader;i<race.players;++i)
            if(human(i))complete&=c.seats[i].row.result.line!=0;
        if(complete || (c.first_finish && tick-c.first_finish>=3600)) {
            c.end_tick=tick;
            c.signature=signature(tick);
            publish_results();
        }
    }
    // Only the owner writes this car. The host relays each guest's original
    // timestamp, so a late datagram never rewinds the stream at another PSP.
    if(!c.solo && (tick==1 || !(tick&1) || c.end_tick)) {
        for(unsigned i=0;i<grid();++i)if(owner(i))
            c.seats[i].row.car=snapshot::capture(s,drivers::slot(i),tick);
        // Publish immediately, before the host drains its audio buffers.
        // The confirmation loop resends this same table until acknowledged.
        transmit(c.end_tick?finish:drive);
    }
}
const char *notice() {
    if(!active())return nullptr;
    if(c.quit_start)return "HOLD START TO LEAVE";
    if(!c.driving)return "WAITING FOR PLAYERS";
    if(c.replaced && now()-c.changed<3000000u) {
        static char change[48];
        const unsigned departed=std::countr_zero(c.replaced);
        if(!c.solo && departed<c.leader)
            std::snprintf(change,sizeof change,"P%u IS HOST    P%u CPU",c.leader+1,departed+1);
        else std::snprintf(change,sizeof change,"P%u LEFT    CPU TAKES OVER",departed+1);
        return change;
    }
    for(unsigned i=0;i<race.players;++i)if(!owner(i) && c.tick-c.seats[i].arrived>45)
        return "WEAK CONNECTION";
    if(c.first_finish) {
        static char line[64];
        const unsigned elapsed=(c.tick-c.first_finish)/60;
        std::snprintf(line,sizeof line,"%s   %u S",c.seats[race.local].row.result.line?"FINISHED":"TIME LEFT",
                      60-std::min(elapsed,60u));
        return line;
    }
    return nullptr;
}
bool stopping() {return c.stop || c.end_tick;}
void shutdown() {
    if(c.solo) {
        // The local simulation now owns the entire classification.
        c.verified=c.end_tick && !c.stop;
    } else if(c.end_tick && !c.stop) {
        const auto start=now();
        unsigned verified_at=0;
        do {
            // A guest may receive the final table on an odd local step.
            // Acknowledge using its latest complete outgoing row.
            transmit(finish);
            receive();
            if(c.verified && !verified_at)verified_at=now();
            if(c.stop || (verified_at && now()-verified_at>=(leading()?700000u:200000u)))break;
            sceKernelDelayThread(20000);
        } while(now()-start<8000000);
        if(!c.verified)fail("RESULT NOT CONFIRMED");
    }
    race.done=c.verified && !c.stop;
    if(!race.done && !c.stop)fail("RACE INTERRUPTED");
    char places[32]{};
    list(places,sizeof places,race.place);
    const auto &m=c.stats;
    log("STATE host_tick=%u result=%08x remote_mask=%02x moved_mask=%02x updates=%u applied=%u stale=%u invalid=%u "
        "max_gap=%u predicted=%u held=%u catchup=%u",
        c.end_tick,c.signature,m.remote,m.moved,m.updates,m.applied,m.stale,m.invalid,m.gap,m.predicted,m.held,
        c.extra);
    log("NET tick=%u sent=%u received=%u waits=%u send_errors=%u verified=%u places=%s",
        c.tick,c.tx,c.rx,c.waits,c.errors,unsigned(race.done),places);
    close();
}
} // namespace sgpplay::net
