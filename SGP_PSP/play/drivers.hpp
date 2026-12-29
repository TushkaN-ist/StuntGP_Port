#pragma once

namespace sgn::retail { struct RaceSessionState; }

namespace sgpplay::drivers {
// Network seats are P1..P6 in reverse grid order. The grid also contains
// the AI cars at the front. No seat index is a split-screen controller ID.
struct Roster {
    unsigned local{}, count{}, model[6]{}, last{};
    unsigned camera_mode[6]{};
    unsigned leader{}, bots{};
    struct Profile { unsigned skill{}, mode{}; } reserves[5]{};
};
inline Roster roster{};
inline void configure(unsigned local,unsigned players,const unsigned *models) {
    roster={local,players};
    for(unsigned i=0;i<players && i<6;++i)roster.model[i]=models[i];
}
inline void reset() { roster={}; }
inline bool active() { return roster.count!=0; }
inline unsigned slot(unsigned index) { return roster.last-index; }
inline bool human(unsigned grid_slot) {
    const unsigned seat=roster.last-grid_slot;
    return seat<roster.count && !(roster.bots&(1u<<seat));
}
inline bool remote(unsigned grid_slot) { return human(grid_slot) && grid_slot!=slot(roster.local); }
// The host alone runs rival AI. Guests also receive snapshots for the
// non-human cars, which must not borrow a player controller.
inline bool replica(unsigned grid_slot) {
    return active() && grid_slot<=roster.last && grid_slot!=slot(roster.local) &&
           (roster.local!=roster.leader || human(grid_slot));
}
// Seat numbers and grid slots never move. Masks use network seat bits.
void takeover(sgn::retail::RaceSessionState &s, unsigned leader, unsigned bot_mask, unsigned finished_mask);
}
