// NEW HOST (Vita): the 424BD0 viewport receiver over the byte-verified port
// (source_numeric_port.cpp). The Windows SEH finalizer exists to restore a
// real x87 control word after an unmasked-trap unwind; ARM has no x87 state,
// so the call reduces to the shadow-CW admission cross-check plus the same
// store sequence. The observation keeps the entry/exit CW words the glue
// reads; the fistp64/store array stays zero (no x87 stack exists).
#include "sgn/source_viewport_win64.hpp"
#include "sgn/retail_viewport.hpp"
#include <bit>
#include <cstdint>

extern "C" std::uint32_t sgn_source_viewport_424bd0_port(std::uint32_t *state, std::uint32_t x_bits,
                                                         std::uint32_t y_bits, std::uint16_t *native_call) noexcept;
extern "C" std::uint32_t sgn_source_read_x87_control_port() noexcept;

namespace sgn::retail
{
SourceViewportAdmission set_viewport_origin_win64_424bd0(ViewportState &state, std::uint32_t x, std::uint32_t y,
                                                         std::uint16_t expected, SourceViewportObservation *observation)
{
    // native_call[0] = the caller's expected CW (the port's admission gate),
    // [1] = entry CW parked, [2] = finalizer flag — the asm call-record shape.
    std::uint16_t call[3]{expected, 0, 0};
    const auto result = sgn_source_viewport_424bd0_port(std::bit_cast<std::uint32_t *>(&state), x, y, call);
    if (observation)
    {
        observation->entry_cw = call[1]; // parked before the admission branch
        observation->exit_cw = static_cast<std::uint16_t>(sgn_source_read_x87_control_port());
    }
    return static_cast<SourceViewportAdmission>(result);
}
} // namespace sgn::retail
