#include "frontend.hpp"
#include "drivers.hpp"
#include "catalog.hpp"
#include "progress.hpp"
#include "ghost.hpp"
#include "sgn/race_session.hpp"
#include "sgn/spline_resolution.hpp"
#include <algorithm>
#include <bit>

namespace sgpplay {
namespace {
const TrackInfo *level=&tracks.front();
unsigned selected=cars.front().model;
// In the original frontend, entry 25 resolves to CHALL1 and id 21 has
// its own dynamics and tyres but reuses the geometry of Car4.
constexpr TrackInfo bowl{"STUNT BOWL","CHALL1",nullptr,nullptr,25,9,1,false,0,
                         "sound/Music/Track9.wav",nullptr,"Sky2",""};
unsigned ticks(unsigned ms) { return unsigned((std::uint64_t(ms)*60u+500)/1000); }
}
void select_race(unsigned track,unsigned model) {
    if (mode()==Mode::stunt || (mode()==Mode::championship && series().bonus)) {
        level=&bowl;
        selected=21;
        return;
    }
    const auto t=std::find_if(tracks.begin(),tracks.end(),[&](const auto &v){return v.id==track;});
    if (t==tracks.end() || model<1 || model>20) throw sgn::FormatError("invalid race selection");
    level=&*t;
    selected=model;
}
void configure_race(sgn::retail::RaceSessionLaunch &launch) {
    using sgn::retail::SessionMode;
    const bool challenge=level==&bowl;
    launch.mode=challenge ? SessionMode::challenge :
                mode()==Mode::time_trial ? SessionMode::time_trial : SessionMode::normal_race;
    if (challenge) {
        const auto seconds=mode()==Mode::championship ? series().challenge_seconds : 90u;
        launch.challenge_ticks=60u*seconds;
    }
    launch.level_name=level->level_name;
    launch.model=challenge ? 4u : selected;
    launch.configuration=selected;
    if (settings().name[0]) launch.player_name=settings().name;
}

void configure_grid(sgn::retail::RaceSessionState &s) {
    // Called from RaceSession before 445120. This must precede asset
    // requests, camera selection, the two grid placements and 40BB00.
    const bool team=mode()==Mode::arcade || mode()==Mode::championship;
    const bool linked=drivers::active();
    auto &players=drivers::roster;
    if (linked && (mode()!=Mode::exhibition || !exhibition.laps || exhibition.difficulty>2 ||
                   exhibition.opponents>5 || players.count<2 || players.count>exhibition.opponents+1 ||
                   players.local>=players.count))
        throw sgn::FormatError("invalid network grid");
    for(unsigned i=0;i<players.count;++i)
        if(!players.model[i] || players.model[i]>20)throw sgn::FormatError("invalid network vehicle");
    auto practice=mode()==Mode::exhibition ? exhibition_grid(linked ? players.model[0] : selected) : Series{};
    if (linked) {
        // Keep the first N CPU entries from the host's difficulty table.
        // Players always drive stock cars independent of their save files.
        players.last=practice.grid-1;
        const unsigned cpu=practice.grid-players.count;
        // Keep the remaining Exhibition driver profiles for disconnects.
        // The driver can change while the car and its tuning stay on track.
        for(unsigned i=0;i+1<players.count;++i) {
            const auto &rival=practice.roster[players.count-2-i];
            players.reserves[i]={rival.ai_skill,rival.ai_mode};
        }
        for(unsigned i=0;i<cpu;++i)practice.roster[i]=practice.roster[i+players.count-1];
        for(unsigned i=0;i<players.count;++i) {
            auto &car=practice.roster[drivers::slot(i)];
            car=stock_car(players.model[i]);
            car.name[0]='P';car.name[1]=char('1'+i);car.name[2]=car.name[3]=0;
        }
        // The HUD identifies each racer by skin. Every car WAD contains
        // grid1..grid7, including the specials. Give the humans priority.
        bool used[8]{};
        for (unsigned n=practice.grid;n;--n) {
            auto &skin=practice.roster[n-1].livery;
            if (skin<1 || skin>7) throw sgn::FormatError("invalid network car skin");
            while (used[skin]) skin=skin==7 ? 2 : skin+1;
            used[skin]=true;
        }
    }
    const auto &grid=team ? series() : practice;
    const bool solo=s.options.game_type!=2;
    if (team && (!grid.active || grid.model!=selected || grid.track!=level->id))
        throw sgn::FormatError("round does not match the saved series");
    const unsigned player=solo ? 0u : linked ? drivers::slot(players.local) : grid.grid-1u;
    if (player>=6) throw sgn::FormatError("invalid player grid position");
    s.trial_selection.split_selection=player;
    s.selection={};
    const unsigned participants=solo?1u:team?6u:practice.grid;
    for (unsigned i=0;i<participants;++i) {
        const auto car=solo && !team ? stock_car(selected,level==&bowl ? 8u:0u) : grid.roster[i];
        if (!car.model || car.model>21 || (i==player && car.model!=selected))
            throw sgn::FormatError("invalid car in frontend grid");
        auto &dst=s.selection[i];
        dst.kind=2;
        const bool human=i==player || drivers::human(i);
        dst.control=human ? 0u:1u;
        dst.model=dst.config=car.model;
        dst.livery=car.livery;
        dst.tyre=car.tyre;
        dst.ai_skill=human ? 1u : car.ai_skill;
        dst.ai_mode=car.ai_mode;
        std::copy_n(car.name,3,dst.name.begin());
        dst.configuration.present=1;
        std::copy_n(car.tuning,64,dst.configuration.tuning_words.begin());
    }
    auto &o=s.options;
    o.render_b=mode()==Mode::time_trial || (mode()==Mode::exhibition && exhibition.laps) ? 0u:1u;
    o.music=level->music;
    o.laps=solo ? 1u : team ? grid.laps : exhibition.laps ? exhibition.laps : level->laps;
    // 41DA70 uses the lap record to classify trailing AI. Leave the authored
    // track record in place on both peers, regardless of either save file.
    if (linked) return;
    const auto &best=records(level->id);
    if (level==&bowl) o.record=7200;
    else if (mode()==Mode::time_trial && trial_target_ms(level->id)) {
        o.record=ticks(trial_target_ms(level->id));
        // A single timed lap: 443115 selects the player's best recording
        // when available, otherwise the authored reference from replays.wad.
        // This is a playback flag only. Qualification is saved by finish_race.
        if (!ghost::load(s,level->id,best.lap_ms))
            s.trial_selection.previous_completed=1;
    }
    if (best.lap_ms && (!o.record || ticks(best.lap_ms)<o.record)) o.record=ticks(best.lap_ms);
    if (!solo && best.time_ms) o.record_f004=ticks(best.time_ms);
    if (mode()!=Mode::time_trial) o.record_f00c=best.score;
}
void drivers::takeover(sgn::retail::RaceSessionState &s, unsigned leader, unsigned bot_mask, unsigned finished_mask) {
    const unsigned converted=bot_mask&~roster.bots;
    const bool promoted=leader==roster.local && leader!=roster.leader;
    // Update both the start settings and the live driver. The countdown
    // can still configure the field after a handover near the grid.
    for(unsigned seat=0;seat<=roster.last;++seat) {
        const unsigned bit=1u<<seat, index=slot(seat);
        if(seat<roster.count && !(bot_mask&bit))continue;
        auto &car=s.vehicles.physics[index];
        auto &r=s.vehicles.race[index];
        if(seat<roster.count && (converted&bit)) {
            // N seats have N-1 spare profiles. The last guest shares P1's
            // profile so lost or batched departure notices cannot change it.
            const auto &profile=roster.reserves[seat+1==roster.count?0u:seat];
            auto &settings=s.cars[index].settings;
            auto &selection=s.selection[index];
            selection.control=1;
            selection.ai_skill=settings.ai_skill=profile.skill;
            selection.ai_mode=settings.ai_mode=profile.mode;
            auto &driver=s.vehicles.drivers[index];
            driver.skill=float(profile.skill);
            driver.mode=float(std::bit_cast<int>(profile.mode));
            if(s.clock.phase>=2) {
                car.upgrade_active=1;
                const auto &v=s.gameplay.values;
                choose_race_torque_curve(driver,car,{v[15],v[16],v[17]});
            }
        }
        // A new leader acquires every CPU. An existing leader acquires
        // only the disconnected guests, preserving earlier AI decisions.
        if(leader!=roster.local || (!promoted && !(converted&bit)))continue;
        car.energy_exempt=(finished_mask&bit)!=0;
        car.input={};
        r.control_enabled=0;
        r.respawn_requested=0;
        if(s.clock.phase>=2) {
            r.automatic_drive=0;
            s.vehicles.ai[index].steering_ramp_ticks=0;
        }
        // Replicas do not project all three AI paths. Seed the local search
        // on the current section so it cannot start on a different loop.
        if(s.automatic.routes) {
            const auto paths=resolve_ai_routes(s.automatic.routes,0x406b10);
            const float laps=r.progress*.01f;
            for(unsigned j=0;j<paths.size();++j)
                r.route_indices[j]=int((laps-int(laps))*paths[j].descriptor.point_count);
        }
    }
    roster.leader=leader;
    roster.bots=bot_mask;
}
unsigned track_id() {return level->id;}
unsigned model_id() {return selected;}
unsigned selected_music() {return level->music;}
const char *track_title() {return level->name;}
}
