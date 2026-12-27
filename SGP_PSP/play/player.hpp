#pragma once
#include "../gu/scene.hpp"
#include "progress.hpp"
namespace sgn::retail { struct PlayableInput; }
namespace sgpplay {
enum class Action { drive, hold, restart, exit };
void begin();
Action poll(unsigned tick);
bool paused();
unsigned pause_choice();
bool finished();
bool leaving_results();
bool lap_pending();
Result race_result();
void commit_finish();
const sgn::retail::PlayableInput &input();
void observe(sgpgu::Session&);
void report(char *out,unsigned size);
void draw_menu(sgpgu::Session&);
void init_race_overlay(sgpgu::Session&);
void draw_notice(const char *text,float y,unsigned color);
void presentation(unsigned preset,unsigned mode,unsigned sprites);
}
