// MASM x64 -> C port (PS Vita / ARM): source_vehicle_strip_producer_x64.asm —
// the skid-strip leaves. The scalar bridges round ONCE per store (operands
// widen to double); the AH returns reproduce the FCOM condition bits
// (C0=0x01 below, C3=0x40 equal, C0|C2|C3=0x45 unordered — C1 reads 0 and
// the drained TOP is 0 on a leaf entry). normalize/side/join/cumulative
// keep the exact spill pattern: the length word rounds via FST while the
// reciprocal stays extended, and the join compare sees the UNROUNDED sum.
#include <bit>
#include <cmath>
#include <cstdint>

namespace
{
constexpr double skid_one = std::bit_cast<float>(0x3f800000u);     // 1.0f ;PE46E264
constexpr double skid_width = std::bit_cast<float>(0x41c80000u);   // 25.0f ;PE46E3D0
constexpr double skid_join = std::bit_cast<float>(0x43c80000u);    // 400.0f ;PE46E278
constexpr double skid_step = std::bit_cast<float>(0x43480000u);    // 200.0f ;PE46E378

float f32(double v) noexcept { return static_cast<float>(v); }
std::uint32_t bits(float v) noexcept { return std::bit_cast<std::uint32_t>(v); }

std::uint32_t compare_ah(double a, double b) noexcept
{
    // FCOM condition bits in AH (C1/TOP read zero on the leaf path).
    if (a != a || b != b) return 0x45u; // unordered: C0|C2|C3
    if (a < b) return 0x01u;
    if (a == b) return 0x40u;
    return 0x00u;
}
} // namespace

extern "C" std::uint32_t sgn_source_skid_add_port(std::uint32_t a, std::uint32_t b) noexcept
{
    return bits(f32(static_cast<double>(std::bit_cast<float>(a)) +
                    static_cast<double>(std::bit_cast<float>(b))));
}

extern "C" std::uint32_t sgn_source_skid_sub_port(std::uint32_t a, std::uint32_t b) noexcept
{
    return bits(f32(static_cast<double>(std::bit_cast<float>(a)) -
                    static_cast<double>(std::bit_cast<float>(b))));
}

extern "C" std::uint32_t sgn_source_skid_mul_port(std::uint32_t a, std::uint32_t b) noexcept
{
    return bits(f32(static_cast<double>(std::bit_cast<float>(a)) *
                    static_cast<double>(std::bit_cast<float>(b))));
}

extern "C" std::uint32_t sgn_source_skid_compare_port(std::uint32_t a, std::uint32_t b) noexcept
{
    return compare_ah(std::bit_cast<float>(a), std::bit_cast<float>(b));
}

extern "C" void sgn_source_skid_normalize_44eda0_port(std::uint32_t *v,
                                                      std::uint32_t *length) noexcept
{
    const double x = std::bit_cast<float>(v[0]), y = std::bit_cast<float>(v[1]),
                 z = std::bit_cast<float>(v[2]);
    const double len2 = x * x + y * y + z * z;
    if (len2 == 0.0) // C3 set: equal to zero -> clear everything
    {
        v[0] = v[1] = v[2] = 0;
        *length = 0;
        return;
    }
    const double len = std::sqrt(len2);
    *length = bits(f32(len)); // FST: the length word rounds
    const double inv = skid_one / len; // FDIVR, extended
    v[0] = bits(f32(inv * x));
    v[1] = bits(f32(inv * y));
    v[2] = bits(f32(inv * z));
}

extern "C" void sgn_source_skid_side_41cb99_port(const std::uint32_t *up,
                                                 const std::uint32_t *step,
                                                 std::uint32_t *side) noexcept
{
    const double u0 = std::bit_cast<float>(up[0]), u1 = std::bit_cast<float>(up[1]),
                 u2 = std::bit_cast<float>(up[2]);
    const double s0 = std::bit_cast<float>(step[0]), s1 = std::bit_cast<float>(step[1]),
                 s2 = std::bit_cast<float>(step[2]);
    side[0] = bits(f32(u2 * s1 - s2 * u1));
    side[1] = bits(f32(s2 * u0 - u2 * s0));
    side[2] = bits(f32(u1 * s0 - u0 * s1));
    // 44ED40 inlined normalize (no length word), then the x25 width pass.
    const double x = std::bit_cast<float>(side[0]), y = std::bit_cast<float>(side[1]),
                 z = std::bit_cast<float>(side[2]);
    const double len2 = x * x + y * y + z * z;
    if (len2 == 0.0)
    {
        side[0] = side[1] = side[2] = 0;
    }
    else
    {
        const double inv = skid_one / std::sqrt(len2);
        side[0] = bits(f32(inv * x));
        side[1] = bits(f32(inv * y));
        side[2] = bits(f32(inv * z));
    }
    side[0] = bits(f32(std::bit_cast<float>(side[0]) * skid_width));
    side[1] = bits(f32(std::bit_cast<float>(side[1]) * skid_width));
    side[2] = bits(f32(std::bit_cast<float>(side[2]) * skid_width));
}

extern "C" std::uint32_t sgn_source_skid_join_41cc8c_port(const std::uint32_t *six) noexcept
{
    const double d0 = static_cast<double>(std::bit_cast<float>(six[0])) -
                      static_cast<double>(std::bit_cast<float>(six[1]));
    const double d1 = static_cast<double>(std::bit_cast<float>(six[2])) -
                      static_cast<double>(std::bit_cast<float>(six[3]));
    const double d2 = static_cast<double>(std::bit_cast<float>(six[4])) -
                      static_cast<double>(std::bit_cast<float>(six[5]));
    const double len2 = d0 * d0 + d1 * d1 + d2 * d2; // UNROUNDED at the compare
    // The source FNSTSW reads the status AFTER one balancing pop: the stack
    // depth is 6 there, so AH carries TOP=6 (bits 0x30) alongside the flags.
    return compare_ah(len2, skid_join) | 0x30u;
}

extern "C" std::uint32_t sgn_source_skid_cumulative_41d06f_port(std::uint32_t *accum,
                                                                std::uint32_t limit) noexcept
{
    const double sum =
        std::bit_cast<float>(accum[0]) + skid_step; // extended for the compare
    accum[0] = bits(f32(sum));                      // FST stores the rounded word
    return compare_ah(sum, std::bit_cast<float>(limit));
}
