#pragma once
#include <array>
namespace sgn::vita
{
// Immutable value copied into the list. No PMD pointer crosses the render thread.
struct WorldState
{
    std::array<float,4> view{}; // actual scale XY, centre XY, including split-screen
    std::array<float,12> matrix{1,0,0,0, 0,1,0,0, 0,0,1,0};
    // ambient RGB and highlight scale, then rows of direction, RGB, half-vector
    std::array<float,40> lights{};
    bool transformed{}, lit{}, base_track{};
};
}
