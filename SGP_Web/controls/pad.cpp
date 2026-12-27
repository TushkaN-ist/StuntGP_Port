#include <psp2/ctrl.h>
#include <emscripten.h>
#include "sgn/race_session.hpp"
#include "sgn/retail_camera_vehicle.hpp"
#include "vita_net.hpp"

namespace {
bool racing{}, previous_up{};

// The keyboard, DirectInput device and network code can all poll in a single
// synchronous simulation step. Retain even a short tap until control returns
// to the browser. The next frame gets a fresh sample.
EM_JS(unsigned, first_pad, (), {
    if (Module['vitaInput'] === undefined) {
        Module['vitaInput'] = Module['readPad']() >>> 0;
        queueMicrotask(() => { Module['vitaInput'] = undefined; });
    }
    return Module['vitaInput'];
});

// Port zero is the keyboard/touch/first pad. Vita uses ports 2..4 for
// additional paired devices. Ignore devices without the standard layout.
EM_JS(double, external_pad, (int port), {
    try {
        if (!navigator.getGamepads) return port ? -1 : 0;
        const pads = Array.from(navigator.getGamepads()).filter(p => p && p.mapping === 'standard');
        if (!port) return Math.min(4, pads.length);
        const pad = pads[port-1];
        if (!pad) return -1;
        const bits = [16384,8192,32768,4096,1024,2048,1024,2048,1,8,2,4,16,64,128,32];
        let b = 0;
        for (let i=0; i<bits.length; ++i)
            if (pad.buttons[i] && pad.buttons[i].pressed) b |= bits[i];
        const axis = index => Math.round(127.5 * (1 + (pad.axes[index] || 0)));
        return (b | (axis(0)<<16) | (axis(1)<<24)) >>> 0;
    } catch { return port ? -1 : 0; }
});

void unpack(unsigned sample, SceCtrlData &pad) {
    pad.buttons = sample & 0xffff;
    pad.lx = (sample >> 16) & 255;
    pad.ly = sample >> 24;
    // Enter accepts frontend selections. During a race START retains
    // Vita's normal pause and network hold-to-leave behavior.
    if (!racing && (pad.buttons & SCE_CTRL_START))
        pad.buttons = (pad.buttons & ~SCE_CTRL_START) | SCE_CTRL_CROSS;
}
}

int sceCtrlPeekBufferPositive(int port, SceCtrlData *data, int count) {
    if (!data || count <= 0 || port != 0) return 0;
    unpack(first_pad(), *data);
    return 1;
}
int sceCtrlPeekBufferPositive2(int port, SceCtrlData *data, int count) {
    if (!data || count <= 0 || port < 2 || port > 4) return 0;
    auto sample = external_pad(port);
    if (sample < 0) return 0;
    unpack(static_cast<unsigned>(sample), *data);
    return 1;
}
int sceCtrlGetControllerPortInfo(SceCtrlPortInfo *info) {
    if (!info) return -1;
    *info = {};
    info->port[0] = SCE_CTRL_TYPE_PHY;
    const unsigned pads = static_cast<unsigned>(external_pad(0));
    for (unsigned port=2; port<=pads; ++port) info->port[port] = SCE_CTRL_TYPE_DS4;
    return 0;
}

void web_pad_scene(sgn::retail::RaceSessionState &s) {
    using namespace sgn::retail;
    racing = s.scene_mode == 1;
    const auto &driver = s.controls.controllers[0];
    const bool manual = racing && driver.active == 1 && driver.vehicle < 6 &&
                        s.vehicles.parameters[driver.vehicle].manual_gears != 0;
    const bool driving = racing && !s.frame_pause && s.clock.phase <= 2;
    const unsigned state = unsigned(driving) | (unsigned(manual)<<1) |
                           (unsigned(racing && sgpplay::net::active())<<2) |
                           (unsigned(racing && s.frame_pause != 0)<<3) |
                           (unsigned(racing && s.split_setting != 0)<<4);
    static unsigned previous = ~0u;
    if (state != previous) {
        EM_ASM({Module['padState']($0);}, state);
        previous = state;
    }
    const bool up = (first_pad() & SCE_CTRL_UP) != 0;
    const bool edge = up && !previous_up;
    previous_up = up;
    if (!edge || !racing || s.frame_pause || s.split_setting || s.clock.phase != 2 || s.hud_block)
        return;
    // In a single view, D-pad Up is unused by the driver. Apply the same
    // four presets as the Vita pause menu, including its effect reset.
    auto &controller = s.controls.controllers[0];
    if (controller.active != 1 || controller.vehicle >= 6) return;
    auto settings = s.vehicles.camera_snapshot(controller.vehicle);
    CameraEffectTargets targets{};
    for (unsigned i=0; i<6; ++i) {
        targets.vehicles[i] = &s.vehicles.physics[i];
        targets.active[i] = unsigned(s.vehicles.race[i].active);
    }
    auto &camera = controller.camera;
    camera_apply_preset(camera, settings, s.selected_camera_preset % 4 + 1,
                        s.selected_camera_preset, camera_vehicle_reset_adapter(targets),
                        s.shared_model_identity);
    s.vehicles.store_camera_settings(controller.vehicle, settings);
    s.frame_projection = camera.projection;
    s.inverse_depth_scale = camera.inverse_depth_scale;
    s.depth_offset = camera.depth_offset;
}
