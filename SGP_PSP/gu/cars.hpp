#pragma once
#include "scene.hpp"

namespace sgpgu {
// One bit per race slot. Visibility changes skip pose calculation only.
void update_cars(Session&, Meshes&, unsigned visible_mask);

// 4182A1..4182CF. The last second alternates five translucent ticks with
// three solid ticks. The simulation owns the countdown, including on pause.
constexpr bool recovery_translucent(unsigned hold) noexcept
{
    return hold >= 60 || (hold & 7u) >= 3;
}

// Only needed in the translucent car pass. Reuse the resident GE vertices.
class RecoveryView {
    float x,y,z;
    unsigned face{};
public:
    RecoveryView(const Matrix& model, float eye_x, float eye_y, float eye_z);
    unsigned indices(const Mesh&, const Batch&, std::uint16_t* out);
};
} // namespace sgpgu
