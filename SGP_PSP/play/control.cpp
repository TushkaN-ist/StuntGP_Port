#include "control.hpp"
#include "sgn/assets.hpp"
#include <pspctrl.h>

namespace sgpplay {
namespace {
using sgn::retail::PlayableInput;
unsigned previous{}, pressed{};

constexpr PlayableInput map_pad(unsigned buttons, unsigned lx)
{
    // PlayableDriver expands Triangle into the three retail pad actions.
    // D-pad Up is reserved for the PSP camera. PlayableDriver owns the
    // Select edge and the digital steering, brake and throttle priorities.
    PlayableInput keys{};
    keys.throttle = (buttons & PSP_CTRL_RTRIGGER) != 0;
    keys.brake = (buttons & PSP_CTRL_LTRIGGER) != 0;
    keys.left = (buttons & PSP_CTRL_LEFT) != 0 || lx < 96;
    keys.right = (buttons & PSP_CTRL_RIGHT) != 0 || lx > 160;
    keys.turbo = (buttons & PSP_CTRL_SQUARE) != 0;
    keys.stunt = (buttons & PSP_CTRL_TRIANGLE) != 0;
    keys.shift = (buttons & PSP_CTRL_CROSS) != 0;
    keys.reset = (buttons & PSP_CTRL_SELECT) != 0;
    return keys;
}

} // namespace

void init_controls()
{
    previous = pressed = 0;
    if (sceCtrlSetSamplingCycle(0) < 0 || sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG) < 0)
        throw sgn::FormatError("PSP pad initialization failed");
}

PlayableInput poll_controls()
{
    SceCtrlData pad{};
    pressed = 0;
    if (sceCtrlPeekBufferPositive(&pad,1) <= 0)
        return {};
    pressed = pad.Buttons & ~previous;
    previous = pad.Buttons;
    return map_pad(pad.Buttons,pad.Lx);
}

bool pause_pressed() noexcept { return (pressed & (PSP_CTRL_START|PSP_CTRL_CIRCLE)) != 0; }
bool camera_pressed() noexcept { return (pressed & PSP_CTRL_UP) != 0; }
unsigned pressed_buttons() noexcept { return pressed; }
} // namespace sgpplay
