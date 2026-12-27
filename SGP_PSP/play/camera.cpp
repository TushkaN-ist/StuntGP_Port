#include "camera.hpp"
#include "sgn/retail_camera_frame_session.hpp"
#include "sgn/retail_camera_initialization.hpp"
#include "sgn/retail_camera_vehicle.hpp"
#include "sgn/retail_world_view_prefix.hpp"
#include <cmath>

namespace sgpgu {
namespace {
using namespace sgn::retail;

CameraEffectTargets effect_targets(RaceSessionState &s)
{
    CameraEffectTargets targets{};
    for (unsigned i = 0; i < 6; ++i) {
        targets.vehicles[i] = &s.vehicles.physics[i];
        targets.active[i] = unsigned(s.vehicles.race[i].active);
    }
    return targets;
}

void publish_lens(RaceSessionState &s, const CameraState &camera)
{
    s.frame_projection = camera.projection;
    s.inverse_depth_scale = camera.inverse_depth_scale;
    s.depth_offset = camera.depth_offset;
}
} // namespace

void cycle_camera(Session &session)
{
    // Same four presets and vehicle-effect reset as 446BB0 in the pause menu.
    auto &s = session.state();
    auto &pad = s.controls.controllers[0];
    if (pad.active != 1 || pad.vehicle >= 6) return;
    const unsigned next = s.selected_camera_preset % 4 + 1;
    auto settings = s.vehicles.camera_snapshot(pad.vehicle);
    auto targets = effect_targets(s);
    camera_apply_preset(pad.camera, settings, next, s.selected_camera_preset,
                        camera_vehicle_reset_adapter(targets), s.shared_model_identity);
    s.vehicles.store_camera_settings(pad.vehicle, settings);
    publish_lens(s, pad.camera);
}

PlayerCamera player_camera(Session &session)
{
    auto &s = session.state();
    auto &pad = s.controls.controllers[0];
    if (s.split_setting || pad.active != 1 || pad.vehicle >= 6)
        throw sgn::FormatError("PSP GU needs a single active camera");
    s.controls.current = 0;
    auto world = camera_frame_world(session);
    auto targets = effect_targets(s);
    // 405210 already advances chase, collision, orbit and lens in driver.tick.
    // Only the retained 402E90 publication is needed by the GU. The earlier
    // entity pass also advances path playback in mode 3, so preserve it there.
    auto prepare = [&] {
        camera_prepare_view(s.controls, s.camera_lifecycle, s.camera_presentation, s.camera_session,
                            world.splines, {}, camera_vehicle_reset_adapter(targets),
                            s.shared_model_identity, &s.view_matrices);
        publish_lens(s, pad.camera);
    };
    if (pad.camera.mode == 3) prepare();
    apply_requested_viewport(s.viewport);
    reset_view_matrix_cursor(s.view_matrices);
    prepare();
    const auto frame = camera_frame_snapshot(world);
    const auto &camera = frame.camera();
    s.frame_world_view = frame.world_to_view();

    PlayerCamera out{};
    out.player = pad.vehicle;
    out.mode = camera.mode;
    out.preset = s.selected_camera_preset;
    out.hide_player = camera.mode == 6;
    out.eye[0] = camera.position.x;
    out.eye[1] = camera.position.y;
    out.eye[2] = camera.position.z;
    // Source coordinates are right, down, forward. GE uses right, up, back.
    for (unsigned i = 0; i < 16; ++i) {
        const float value = s.frame_world_view[i];
        if (!std::isfinite(value)) throw sgn::FormatError("invalid PSP camera matrix");
        out.view.m[i] = (i % 4 == 1 || i % 4 == 2) ? -value : value;
    }
    // Hor+ matches the Vita's 960x544 view at the same physical aspect.
    constexpr float wide = (480.f / 272.f) / (4.f / 3.f);
    const float px = camera.projection[0] / wide, py = camera.projection[5];
    out.znear = frame.near_clip();
    out.zfar = frame.far_clip();
    if (!(px > 0 && py > 0 && out.znear >= 32 && out.zfar > out.znear))
        throw sgn::FormatError("invalid PSP camera frustum");
    out.tan_x = 1.f / px;
    out.tan_y = 1.f / py;
    // Preserve the Vita world shader's perspective divisor (eye.z + 1).
    // Map its near/far planes into the GE's symmetric clip-depth range.
    const float n = out.znear + 1.f, f = out.zfar + 1.f;
    const float a = (f + n) / (f - n), b = a - 2.f * f * n / (f - n);
    out.projection = Matrix{{px,0,0,0, 0,py,0,0, 0,0,-a,-1, 0,0,b,1}};
    return out;
}
} // namespace sgpgu
