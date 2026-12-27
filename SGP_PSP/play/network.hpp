#pragma once
#include "progress.hpp"
namespace sgn::retail { struct RaceSessionState; }

namespace sgpplay::net {
enum Link { adhoc, direct, relay };
struct Options {
    unsigned link=adhoc, profile=1, port=27317, room=1, smooth=4, players=2;
    unsigned ip[4]{192,168,1,2};
    bool host=true;
};
inline Options options;
struct Summary {
    unsigned players{},local=6,bots{};
    unsigned track{}, model[6]{}, place[6]{}, ms[6]{}, best[6]{}, cpu{}, laps{}, skill{}, smooth{};
    bool done{};
    char message[64]{};
};
inline Summary race;
void initialize(void (*logger)(const char*));
bool connect(unsigned car,unsigned track);
const char *status();
int lobby(); // -1 error, 0 connecting, 1 matched, 2 launch
void close();
bool joined();
bool busy();
bool is_ready(unsigned seat);
void set_ready(bool value);
void select_car(unsigned model);
void select_track(unsigned track,unsigned laps,unsigned cpu,unsigned skill);
bool active();
void cancel();
void load_stage(const char *stage);
void load_failed(const char *reason);
bool step(unsigned tick,sgn::retail::RaceSessionState &s);
unsigned extra_step(unsigned due);
void after_tick(const sgn::retail::RaceSessionState&);
const char *notice();
bool stopping();
void shutdown();
} // namespace sgpplay::net
