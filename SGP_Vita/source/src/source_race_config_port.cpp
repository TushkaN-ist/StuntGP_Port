// MASM x64 -> C port (PS Vita / ARM): source_race_config_x64.asm.
//
// vehicle_store_4349a2: narrow a captured binary64 field to its float32 slot
// (single rounding, round-to-nearest-even — identical to FSTP32).
//
// config_engine_40a1d0: the 128-sample engine torque curve. Per sample i:
//   rpm_i   = i * *max_rpm * (1/128)                (exact in double)
//   torque  = rpm_i * (pi/30) * curve[i] * 0.00134… (x87 rounds each FMUL to
//             the 64-bit stack; the double chain rounds to 53 — the
//             documented ±1ULP arithmetic-chain class)
//   out[i]  = float32(torque); the SAME rounded word feeds the tracker gate
//   tracker: max over samples whose UNROUNDED rpm_i <= *limit; updated by raw
//             bit copy when strictly greater than the tracked word
//   final:   *tracker = float32(*max_torque * *tracker)
// The asm's leftover-stack clamp against curve[i] touches no observable state
// (its input register is a dead base value, never an output) — not ported.
// Pointer ABI (six pointers) matches the Win64 leaf.
#include <bit>
#include <cstdint>

namespace
{
constexpr double config_inverse128 = std::bit_cast<float>(0x3c000000u); // 0.0078125f
constexpr double config_rpm_radians = std::bit_cast<float>(0x3dd67750u); // 0.10471976f (pi/30)
constexpr double config_horsepower = std::bit_cast<float>(0x3aafb322u);  // 0.0013404826f
} // namespace

extern "C" void sgn_source_vehicle_store_4349a2_port(const std::uint64_t *source,
                                                     std::uint32_t *dst) noexcept
{
    *dst = std::bit_cast<std::uint32_t>(
        static_cast<float>(std::bit_cast<double>(*source)));
}

extern "C" void sgn_source_config_engine_40a1d0_port(
    const std::uint32_t *max_rpm, const std::uint32_t *limit, const std::uint32_t *max_torque,
    const std::uint32_t *curve, std::uint32_t *output, std::uint32_t *tracker) noexcept
{
    const double rpm_max = std::bit_cast<float>(*max_rpm);
    const double limit_f = std::bit_cast<float>(*limit);
    for (unsigned i = 0; i < 128; ++i)
    {
        const double rpm = static_cast<double>(i) * rpm_max * config_inverse128;
        const double torque =
            rpm * config_rpm_radians * std::bit_cast<float>(curve[i]) * config_horsepower;
        const std::uint32_t rounded =
            std::bit_cast<std::uint32_t>(static_cast<float>(torque));
        output[i] = rounded;
        // FCOMP float compare gates the bit-copy update (negative samples
        // must not win a bit-order comparison against a zero tracker).
        if (!(rpm > limit_f) && std::bit_cast<float>(rounded) > std::bit_cast<float>(*tracker))
            *tracker = rounded; // raw bit copy (MOV)
    }
    *tracker = std::bit_cast<std::uint32_t>(static_cast<float>(
        static_cast<double>(std::bit_cast<float>(*max_torque)) *
        static_cast<double>(std::bit_cast<float>(*tracker))));
}
