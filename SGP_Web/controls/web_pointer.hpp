#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <emscripten.h>

namespace sgn::web_pointer {
// The wide frontend and the pause panel both keep a centred 640x480 UI.
// The page supplies coordinates relative to the canvas *image*, without bars.
struct Point {
    float x{}, y{};
    bool tap{}, moved{};
    explicit operator bool() const { return tap || moved; }
    bool inside(float left, float top, float right, float bottom) const {
        return x >= left && y >= top && x < right && y < bottom;
    }
};

inline Point poll() {
    // Take one motion sample only. A parked mouse must never undo a keypress.
    unsigned sample = EM_ASM_INT({
        const tap = Module['pointerTap'];
        const p = tap || Module['pointerHover'];
        if (!p) return 0;
        Module['pointerTap'] = Module['pointerHover'] = null;
        if (!(p.x >= 0 && p.x <= 1 && p.y >= 0 && p.y <= 1)) return 0;
        return (tap ? 0x80000000 : 0x40000000) |
               (Math.round(p.y * 16384) << 15) | Math.round(p.x * 16384);
    });
    if (!sample) return {};
    return {320.f + ((sample & 32767) / 16384.f - .5f) * (480.f * 960 / 544),
            ((sample >> 15) & 32767) * (480.f / 16384),
            bool(sample & 0x80000000u), bool(sample & 0x40000000u)};
}

// Keep only the buttons of the most recently drawn page. Record the real
// animated position and localized text box extents, not a screen-specific grid.
struct Row {
    unsigned child{}, index{};
    float x{}, y{}, half_width{}, half_height{};
};
inline std::array<Row, 64> rows{};
inline unsigned used{}, owner{};
inline Row drawing{};
inline void begin_page(unsigned page) {
    owner = page;
    used = 0;
    drawing = {};
}
inline void box(float x, float y, float left, float height) {
    if (drawing.child && used < rows.size()) {
        rows[used++] = {drawing.child, drawing.index, x, y, x - left + 2, height * .5f + 2};
    }
}
inline const Row *hit(Point p) {
    const Row *best = nullptr;
    float distance{};
    for (unsigned i = used; i; --i) {
        const auto &r = rows[i-1];
        const float dy = std::abs(r.y - p.y);
        if (dy < r.half_height && std::abs(p.x - r.x) <= r.half_width && (!best || dy < distance)) {
            distance = dy;
            best = &r;
        }
    }
    return best;
}
} // namespace sgn::web_pointer
