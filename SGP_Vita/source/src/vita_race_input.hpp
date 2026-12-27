#pragma once

namespace sgn::retail {
struct RaceSessionState;
struct SourceInputWorld;
// Device acquisition is synchronous on the game thread. Outside this scope
// the same OS pad feeds title screens, menus and other keyboard readers.
class VitaDrivingInputScope {
  bool previous_;
public:
  explicit VitaDrivingInputScope(bool driving);
  ~VitaDrivingInputScope();
  VitaDrivingInputScope(const VitaDrivingInputScope &) = delete;
  VitaDrivingInputScope &operator=(const VitaDrivingInputScope &) = delete;
};
void request_vita_vehicle_recovery(RaceSessionState &state, const SourceInputWorld &input);
}
