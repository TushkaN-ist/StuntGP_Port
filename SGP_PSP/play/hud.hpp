#pragma once
#include "../gu/scene.hpp"

namespace sgpgu {
void hud_init(Session &session);
// Once per 60 Hz simulation step, even when skipping the GU frame.
void hud_tick(Session &session);
void hud_report(char *out,unsigned size);
// Append the single-player HUD after the 3D scene, inside the active GU list.
unsigned hud_draw(Session &session);
void hud_shutdown();
}
