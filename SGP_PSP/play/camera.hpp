#pragma once
#include "../gu/scene.hpp"

namespace sgpgu {
// One immutable GE view derived from the session's active controller.
struct PlayerCamera {
    Matrix view, projection;
    float tan_x{}, tan_y{}, znear{}, zfar{};
    unsigned player{}, preset{}, mode{};
    bool hide_player{};
    float eye[3]{};
};

PlayerCamera player_camera(Session &session);
void cycle_camera(Session &session);
} // namespace sgpgu
