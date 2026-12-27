#include "sgn/menu_directinput_startup.hpp"
#include "sgn/race_session.hpp"
#include "sgn/window_input_owner.hpp"
#include "vita_race_input.hpp"
#include "vita_stick_sensitivity.hpp"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <filesystem>
#include <string>
#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

extern "C" void sgn_vita_log(const char *, ...);

namespace sgn::retail {
namespace vita_stick {
namespace {
constexpr char level_path[] = "ux0:/data/StuntGP/settings/stick-sensitivity.cfg";
int read_level() {
  int value{};
  if (std::ifstream(level_path) >> value && value >= 1 && value <= max_level) return value;
  std::string legacy;
  std::ifstream("ux0:/data/StuntGP/settings/steering.cfg") >> legacy;
  return legacy == "standard" ? max_level : 5;
}
int &current_level() {
  static int value = read_level();
  return value;
}
}
int level() { return current_level(); }
bool adjust(int direction) {
  const int next = std::clamp(level() + direction, 1, max_level);
  if (next == level()) return false;
  std::error_code error;
  std::filesystem::create_directories("ux0:/data/StuntGP/settings", error);
  // The format is a single ASCII digit. Updating that byte doesn't truncate
  // an existing setting, including on Vita filesystems without rename-over.
  std::fstream file(level_path, std::ios::in | std::ios::out | std::ios::binary);
  if (!file && !error && !std::filesystem::exists(level_path, error) && !error)
    file.open(level_path, std::ios::out | std::ios::binary);
  file.put(static_cast<char>('0' + next));
  file.close();
  if (!file) {
    sgn_vita_log("vita-input: could not save %s\n", level_path);
    return false;
  }
  current_level() = next;
  sgn_vita_log("vita-input: stick_sensitivity=%d\n", next);
  return true;
}
std::u8string_view controls_label(unsigned language) {
  constexpr std::u8string_view labels[]{u8"Controls", u8"Besturing", u8"Steuerung", u8"Kontroller",
      u8"Comandi", u8"Controles", u8"Commandes"};
  return labels[language >= 1 && language <= std::size(labels) ? language - 1 : 0];
}
std::u8string_view sensitivity_label(unsigned language) {
  constexpr std::u8string_view labels[]{u8"Vita stick sensitivity", u8"Vita-stickgevoeligheid",
      u8"Vita-Stickempfindlichkeit", u8"Vita-spakkänslighet", u8"Sensibilità stick Vita",
      u8"Sensibilidad stick Vita", u8"Sensibilité stick Vita"};
  return labels[language >= 1 && language <= std::size(labels) ? language - 1 : 0];
}
std::u8string_view value_label() {
  constexpr std::u8string_view labels[]{u8"< 1/9 >", u8"< 2/9 >", u8"< 3/9 >", u8"< 4/9 >",
      u8"< 5/9 >", u8"< 6/9 >", u8"< 7/9 >", u8"< 8/9 >", u8"< 9/9 >"};
  return labels[level() - 1];
}
}
namespace {
constexpr unsigned select_button = 6; // DirectInput button in the external pad packet
thread_local bool driving_input = false;


void read_pad(std::span<std::uint8_t, 256> keys) {
  std::fill(keys.begin(), keys.end(), 0);
  SceCtrlData pad{};
  if (sceCtrlPeekBufferPositive(0, &pad, 1) <= 0)
    return;
  const auto pressed = [&](unsigned buttons) {
    return (pad.buttons & buttons) != 0;
  };
  keys[0x25] = (pressed(SCE_CTRL_LEFT) || pad.lx < 80) ? 0x80 : 0;
  const bool up = driving_input ? pressed(SCE_CTRL_RTRIGGER) : pressed(SCE_CTRL_UP) || pad.ly < 80;
  const bool down = driving_input ? pressed(SCE_CTRL_LTRIGGER) : pressed(SCE_CTRL_DOWN) || pad.ly > 175;
  keys[0x26] = up ? 0x80 : 0;
  keys[0x27] = (pressed(SCE_CTRL_RIGHT) || pad.lx > 175) ? 0x80 : 0;
  keys[0x28] = down ? 0x80 : 0;
  keys[0x0d] = pressed(SCE_CTRL_CROSS) ? 0x80 : 0;
  keys[0x1b] = pressed(SCE_CTRL_CIRCLE | SCE_CTRL_START) ? 0x80 : 0;
  keys[0x20] = driving_input && pressed(SCE_CTRL_CROSS) ? 0x80 : 0; // shift gear
  keys[0x10] = pressed(SCE_CTRL_TRIANGLE) ? 0x80 : 0; // stunt launch
  keys[0x11] = pressed(SCE_CTRL_SQUARE) ? 0x80 : 0; // turbo
}

class VitaPad final : public MenuDirectInputDevice {
  int port_;
  MenuUpstreamRawRecord &input_;
  bool builtin_stick_{};
  float steering_{};
  std::uint64_t last_steering_us_{};

  static std::int32_t axis(unsigned value, bool negative, bool positive) {
    if (negative || positive)
      return 5000 * (int(positive) - int(negative));
    const auto centered = static_cast<int>(value) - 128;
    constexpr int deadzone = 8; // native stick units on either side of centre
    if (centered > deadzone)
      return (centered - deadzone) * 5000 / (127 - deadzone);
    if (centered < -deadzone)
      return (centered + deadzone) * 5000 / (128 - deadzone);
    return 0;
  }

  std::int32_t steering_axis(unsigned value, bool left, bool right) {
    const auto raw = axis(value, left, right);
    const int level = builtin_stick_ ? vita_stick::level() : vita_stick::max_level;
    if (level == vita_stick::max_level || !driving_input || left || right) {
      last_steering_us_ = 0;
      steering_ = 0;
      return raw;
    }

    // Level 5 reproduces 01.51. Lower levels soften the centre and increase
    // the time to full lock. Releasing the stick always recentres immediately.
    const float magnitude = static_cast<float>(std::abs(raw));
    const float softness = (vita_stick::max_level - level) * 0.0875f;
    const float target = magnitude * ((1.f - softness) + softness * magnitude / 5000.f);
    const auto now = sceKernelGetProcessTimeWide();
    const auto elapsed = last_steering_us_ ? std::min<std::uint64_t>(now - last_steering_us_, 50000) : 16667;
    last_steering_us_ = now;
    if ((steering_ < 0) != (raw < 0)) steering_ = 0;
    const auto ramp_us = (vita_stick::max_level - level) * 45000.f;
    const auto amount = std::min(target, std::abs(steering_) + elapsed * (5000.f / ramp_us));
    steering_ = raw < 0 ? -amount : amount;
    return static_cast<std::int32_t>(steering_);
  }

public:
  VitaPad(int port, MenuUpstreamRawRecord &input) : port_(port), input_(input) {}
  bool set_builtin_stick(bool enabled) {
    if (enabled == builtin_stick_) return false;
    builtin_stick_ = enabled;
    last_steering_us_ = 0;
    steering_ = 0;
    return true;
  }
  std::uint32_t poll_42454e() override { return 0; }
  std::uint32_t acquire_424564() override { return 0; }
  std::uint32_t get_state_42455a(std::span<std::byte, 80> packet) override {
    SceCtrlData pad{};
    const bool handheld = port_ == 0;
    const auto count = handheld ? sceCtrlPeekBufferPositive(0, &pad, 1) : sceCtrlPeekBufferPositive2(port_, &pad, 1);
    if (count <= 0 && !handheld) {
      input_.words = {};
      return 1;
    }
    if (count <= 0)
      pad.lx = pad.ly = 128; // Keep player one paired, with neutral input.

    const auto pressed = [&](unsigned buttons) { return (pad.buttons & buttons) != 0; };
    std::fill(packet.begin(), packet.end(), std::byte{});
    // Positive2 exposes the physical shoulders as R1/L1 on external pads.
    const bool throttle = pressed(handheld ? SCE_CTRL_RTRIGGER : SCE_CTRL_R1);
    const bool brake = pressed(handheld ? SCE_CTRL_LTRIGGER : SCE_CTRL_L1);
    const auto vertical = driving_input ? axis(128, throttle, brake && !throttle)
                                        : axis(pad.ly, pressed(SCE_CTRL_UP), pressed(SCE_CTRL_DOWN));
    const std::int32_t axes[]{steering_axis(pad.lx, pressed(SCE_CTRL_LEFT), pressed(SCE_CTRL_RIGHT)), vertical};
    std::memcpy(packet.data(), axes, sizeof(axes));
    // The original joystick profile uses buttons 0 and 1 for accept and
    // cancel/pause, 2 for stunts and 3 for turbo.
    constexpr unsigned buttons[]{SCE_CTRL_CROSS, SCE_CTRL_CIRCLE | SCE_CTRL_START,
        SCE_CTRL_TRIANGLE, SCE_CTRL_SQUARE,
        SCE_CTRL_L2, SCE_CTRL_R2, SCE_CTRL_SELECT, SCE_CTRL_L3, SCE_CTRL_R3};
    static_assert(buttons[select_button] == SCE_CTRL_SELECT);
    for (unsigned i = 0; i < std::size(buttons); ++i)
      packet[48 + i] = !(handheld && (i == 4 || i == 5)) && pressed(buttons[i]) ? std::byte{0x80} : std::byte{};
    return 0;
  }
};
} // namespace
VitaDrivingInputScope::VitaDrivingInputScope(bool driving) : previous_(driving_input) {
  driving_input = driving;
}
VitaDrivingInputScope::~VitaDrivingInputScope() {
  driving_input = previous_;
}

void request_vita_vehicle_recovery(RaceSessionState &state, const SourceInputWorld &input) {
  if (state.scene_mode != 1 || state.hud_block || state.frame_pause || state.clock.phase != 2)
    return;
  for (unsigned slot = 0; slot < input.physical.size(); ++slot) {
    const auto &device = input.physical[slot];
    const auto id = device.binding.vehicle;
    if (device.active != 1 || device.blocked || id >= state.vehicles.race.size())
      continue;
    const auto buttons = input.menu.physical[slot].buttons_from_68;
    const bool pressed = buttons[select_button] && !buttons[32 + select_button];
    auto &race = state.vehicles.race[id];
    if (pressed && input.vehicles[id].enabled && race.active == 1 && race.control_enabled &&
        !race.stopped && !state.vehicles.physics[id].energy_exempt)
      race.respawn_requested = 1;
  }
}

void acquire_source_keyboard_44e870(RaceInitializationState &state) {
  read_pad(menu_keyboard_bytes(state));
}
Win32MenuKeyboardAcquisition::Win32MenuKeyboardAcquisition(
    std::uintptr_t window)
    : window_(window), message_thread_(sceKernelGetThreadId()) {}
void Win32MenuKeyboardAcquisition::acquire_45ec00(
    std::span<std::uint8_t, 256> keys) {
  if (message_thread_ != static_cast<unsigned>(sceKernelGetThreadId()))
    throw FormatError("Vita menu input used outside its game thread");
  read_pad(keys);
}
struct Win32MenuDirectInputStartup::Impl {
  MenuKeyboardRawState &raw;
  MenuDirectInputRegistry registry{};
  MenuDirectInputStartupState state{};
  // Vita port 0 is also the first controller on PSTV. Ports 2..4 are
  // separate players. Keep the handheld in source player slot zero.
  std::array<VitaPad, 4> pads{{{0, raw.upstream[0]}, {2, raw.upstream[1]},
                               {3, raw.upstream[2]}, {4, raw.upstream[3]}}};
  std::uint64_t next_port_poll{};
  bool initialized{};

  explicit Impl(MenuKeyboardRawState &owner) : raw(owner) {}

  void refresh_ports() {
    const auto now = sceKernelGetProcessTimeWide();
    if (now < next_port_poll)
      return;
    const bool first_poll = next_port_poll == 0;
    next_port_poll = now + 250000;
    SceCtrlPortInfo info{};
    const bool ports_known = sceCtrlGetControllerPortInfo(&info) >= 0;
    // Port zero aliases the first external controller on PSTV. Some
    // handheld drivers also expose that controller in wireless slot one.
    const bool builtin = ports_known && info.port[0] == SCE_CTRL_TYPE_PHY &&
        (info.port[1] == SCE_CTRL_TYPE_UNPAIRED || info.port[1] == SCE_CTRL_TYPE_PHY);
    if (pads[0].set_builtin_stick(builtin) || first_poll)
      sgn_vita_log("vita-input: primary_stick=%s sensitivity=%d ports_known=%u port0=%u port1=%u\n",
          builtin ? "builtin" : "external", builtin ? vita_stick::level() : vita_stick::max_level,
          unsigned(ports_known), unsigned(info.port[0]), unsigned(info.port[1]));
    if (!ports_known)
      return;
    registry.device_count = 1;
    for (unsigned i = 1; i < pads.size(); ++i) {
      const unsigned slot = i;
      const unsigned port = i + 1;
      const bool paired = info.port[port] != SCE_CTRL_TYPE_UNPAIRED;
      auto &words = raw.upstream[slot].words;
      if (paired != (words[0] != 0)) {
        words = {};
        if (paired) {
          words[0] = 1;
          words[1] = 5; // Retail gamepad profile.
        }
        sgn_vita_log("vita-input: player=%u ctrl_port=%u paired=%u\n", slot + 1, port, unsigned(paired));
      }
      registry.devices[i] = &pads[i];
      if (paired)
        registry.device_count = slot + 1; // A vacant lower slot is skipped by acquire_devices_4243f0.
    }
  }
};
Win32MenuDirectInputStartup::Win32MenuDirectInputStartup(
    MenuKeyboardRawState &raw, std::uintptr_t, std::uintptr_t)
    : impl_(std::make_unique<Impl>(raw)) {}
Win32MenuDirectInputStartup::~Win32MenuDirectInputStartup() = default;
std::uint32_t Win32MenuDirectInputStartup::initialize_4249b0() {
  if (impl_->initialized)
    throw FormatError("Vita menu input is already initialized");
  initialize_keyboard_upstream_projection_4249b0(impl_->raw);
  impl_->raw.upstream[0].words[1] = 5;
  impl_->registry.devices[0] = &impl_->pads[0];
  impl_->registry.device_count = 1;
  impl_->next_port_poll = 0;
  impl_->refresh_ports();
  impl_->initialized = true;
  return 1;
}
void Win32MenuDirectInputStartup::shutdown_424930() {
  impl_->registry = {};
  impl_->initialized = false;
}
const MenuDirectInputRegistry &
Win32MenuDirectInputStartup::registry_for_acquisition() const {
  if (!impl_->initialized)
    throw FormatError("Vita menu input used before startup");
  impl_->refresh_ports();
  return impl_->registry;
}
MenuDirectInputStartupState &
Win32MenuDirectInputStartup::borrow_force_feedback_state(
    MenuKeyboardRawState &raw) {
  if (&raw != &impl_->raw)
    throw FormatError("Vita menu input owner changed");
  return impl_->state;
}
struct WindowInputOwner::Impl {
  MenuKeyboardRawState &raw;
  InputWindowHandles handles;
  Win32MenuKeyboardAcquisition keyboard;
  Win32MenuDirectInputStartup device;
  Impl(MenuKeyboardRawState &r, InputWindowHandles h)
      : raw(r), handles(h), keyboard(h.window),
        device(r, h.instance, h.window) {}
};
WindowInputOwner::WindowInputOwner(MenuKeyboardRawState &raw,
                                   InputWindowHandles h)
    : impl_(std::make_unique<Impl>(raw, h)) {}
WindowInputOwner::~WindowInputOwner() = default;
void WindowInputOwner::require_binding(const MenuKeyboardRawState &raw,
                                       InputWindowHandles h) const {
  if (&raw != &impl_->raw || h.window != impl_->handles.window ||
      h.instance != impl_->handles.instance)
    throw FormatError("Vita input display binding changed");
}
WindowInputConstructionBorrow
WindowInputOwner::borrow_for_menu_construction(MenuKeyboardRawState &r,
                                               InputWindowHandles h) {
  require_binding(r, h);
  return {impl_->keyboard, impl_->device};
}
std::uint32_t WindowInputOwner::initialize_4249b0(MenuKeyboardRawState &r,
                                                  InputWindowHandles h) {
  require_binding(r, h);
  return impl_->device.initialize_4249b0();
}
void WindowInputOwner::shutdown_424930(MenuKeyboardRawState &r,
                                       InputWindowHandles h) {
  require_binding(r, h);
  impl_->device.shutdown_424930();
}
WindowInputBorrow WindowInputOwner::borrow_initialized(MenuKeyboardRawState &r,
                                                       InputWindowHandles h) {
  require_binding(r, h);
  return {impl_->keyboard, impl_->device,
          impl_->device.registry_for_acquisition()};
}
} // namespace sgn::retail
