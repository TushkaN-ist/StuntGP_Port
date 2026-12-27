#include <pspkernel.h>
#include <psppower.h>
#include <pspiofilemgr.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <exception>
#include <cstdlib>

#include <pspdisplay.h>
#include "../play/progress.hpp"
namespace sgpplay {void pause_speed(unsigned fps,unsigned speed,unsigned sim,unsigned draw);}
#include "../gu/renderer.hpp"
#include "../play/player.hpp"
#include "../play/hud.hpp"
#include "../play/control.hpp"
#include "../play/effects.hpp"
#include "../play/music.hpp"
#include "../play/frontend.hpp"
#include "../play/network.hpp"
#include "../play/particles.hpp"
void release_race();
#include <optional>
unsigned race_music_track();
PSP_MODULE_INFO("Stunt GP", PSP_MODULE_USER, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
PSP_MAIN_THREAD_STACK_SIZE_KB(2048);
PSP_HEAP_SIZE_KB(-1);
PSP_HEAP_THRESHOLD_SIZE_KB(3072); // leave room for the firmware network modules

extern "C" int race_init();
extern "C" unsigned race_tick();
extern "C" void race_report(char *, unsigned);

namespace {
#define SGP_DIR "ms0:/PSP/GAME/SGPPLAY/"
constexpr char base[] = SGP_DIR;
constexpr char report[] = SGP_DIR "game.log";
char info[640];
void log(const char *msg, bool reset = false)
{
    const int fd = sceIoOpen(report, PSP_O_WRONLY | PSP_O_CREAT | (reset ? PSP_O_TRUNC : PSP_O_APPEND), 0777);
    if (fd < 0) return;
    sceIoWrite(fd, msg, std::strlen(msg));
    sceIoWrite(fd, "\n", 1);
    sceIoClose(fd);
}

unsigned setting(const char *name, unsigned fallback, unsigned minimum, unsigned maximum)
{
    char path[128], text[32]{};
    std::snprintf(path, sizeof path, "%s%s",base,name);
    const int fd = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (fd < 0) return fallback;
    sceIoRead(fd, text, sizeof(text)-1);
    sceIoClose(fd);
    return std::clamp(unsigned(std::strtoul(text,nullptr,10)),minimum,maximum);
}

int startup_power{};
bool restart_requested{};
bool menu_requested{};
void log_scene() {
    sgpgu::render_stats(info,sizeof info);log(info);
    sgpgu::particles_report(info,sizeof info);log(info);
    sgpgu::hud_report(info,sizeof info);log(info);
}
void log_selection() {
    std::snprintf(info,sizeof info,"SELECTION track=%u car=%u music=%u",
        sgpplay::track_id(),sgpplay::model_id(),sgpplay::selected_music());
    log(info);
}
struct AudioSession {
    AudioSession() {
        sgpaudio::start();
        if (sgpaudio::mode==2 && !sgpmusic::start(race_music_track()))
            log("WARNING music stream unavailable");
    }
    ~AudioSession() {
        sgpaudio::pause(true);
        sgpmusic::stop();
        sgpaudio::stop();
        sgpaudio::report(info,sizeof info);log(info);
        if (sgpaudio::mode==2) { sgpmusic::report(info,sizeof info);log(info); }
    }
};
// One fixed simulation step per display interval. If a frame is already
// late, queue the finished buffer for VSync and spend the remaining time
// simulating the next frame. The GE must not touch the previous front
// buffer until that VSync has actually occurred.
struct Pacing {
    unsigned interval=1, due=1, frames{}, ticks{}, late{}, dropped{}, peak{};
    unsigned long long us{}, cpu{}, ge{}, submit{}, idle{};
    unsigned start{}, blank{};
    unsigned queued{}, histogram[7]{}, extra_waits{};
    bool pending{}, overlap{};
    void acquire() {
        if(!pending)return;
        const unsigned began=sceKernelGetSystemTimeLow();
        while(int(unsigned(sceDisplayGetVcount())-blank)<0)sceDisplayWaitVblankStart();
        // A VCount edge alone does not establish which surface is visible.
        // In case of a delayed display latch, wait before reusing its memory.
        if(sgpgu::showing_draw_buffer()) {
            ++extra_waits;
            sceDisplayWaitVblankStart();
        }
        const unsigned waited=sceKernelGetSystemTimeLow()-began;
        us+=waited;start+=waited;idle+=waited;
        pending=false;
    }
    void align() {
        sceDisplayWaitVblankStart();
        blank=sceDisplayGetVcount();
        start=sceKernelGetSystemTimeLow();
        due=interval;
    }
    template<class NextStep>
    void present(sgpgu::Frame &f,unsigned steps,unsigned work,NextStep next) {
        sgpgu::submit(f);
        try {
            if(overlap)next();
        } catch(...) {
            sgpgu::wait_for_ge(f);
            throw;
        }
        sgpgu::wait_for_ge(f);
        const unsigned waiting=sceKernelGetSystemTimeLow();
        // At the 30 Hz cap a completed frame in the second interval
        // can already be queued for its target VBlank. Spend the slack
        // on the next ticks. acquire() still protects the front buffer.
        const auto elapsed=unsigned(sceDisplayGetVcount())-blank;
        pending=elapsed>=1;
        if(pending) {
            sgpgu::flip(true);
            ++queued;
        } else {
            do {sceDisplayWaitVblankStart();} while(unsigned(sceDisplayGetVcount())-blank<interval);
            sgpgu::flip(false);
        }
        // Read after the queue operation. A VBlank during swap can cost
        // one extra interval, but cannot allow writing the displayed buffer.
        const unsigned now=unsigned(sceDisplayGetVcount())+unsigned(pending);
        const unsigned delta=std::max(1u,now-blank);
        blank=now;
        const auto end=sceKernelGetSystemTimeLow();
        idle+=end-waiting;
        us+=unsigned(end-start);
        start=end;
        ++frames;
        ticks+=steps;
        cpu+=work;ge+=f.sync_us;submit+=f.submit_us;
        peak=std::max(peak,delta);
        ++histogram[std::min(delta,7u)-1];
        late+=delta>interval;
        due=std::min(delta,6u);
        dropped+=delta-due;
    }
    void report() {
        acquire();
        if(!frames || !ticks || !us)return;
        sgpplay::pause_speed(unsigned((frames*1000000ull+us/2)/us),
            unsigned((ticks*100100000ull+30*us)/(60*us)),unsigned(cpu/ticks),unsigned((submit+ge)/frames));
        std::snprintf(info,sizeof info,
            "REALTIME interval=%u ticks=%u frames=%u elapsed_us=%llu fps_x100=%u tps_x100=%u "
            "sim_us=%u submit_us=%u ge_us=%u late_frames=%u max_interval=%u dropped_ticks=%u",
            interval,ticks,frames,us,unsigned(100000000ull*frames/us),
            unsigned(100000000ull*ticks/us),unsigned(cpu/ticks),unsigned(submit/frames),
            unsigned(ge/frames),late,peak,dropped);
        log(info);
        std::snprintf(info,sizeof info,
            "PACING queued=%u wait_us=%u v1=%u v2=%u v3=%u v4=%u v5=%u v6=%u v7plus=%u "
            "extra_waits=%u cpu=%d bus=%d",
            queued,unsigned(idle/frames),histogram[0],histogram[1],histogram[2],histogram[3],
            histogram[4],histogram[5],histogram[6],extra_waits,
            scePowerGetCpuClockFrequencyInt(),scePowerGetBusClockFrequencyInt());
        log(info);
    }
};
void progress_report(const char *event) {
    using namespace sgpplay;
    const auto &c=series();
    unsigned cars=0,tracks=0;
    for(unsigned i=1;i<=20;++i)cars+=car_unlocked(i);
    for(unsigned i=1;i<=24;++i)tracks+=track_unlocked(i);
    std::snprintf(info,sizeof info,
        "%s mode=%u slot=%u round=%u active=%u track=%u car=%u points=%u credits=%u cars=%u tracks=%u",
        event,unsigned(mode()),settings().slot,c.round,unsigned(c.active),c.track,c.model,c.points,c.credits,cars,tracks);
    log(info);
}
void commit() {
    sgpplay::commit_finish();
    const auto &r=sgpplay::result();
    std::snprintf(info,sizeof info,
        "RESULT valid=%u saved=%u place=%u ms=%u lap_ms=%u score=%u advanced=%u completed=%u failed=%u new_cars=%u new_tracks=%u",
        unsigned(r.valid),unsigned(r.saved),r.place,r.time_ms,r.lap_ms,r.score,unsigned(r.advanced),
        unsigned(r.completed),unsigned(r.failed),r.new_cars,r.new_tracks);
    log(info);
    progress_report("PROGRESS");
}
// Hold only at the ready barrier. Remote snapshots are consumed without
// stalling the local fixed-rate physics or queuing the player's pad.
void network_race() {
    using namespace sgpplay;
    Pacing clock;
    clock.interval=settings().fps==30?2:1;
    clock.align();
    unsigned tick=0;
    while(!net::stopping()) {
        const bool first=tick==0;
        const auto began=sceKernelGetSystemTimeLow();
        unsigned steps=0;
        const unsigned due=clock.due+net::extra_step(clock.due);
        for(;steps<due && !net::stopping();++steps) {
            if(poll(tick+1)!=Action::drive)break;
            if(!tick)net::load_stage("first simulation step");
            if(!race_tick()) {
                race_report(info,sizeof info);log(info);log("FAILED net tick");
                net::load_stage(info);
                return;
            }
            ++tick;
        }
        if(net::stopping())break;
        // Hold the loading screen until physics has initialized the view.
        // Never accumulate catch-up steps while another console is loading.
        if(!tick) {clock.align();continue;}
        if(first)net::load_stage("first draw");
        const unsigned work=sceKernelGetSystemTimeLow()-began;
        sgpgu::Frame frame{};
        clock.acquire();
        clock.present(frame,steps,work,[]{return false;});
        if(first)net::load_stage("first frame presented");
    }
    clock.acquire();
    clock.report();
    sgpplay::report(info,sizeof info);log(info);
    race_report(info,sizeof info);log(info);
}
void live_race() {
    bool held=false, done=false;
    Pacing clock;
    clock.interval=sgpplay::settings().fps==30 ? 2 : 1;
    clock.overlap=clock.interval==2 && setting("overlap.txt",1,0,1);
    // At 30 Hz there are always at least two steps due. A tick run while
    // the previous list is in flight is the FIRST tick of the next frame.
    unsigned carried_us=0;
    bool carried=false;
    std::optional<sgpplay::Action> pending_action;
    // Commit at the line, then keep the simulation on the same clock through
    // the original finish camera, podium and standings. Never run a tick
    // past a pending scene change, including the overlapped 30 Hz tick.
    const bool timed=sgpplay::mode()==sgpplay::Mode::time_trial;
    const auto boundary=[&] {
        return (timed && sgpplay::lap_pending()) ||
               (sgpplay::finished() && (!done || sgpplay::leaving_results()));
    };
    clock.align();
    for(unsigned tick=1;;) {
        auto began=sceKernelGetSystemTimeLow();
        unsigned steps=unsigned(carried);
        const unsigned prior=carried_us;
        carried=false;carried_us=0;
        bool holding=false,stop=false;
        for(unsigned i=steps;i<clock.due;++i) {
            if(steps && boundary())break;
            const auto action=pending_action?*pending_action:sgpplay::poll(tick);
            pending_action.reset();
            if(action==sgpplay::Action::exit || action==sgpplay::Action::restart) {
                restart_requested=action==sgpplay::Action::restart;
                menu_requested=!restart_requested;
                sgpplay::report(info,sizeof info);log(info);
                log(restart_requested?"RESTART":"MENU");
                stop=true;
                break;
            }
            holding=action!=sgpplay::Action::drive;
            if(held!=holding) {
                sgpaudio::pause(holding);
                sgpmusic::pause(holding);
                if(!holding) {clock.align();began=sceKernelGetSystemTimeLow();}
                held=holding;
                if(holding) {
                    // A pause can arrive between two drive ticks. Count the
                    // completed tick once even though we now draw the menu.
                    if(steps) {
                        clock.ticks+=steps;
                        clock.cpu+=prior+unsigned(sceKernelGetSystemTimeLow()-began);
                    }
                    clock.report();
                    race_report(info,sizeof info);log(info);
                    sgpplay::report(info,sizeof info);log(info);
                }
            }
            if(holding)break;
            if(!race_tick()) {
                race_report(info,sizeof info);log(info);log("FAILED tick");
                stop=true;break;
            }
            ++tick;++steps;
            if(boundary())break;
        }
        if(stop)break;
        const auto work=prior+unsigned(sceKernelGetSystemTimeLow()-began);
        const bool finish=sgpplay::finished();
        const bool at_line=finish && !done;
        const bool returning=sgpplay::leaving_results();
        sgpgu::Frame frame{};
        clock.acquire();
        if(!holding) {
            bool failed=false;
            clock.present(frame,steps,work,[&] {
                if(boundary())return false;
                const auto start=sceKernelGetSystemTimeLow();
                const auto action=sgpplay::poll(tick);
                if(action!=sgpplay::Action::drive) {
                    // poll consumes button edges. Process its result once,
                    // after the current buffer has finished and flipped.
                    pending_action=action;
                    return false;
                }
                if(!race_tick()) {failed=true;return false;}
                carried_us=sceKernelGetSystemTimeLow()-start;
                ++tick;
                carried=true;
                return true;
            });
            if(failed) {
                race_report(info,sizeof info);log(info);log("FAILED tick");
                break;
            }
        } else sgpgu::draw(frame);
        if(timed && sgpplay::lap_pending()) {
            // This must run once before 443630 starts the next recording,
            // even if the crossing was the pipelined tick of a 30 Hz frame.
            sgpplay::commit_finish();
            sgpplay::report(info,sizeof info);log(info);
        }
        if(at_line) {
            done=true;
            commit();
        }
        if(!holding && (at_line || returning)) {
            race_report(info,sizeof info);log(info);
            sgpplay::report(info,sizeof info);log(info);
        }
        if(returning) {menu_requested=true;break;}
    }
    clock.report();
    log_scene();
    sgpgu::shutdown();
}
void execute()
{
    // The launcher already set the clock before starting WLAN.
    const int power = startup_power;
    const int cpu = scePowerGetCpuClockFrequencyInt();
    std::snprintf(info, sizeof info,
                  "START cpu=%d bus=%d power=%d free_sys=%u largest_sys=%u",
                  cpu,scePowerGetBusClockFrequencyInt(),power,
                  unsigned(sceKernelTotalFreeMemSize()),unsigned(sceKernelMaxFreeMemSize()));
    log(info);
    std::snprintf(info,sizeof info,"AUDIO mode=%u",sgpaudio::mode); log(info);
    log_selection();
    sgpplay::net::load_stage("session");
    const auto init_begin = sceKernelGetSystemTimeLow();
    if (race_init() != 0) {
        race_report(info,sizeof info);
        log(info);
        log("FAILED init");
        if(sgpplay::net::active())sgpplay::net::load_failed(info);
        return;
    }
    const auto loaded = sceKernelGetSystemTimeLow();
    std::snprintf(info,sizeof info,"READY init_us=%u",loaded-init_begin);
    log(info);
    sgpgu::init(info,sizeof info);
    log(info);
    sgpplay::begin();
    sgpplay::net::load_stage("audio");
    AudioSession audio;
    if(sgpplay::net::active()) {
        network_race();
        menu_requested=true;
        return;
    }
    live_race();
}
}

int main()
{
    std::set_terminate([] { log("FAILED terminate"); sceKernelExitGame(); std::abort(); });
    try {
        log("SGP PSP",true);
        const auto freq=setting("mhz.txt",333,222,333);
        startup_power=scePowerSetClockFrequency(freq,freq,freq/2);
        sgpplay::net::initialize([](const char *s){log(s);});
        sgpplay::load_progress();
        sgpplay::set_mode(sgpplay::Mode::exhibition);
        sgpaudio::mode=setting("audio.txt",sgpplay::settings().audio,0,2);
        progress_report("PROFILE");
        log(sgpplay::settings().detail?"DETAIL low":"DETAIL full");
        sgpplay::select_race(setting("track.txt",24,1,24),setting("car.txt",1,1,20));
        bool returning=false;
        do {
            const bool launch=sgpplay::frontend(returning);
            sgpaudio::menu_report(info,sizeof info);log(info);
            if(!launch) {log("EXIT");break;}
            progress_report("LAUNCH");
            if(sgpplay::mode()==sgpplay::Mode::exhibition && sgpplay::exhibition.laps) {
                const auto &e=sgpplay::exhibition;
                std::snprintf(info,sizeof info,"EXHIBITION laps=%u difficulty=%u opponents=%u",e.laps,e.difficulty,e.opponents);
                log(info);
            }
            do {
                sgpplay::clear_result();
                restart_requested=menu_requested=false;
                if(sgpplay::net::active()) {
                    try {
                        execute();
                    } catch(const std::exception &e) {
                        log(e.what());
                        sgpplay::net::load_failed(e.what());
                    }
                    // Stop the audio session before destroying GU resources,
                    // even on failed loading or cancellation at ready.
                    sgpgu::shutdown();
                    sgpplay::net::shutdown();
                    menu_requested=true;
                } else execute();
                release_race();
            } while(restart_requested);
            returning=true;
        } while(menu_requested);
    }
    catch (const std::exception &e) { log(e.what()); log("FAILED exception"); }
    catch (...) { log("FAILED unknown exception"); }
    sgpplay::net::close();
    sceKernelExitGame();
    return 0;
}
