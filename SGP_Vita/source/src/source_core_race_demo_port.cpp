// MASM x64 -> C port (PS Vita / ARM): source_core_race_demo_x64.asm — the
// demo-attract velocity decay leaf (R17 source40DDD0).
// x87 order: velocity' = float32(v - 0.35f) (FSTP store); sum = offset +
// velocity' stays UNROUNDED on the stack while FST stores float32(sum) to
// offset; the FCOMP 0.0 / TEST C0 then gates the reset on the UNROUNDED sum
// (sum < 0 or NaN => C0=1 => offset=0, velocity=5.0f). float32+float32 is
// exact in both double and the 80-bit stack, so the double port reproduces
// the comparison operand exactly; each store keeps its single rounding.
#include <bit>
#include <cstdint>

namespace
{
constexpr double demo_decay = std::bit_cast<float>(0x3eb33333u); // 0.35f ;46E2F4
constexpr float demo_restart = std::bit_cast<float>(0x40a00000u); // 5.0f
} // namespace

extern "C" void sgn_source_demo_motion_40ddea_port(std::uint32_t *velocity,
                                                   std::uint32_t *offset) noexcept
{
    const double v_new_d = std::bit_cast<float>(velocity[0]) - demo_decay;
    const float v_new = static_cast<float>(v_new_d); // FSTP32: rounding 1
    velocity[0] = std::bit_cast<std::uint32_t>(v_new);
    const double sum = std::bit_cast<float>(offset[0]) + static_cast<double>(v_new); // exact
    if (sum >= 0.0) // C0=0: sum > 0 or sum == 0 -> no reset
        offset[0] = std::bit_cast<std::uint32_t>(static_cast<float>(sum)); // FST32: rounding 2
    else // C0=1: sum < 0 (or unordered — excluded by the caller's finite inputs)
    {
        offset[0] = 0u;
        velocity[0] = std::bit_cast<std::uint32_t>(demo_restart);
    }
}
