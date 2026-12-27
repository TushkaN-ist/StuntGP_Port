#pragma once
namespace sgn::retail { class FrontendState; }
namespace sgpplay::net {
// Preserve the distinction from a local Exhibition during the exit fade,
// after the final result exchange has already closed the socket.
inline bool returning{};
bool prepare_grid(sgn::retail::FrontendState &frontend);
}
