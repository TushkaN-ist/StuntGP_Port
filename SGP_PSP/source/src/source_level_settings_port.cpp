// MASM x64 -> C port (PS Vita / ARM): source_level_settings_x64.asm — the
// level ground/rolling scale leaves behind an FXSAVE admission gate.
//
// DEVIATION (documented): the asm validates x87 state before computing
// (all six exception masks set, PC != reserved 01b, tag word fully valid,
// TOP == 0) and returns 1 without storing when rejected. ARM/VFP has no x87
// control/tag state; the port environment (IEEE double, masked traps)
// satisfies the admission intent unconditionally, so the port always
// computes and returns 0. The math itself is exact-shape: ground = FILD
// signed32 * scale with one float32 store; rolling = FILD unsigned32
// (zero-extended) * scale through the 462860 truncating FISTP low dword
// (indefinite low dword = 0 outside int64).
#include <bit>
#include <cstdint>

namespace
{
std::uint32_t ftol_low_dword(double x) noexcept
{
    if (x != x) return 0;
    if (x >= 9223372036854775808.0 || x < -9223372036854775808.0) return 0;
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(x));
}
} // namespace

extern "C" std::uint32_t sgn_source_level_ground_42ccec_port(std::uint32_t input,
                                                             std::uint32_t scale_bits,
                                                             std::uint32_t *out) noexcept
{
    // Widen BOTH operands before the multiply: C++ int32*float computes in
    // float (the int would round at 24 bits); the x87 FILD keeps all 31.
    const double value = static_cast<double>(static_cast<std::int32_t>(input)) *
                         static_cast<double>(std::bit_cast<float>(scale_bits));
    *out = std::bit_cast<std::uint32_t>(static_cast<float>(value));
    return 0;
}

extern "C" std::uint32_t sgn_source_level_rolling_42cecc_port(std::uint32_t input,
                                                              std::uint32_t scale_bits,
                                                              std::uint32_t *out) noexcept
{
    const double value =
        static_cast<double>(static_cast<std::uint64_t>(input)) *
        static_cast<double>(std::bit_cast<float>(scale_bits));
    *out = ftol_low_dword(value);
    return 0;
}
