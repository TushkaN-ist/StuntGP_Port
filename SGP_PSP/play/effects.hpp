#pragma once
namespace sgn::retail { struct AudioBufferId; }
namespace sgpaudio {
// Selected before constructing RaceSession. The headless modes stay silent.
inline unsigned mode = 2;  // 0 silent, 1 effects, 2 effects + race music
void start();
void pause(bool paused);
void stop();
void report(char *out, unsigned size);
void menu_sound(sgn::retail::AudioBufferId id);
// The menu owns its device. Consume the last snapshot after frontend returns.
void menu_report(char *out, unsigned size);
}
