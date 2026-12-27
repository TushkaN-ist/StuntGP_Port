// PS Vita input mapping: SceCtrl (analog stick + buttons) → DIK codes.
// Replaces menu_directinput_win32 on the Vita platform.
// Buttons map to the same DIK codes the game expects from DirectInput.
#include <cstdint>
#include <cstring>

// sceCtrl button masks (from SceCtrl.h)
enum VitaButtons : std::uint32_t
{
    VITA_SELECT = 1u << 24,
    VITA_START = 1u << 23,
    VITA_UP = 1u << 20,
    VITA_RIGHT = 1u << 19,
    VITA_DOWN = 1u << 18,
    VITA_LEFT = 1u << 17,
    VITA_LTRIGGER = 1u << 16,
    VITA_RTRIGGER = 1u << 15,
    VITA_TRIANGLE = 1u << 12,
    VITA_CIRCLE = 1u << 11,
    VITA_CROSS = 1u << 10,
    VITA_SQUARE = 1u << 9,
};

// DIK codes (DirectInput key constants, matching the game's expectations)
enum DIK : std::uint32_t
{
    DIK_ESCAPE = 0x01,
    DIK_RETURN = 0x1C,
    DIK_SPACE = 0x39,
    DIK_LEFT = 0xCB,
    DIK_RIGHT = 0xCD,
    DIK_UP = 0xC8,
    DIK_DOWN = 0xD0,
    DIK_W = 0x11,
    DIK_A = 0x1E,
    DIK_S = 0x1F,
    DIK_D = 0x20,
    DIK_LSHIFT = 0x2A,
    DIK_LCONTROL = 0x1D,
    DIK_F1 = 0x3B,
    DIK_TAB = 0x0F,
};

struct VitaCtrlState
{
    std::uint32_t buttons;  // SceCtrlData.buttons
    std::uint8_t lx;       // left stick X (0-255, center 128)
    std::uint8_t ly;       // left stick Y (0-255, center 128)
    std::uint8_t rx;       // right stick X
    std::uint8_t ry;       // right stick Y
    std::uint64_t timestamp;
};

struct DIKState
{
    std::uint32_t dik_keys[8];  // up to 8 concurrent DIK codes
    std::uint32_t count;
    std::int16_t axis_x;       // analog X (-128 to 127)
    std::int16_t axis_y;       // analog Y
};

// Map a single Vita button mask to a DIK code (0 = unmapped)
static std::uint32_t map_button(std::uint32_t buttons) noexcept
{
    // Cross (confirm) → Return
    if (buttons & VITA_CROSS)
        return DIK_RETURN;
    // Circle (cancel) → Escape
    if (buttons & VITA_CIRCLE)
        return DIK_ESCAPE;
    // Triangle → Space (jump/handbrake)
    if (buttons & VITA_TRIANGLE)
        return DIK_SPACE;
    // D-pad
    if (buttons & VITA_UP)
        return DIK_UP;
    if (buttons & VITA_DOWN)
        return DIK_DOWN;
    if (buttons & VITA_LEFT)
        return DIK_LEFT;
    if (buttons & VITA_RIGHT)
        return DIK_RIGHT;
    // Start → Tab (menu)
    if (buttons & VITA_START)
        return DIK_TAB;
    // Select → F1
    if (buttons & VITA_SELECT)
        return DIK_F1;
    // L trigger → W (accelerate)
    if (buttons & VITA_LTRIGGER)
        return DIK_W;
    // R trigger → S (brake)
    if (buttons & VITA_RTRIGGER)
        return DIK_S;
    // Square → A (steer left)
    if (buttons & VITA_SQUARE)
        return DIK_A;
    return 0;
}

// Full per-frame input mapping: SceCtrl poll result → DIK state for the game.
extern "C" void vita_map_input(const VitaCtrlState *ctrl, DIKState *out) noexcept
{
    std::memset(out, 0, sizeof(DIKState));
    out->count = 0;

    // Button mapping: each active button produces a DIK code
    static const std::uint32_t vita_masks[] = {
        VITA_CROSS,   VITA_CIRCLE, VITA_TRIANGLE, VITA_SQUARE,
        VITA_UP,      VITA_DOWN,   VITA_LEFT,     VITA_RIGHT,
        VITA_START,   VITA_SELECT, VITA_LTRIGGER, VITA_RTRIGGER,
    };
    static const std::uint32_t dik_codes[] = {
        DIK_RETURN, DIK_ESCAPE, DIK_SPACE, DIK_A,
        DIK_UP,     DIK_DOWN,   DIK_LEFT,  DIK_RIGHT,
        DIK_TAB,    DIK_F1,     DIK_W,     DIK_S,
    };

    for (unsigned i = 0; i < 12; ++i)
    {
        if (ctrl->buttons & vita_masks[i])
        {
            if (out->count < 8)
                out->dik_keys[out->count] = dik_codes[i];
            ++out->count;
        }
    }

    // Analog stick → axis (deadzone 32, scale to ±128)
    const std::int32_t lx = static_cast<std::int32_t>(ctrl->lx) - 128;
    const std::int32_t ly = static_cast<std::int32_t>(ctrl->ly) - 128;
    const std::int32_t deadzone = 32;
    if (lx > deadzone || lx < -deadzone)
        out->axis_x = static_cast<std::int16_t>(lx * 2);
    if (ly > deadzone || ly < -deadzone)
        out->axis_y = static_cast<std::int16_t>(ly * 2);
}
