#pragma once
#include "sgn/playable_driver.hpp"

namespace sgpplay {
void init_controls();
// Poll once per display update, even while paused. Reuse the held driving
// actions across fixed steps. Pause and camera edges belong to this sample.
sgn::retail::PlayableInput poll_controls();
bool pause_pressed() noexcept;
bool camera_pressed() noexcept;
unsigned pressed_buttons() noexcept;
} // namespace sgpplay
