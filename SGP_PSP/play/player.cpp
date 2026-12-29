#include "player.hpp"
#include "network.hpp"
#include "camera.hpp"
#include "control.hpp"
#include "frontend.hpp"
#include "ghost.hpp"
#include "hud.hpp"
#include "music.hpp"
#include "sgn/race_session.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <pspctrl.h>

sgpgu::Session &gu_session();
namespace sgpplay {
namespace {
struct State {
    unsigned pad_ticks{},gas{},brake{},left{},right{},boost{},reset{},changes{};
    unsigned mode{},preset{},sprites{},hud_frames{};
    unsigned choice{},top_speed[6]{};
    bool paused{},finished{},committed{},ghost_saved{},leaving{};
    unsigned finish_tick{};
    unsigned timed_laps{},split_ms{},best_frames{},session_ghost_ticks{};
    bool pending_lap{},improved_lap{};
    unsigned ghost_ticks{};
    Result finish{};
    sgn::retail::PlayableInput held{};
} state;

unsigned milliseconds(unsigned ticks) {
    return ticks*1000u/60u;
}
void capture_finish(const sgn::retail::RaceSessionState &s,unsigned slot) {
    auto &out=state.finish;
    const auto &r=s.vehicles.race[slot];
    out.track=track_id();
    out.model=model_id();
    out.speed=state.top_speed[slot];
    if (s.level.game_type!=2) out.place=out.places[slot]=1;
    if (s.level.game_type==3) {
        // 443804 snapshots the score before the post-challenge overlay.
        out.score=r.stunt_score;
        out.time_ms=milliseconds(s.options.challenge_ticks);
    } else if (s.level.game_type==4) {
        // The rolling approach is untimed. 443630 reuses timer slot 1.
        out.time_ms=out.lap_ms=milliseconds(unsigned(r.split_timer));
    } else {
        // 41DA70 finalizes remaining opponents when the human finishes.
        // Keep all results in grid order, including a nonzero player slot.
        unsigned placed=0;
        const auto place=[&](const auto &id) {
            if (id && *id<6 && s.vehicles.race[*id].active==1 && !out.places[*id])
                out.places[*id]=++placed;
        };
        for (unsigned rank=0;rank<s.finish.count && rank<s.finish.order.size();++rank)
            place(s.finish.order[rank]);
        // If a non-upgraded rival is still racing, 41DA70 leaves its slot
        // unclassified. Complete the standings from live track positions.
        for (const auto &id:s.ranking.slots) place(id);
        out.place=out.places[slot];
        out.time_ms=milliseconds(unsigned(std::max(0,r.race_timer)));
        out.lap_ms=r.best_lap_ticks<216000 ? milliseconds(r.best_lap_ticks) : 0;
        out.score=r.stunt_score;
        out.best_mask=15;
        for (unsigned i=0;i<6;++i) {
            if (i==slot || s.vehicles.race[i].active!=1) continue;
            const auto &other=s.vehicles.race[i];
            if (other.race_timer<r.race_timer) out.best_mask&=~1u;
            if (other.best_lap_ticks<r.best_lap_ticks) out.best_mask&=~2u;
            if (state.top_speed[i]>out.speed) out.best_mask&=~4u;
            if (other.stunt_score>r.stunt_score) out.best_mask&=~8u;
        }
    }
    state.finished=true;
    state.finish_tick=s.simulation_tick;
}
}
void begin() {
    state=State{};
    init_controls();
}
bool paused() {return state.paused;}
unsigned pause_choice() {return state.choice;}
bool finished() {return state.finished;}
bool leaving_results() {return state.leaving;}
bool lap_pending() {return state.pending_lap;}
Result race_result() {return state.finish;}
void commit_finish() {
    if(state.pending_lap) {
        state.pending_lap=false;
        if(!state.improved_lap)return;
        const auto &lap=state.finish;
        const auto previous=records(lap.track).lap_ms;
        const bool record=!previous || lap.lap_ms<previous;
        const bool staged=record && ghost::stage(gu_session().state(),lap.track,lap.lap_ms);
        const auto committed=finish_race(lap,state.committed);
        state.committed=true;
        if(record)state.ghost_saved=staged && committed.saved && ghost::publish(lap.track);
        return;
    }
    if (!state.finished || state.committed) return;
    state.committed=true;
    finish_race(state.finish);
}
const sgn::retail::PlayableInput &input() {return state.held;}
Action poll(unsigned tick) {
    auto &session=gu_session();
    auto &s=session.state();
    const auto pad=poll_controls();
    const auto pressed=pressed_buttons();
    if(net::active()) {
        state.held=pad;
        if(camera_pressed() && s.clock.phase==2) {
            sgpgu::cycle_camera(session);++state.changes;
        }
        return net::step(tick,s)?Action::drive:Action::hold;
    }
    if(state.finished) {
        const bool confirm=(pressed & (PSP_CTRL_CROSS|PSP_CTRL_CIRCLE|PSP_CTRL_START))!=0;
        state.held={};
        const auto slot=s.controls.controllers[0].vehicle;
        const auto &f=s.vehicles.startup[slot].fields_768c;
        if(s.simulation_tick==state.finish_tick)
            sgpmusic::finish(s.vehicles.race[slot].finish_state+1u,s.level.game_type==3);
        if(f[6] || f[11])sgpmusic::results();
        if(f[10]>=120 && f[10]<=180)sgpmusic::fade(180-f[10]);
        s.audio_stream.playback_active=sgpmusic::finish_playing();
        // Publish one edge exactly once, even when two ticks share a frame.
        auto &flow=s.normal_finish;
        flow.confirm_pressed=unsigned(confirm);
        if(!confirm) flow.confirm_consumed=0;
        return Action::drive;
    }
    if(pause_pressed() && tick>1) {
        state.paused=!state.paused;
        state.choice=0;
    }
    if(state.paused) {
        if(pressed & PSP_CTRL_UP)state.choice=(state.choice+2)%3;
        if(pressed & PSP_CTRL_DOWN)state.choice=(state.choice+1)%3;
        if(pressed & PSP_CTRL_TRIANGLE)return Action::restart;
        if(pressed & PSP_CTRL_SELECT)return Action::exit;
        if(!(pressed & PSP_CTRL_CROSS))return Action::hold;
        if(state.choice==1)return Action::restart;
        if(state.choice==2)return Action::exit;
        state.paused=false;
    }
    if(camera_pressed() && s.clock.game_mode==2 && s.clock.phase==2) {
        sgpgu::cycle_camera(session);
        ++state.changes;
    }
    state.held=pad;
    return Action::drive;
}
void observe(sgpgu::Session &session) {
    sgpgu::hud_tick(session);
    auto &s=session.state();
    auto slot=s.controls.controllers[0].vehicle;
    const auto &p=s.vehicles.physics[slot];
    if(state.finished) {
        state.leaving=s.normal_finish.menu_requested!=0;
        if(state.leaving)s.audio_stream.playback_active=0;
        return;
    }
    // Count the post-tick control bytes the simulation has actually accepted.
    if(s.clock.game_mode!=1 && s.clock.phase==2) {
        ++state.pad_ticks;
        state.gas+=p.input.throttle!=0;
        state.brake+=p.input.brake!=0;
        state.left+=p.input.left!=0;
        state.right+=p.input.right!=0;
        state.boost+=p.input.turbo!=0;
        state.reset+=state.held.reset;
        for (unsigned i=0;i<6;++i)
            if (s.vehicles.race[i].active==1)
                state.top_speed[i]=std::max(state.top_speed[i],
                    unsigned(std::abs(s.vehicles.physics[i].speed)*2.16f));
    }
    if(net::active()){net::after_tick(s);return;}
    const auto &r=s.vehicles.race[slot];
    bool complete=false;
    // At time-up 443804 freezes the score and emits the final award.
    // Let the original end countdown play before covering it with results.
    if (s.clock.game_mode==3) complete=!s.clock.remaining_ticks && s.clock.phase==3;
    if (s.clock.game_mode==4) {
        if (r.lap_index>=0 && (s.ghosts.roles[0].active || s.ghosts.roles[1].active))
            ++state.ghost_ticks;
        if(s.ghosts.roles[2].active || s.ghosts.roles[3].active)++state.session_ghost_ticks;
        if(r.lap_index>int(state.timed_laps) && r.split_timer>0) {
            state.timed_laps=unsigned(r.lap_index);
            state.split_ms=milliseconds(unsigned(r.split_timer));
            state.pending_lap=true;
            state.improved_lap=!state.finish.lap_ms || state.split_ms<state.finish.lap_ms;
            if(state.improved_lap) {
                capture_finish(s,slot);
                const auto cursor=s.replays.cursor({0});
                state.best_frames=cursor>=sgn::retail::ReplayBank::header_bytes ?
                    (cursor-sgn::retail::ReplayBank::header_bytes)/sgn::retail::ReplayBank::frame_bytes:0;
            }
            // In live play only the pause menu ends a time trial. Keep
            // ticking the same session and let the next lap start in 443630.
            state.finished=false;
            state.finish_tick=s.simulation_tick;
        }
        return;
    }
    if (s.clock.game_mode==2) {
        for(unsigned i=0;i<s.finish.count && i<s.finish.order.size();++i)
            if(s.finish.order[i]==slot)complete=true;
    }
    if (complete) capture_finish(s,slot);
}
void presentation(unsigned preset,unsigned mode,unsigned sprites) {
    if(const char *msg=net::notice())draw_notice(msg,77,0xff42ecff);
    state.preset=preset;state.mode=mode;
    state.sprites+=sprites;
    if(sprites)++state.hud_frames;
}
void report(char *out,unsigned size) {
    auto &s=gu_session().state();
    const auto player=s.controls.controllers[0].vehicle;
    const auto &r=s.vehicles.race[player];
    std::snprintf(out,size,
        "PLAYER tick=%u slot=%u pad_ticks=%u gas=%u brake=%u left=%u right=%u turbo=%u reset=%u "
        "camera=%u preset=%u changes=%u hud_frames=%u hud_draws=%u place=%u lap=%d time=%d finished=%u paused=%u "
        "game=%u grid=%u remaining=%u lap_index=%d lap_ms=%u score=%u best_mask=%u",
        unsigned(s.simulation_tick),unsigned(player),state.pad_ticks,
        state.gas,state.brake,state.left,state.right,state.boost,state.reset,state.mode,state.preset,
        state.changes,state.hud_frames,state.sprites,unsigned(r.place)+1,
        std::clamp(int(r.race_index),0,int(s.clock.lap_count)),int(r.race_timer),
        unsigned(state.finished),unsigned(state.paused),s.level.game_type,net::active()?net::race.cpu+net::race.players:unsigned(player)+1,
        s.clock.remaining_ticks,int(r.lap_index),state.finish.lap_ms,state.finish.score,state.finish.best_mask);
    if (s.level.game_type==4) {
        const auto &role=s.ghosts.roles[s.trial_selection.availability[0] ? 1:0];
        const auto len=std::strlen(out);
        if (len<size) std::snprintf(out+len,size-len,
            " ghost_slot=%u ghost_ms=%u ghost_ticks=%u ghost_saved=%u ghost_frames=%u"
            " timed_laps=%u split_ms=%u session_ghost_ticks=%u",
            role.vehicle,role.lap_ticks<7200 ? milliseconds(role.lap_ticks):0u,
            state.ghost_ticks,unsigned(state.ghost_saved),state.best_frames,
            state.timed_laps,state.split_ms,state.session_ghost_ticks);
    }
}
} // namespace sgpplay
