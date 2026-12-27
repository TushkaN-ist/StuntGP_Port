// MASM x64 -> C port (PS Vita / ARM): source_scene_crt_power_x64.asm — the
// CRT pow core (462BB0) over the binary80 transport.
//
// ABI (mirrors the asm scratch): [scratch+0] = args pointer; args carry the
// EXPONENT TBYTE at +0 and the BASE TBYTE at +10 (the first FLD parks the
// base on top; the FXCH flips it). [scratch+8] = process-owner flag pointer
// (gates the errno diagnostics). The result is stored as binary80 at +16.
// libm evaluates the power in double precision before packing the result.
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "source_scene_extended80.hpp"

extern "C" std::uint32_t sgn_scene_crt_power_462bb0_port(void *scratch) noexcept
{
    auto *const scr = static_cast<unsigned char *>(scratch);
    const auto *const args = *std::bit_cast<const unsigned char *const *>(scr);
    const double exponent = sgn::scene_math::load(args + 0);
    const double base = sgn::scene_math::load(args + 10);
    const auto *const owner = *std::bit_cast<const std::uint32_t *const *>(scr + 8);

    if (std::isnan(base) || std::isnan(exponent))
        return 2; // special-field gates
    if (std::isinf(exponent))
        return 2;
    if (base == 0.0)
        return 2; // base zero/denormal gate (462D08)
    if (base < 0.0)
        return 2; // ALL negative bases reject: the cl gate at 462C26 compares
                  // the sign byte (0 or 0x80) against literal 1 — never equal,
                  // so the FCHS restitution is dead code in the source.
    if (std::isinf(base))
        return 3;

    const double result = std::pow(base, exponent);
    // Post-classification at 46631C: the float64 copy drives the codes.
    const std::uint64_t rbits = std::bit_cast<std::uint64_t>(result);
    const std::uint32_t high = static_cast<std::uint32_t>(rbits >> 32);
    std::memcpy(scr + 40, &high, 4);
    if ((high & 0x7ff00000u) == 0x7ff00000u && (rbits & 0xffffffffffffffffu) != 0)
        return 3; // overflow/indefinite
    if ((high & 0x7ff00000u) == 0x7ff00000u)
        return 3; // infinite/indefinite result
    if ((high & 0x7ff00000u) == 0)
        return 3; // float64 spill with a zero exponent FIELD: denormal or
                  // double-underflow zero (the 80-bit chain keeps tiny values
                  // the double chain flushes) — the 46631C gate fires either way
    sgn::scene_math::store(scr + 16, result);                  // result slot
    (void)owner;                                        // errno gate: no ARM analog
    return 0;
}
