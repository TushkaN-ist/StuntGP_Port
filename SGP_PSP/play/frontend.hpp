#pragma once
namespace sgn::retail {struct RaceSessionLaunch; struct RaceSessionState;}
namespace sgpplay {
void select_race(unsigned track,unsigned model);
void configure_race(sgn::retail::RaceSessionLaunch &);
void configure_grid(sgn::retail::RaceSessionState &);
unsigned track_id();
unsigned model_id();
unsigned selected_music();
const char *track_title();
bool frontend(bool returning);
}
