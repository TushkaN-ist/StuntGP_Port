#pragma once
#include <iterator>
#include <cstdint>

namespace sgn::retail::detail
{
// Viewport selectors from the five arms of the 442640 jump table.
// Single-screen keeps the caller's player. Split-screen replaces it before
// every view. The caller still restores the primary player after this pass.
template<class Player, class Draw>
inline void draw_player_views(std::uint32_t split, Player &current, Draw &&view)
{
    struct Layout { unsigned first, count; };
    static constexpr Layout layouts[] = {{1,1},{6,2},{8,2},{10,3},{13,4}};
    if (split >= std::size(layouts)) return;
    const auto layout = layouts[split];
    for (unsigned i=0; i<layout.count; ++i)
    {
        if (split) current = i;
        view(layout.first+i);
    }
}
}
