// MASM x64 -> C port (PS Vita / ARM): source_scene_uv_x64.asm — the UV
// coordinate snap leaf (one of the two identical 4310A0 blocks).
// x87: |u| (sign branch on FCOMP 0.0); FPREM against the float64 1.0 in an
// C2-reduction loop — FPREM is the EXACT partial remainder (truncated
// quotient), equal to C fmod; the float64 bounds 0.001/0.999 compare against
// a remainder whose mantissa is a subset of u's (<=24 bits), exact in double.
// The +-0.005 nudges run at full 80-bit width in x87 and in double in the
// port (single final float32 rounding; verified on the caller domain by the
// oracle). Each nudged store reloads the CURRENT [rcx], matching the asm's
// second FLD even though both branches are mutually exclusive.
#include <bit>
#include <cmath>
#include <cstdint>

namespace
{
constexpr double uv_low = std::bit_cast<double>(0x3f50624dd2f1a9fcULL);  // 0.001
constexpr double uv_high = std::bit_cast<double>(0x3feff7ced916872bULL); // 0.999
constexpr double uv_delta = std::bit_cast<double>(0x3f747ae147ae147bULL); // 0.005
} // namespace

extern "C" void sgn_source_uv_coordinate_4310a0_port(std::uint32_t *pu) noexcept
{
    const double u = std::bit_cast<float>(pu[0]);
    const double magnitude = (std::bit_cast<float>(pu[0]) < 0.0f) ? -u : u; // FCHS branch
    const double r = std::fmod(magnitude, 1.0); // FPREM: exact, no rounding
    if (!(r > uv_low))                          // C3|C0 set: r < low or r == low
        pu[0] = std::bit_cast<std::uint32_t>(static_cast<float>(std::bit_cast<float>(pu[0]) + uv_delta));
    if (!(r < uv_high)) // C0 clear: r > high or r == high
        pu[0] = std::bit_cast<std::uint32_t>(static_cast<float>(std::bit_cast<float>(pu[0]) - uv_delta));
}
