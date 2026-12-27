#include "sgn/window_input_owner.hpp"

namespace sgn::retail {
// The PSP reads the pad directly. The shared session still owns an
// optional window input pointer and needs its destructor.
struct WindowInputOwner::Impl {};
WindowInputOwner::~WindowInputOwner() = default;
} // namespace sgn::retail
