#pragma once
#include <array>
#include <cstdint>

namespace sgn::vita
{
// Written and sampled on the game thread. The direction and polygon count
// travel together, including when more than one camera is rendered.
struct RaceView
{
    std::uint64_t tick{};
    std::array<float, 3> forward{};
    unsigned polygons{}, detail{};
    bool valid{};
};

struct RaceViewWindow
{
    // The normal race uses one view. For split views retain the busiest view
    // of the frame so its direction still describes its polygon count.
    inline static RaceView current{};
    inline static bool capturing{};

    static void begin(std::uint64_t tick, bool capture)
    {
        current = {};
        current.tick = tick;
        capturing = capture;
    }

    void record()
    {
        if (!current.valid)
            return;
        ++frames;
        total += current.polygons;
        if (!peak.valid || current.polygons > peak.polygons)
            peak = current;
    }

    unsigned frames{};
    std::uint64_t total{};
    RaceView peak{};
};
}
