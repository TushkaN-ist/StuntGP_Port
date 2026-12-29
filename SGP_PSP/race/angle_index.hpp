#pragma once
#include "sgn/vehicle_math.hpp"

namespace sgn::retail
{
// The source truncates double(angle) * double(float_from_bits(0x41b60b61)).
// The two binary32 significands fit in 48 bits. Their integer product is
// exact, including at the transitions between entries in the sine table.
inline unsigned psp_angle_index(float angle)
{
    const auto bits = std::bit_cast<std::uint32_t>(angle);
    const auto exponent = (bits >> 23) & 255u;
    if (exponent < 122u)
        return 0; // |angle| < 2^-5
    if (exponent >= 153u)
        return vehicle_angle_index(angle); // includes overflow / non-finite checks
    const auto mantissa = (bits & 0x7fffffu) | 0x800000u;
    constexpr auto scale = 0x41b60b61u & 0xffffffu;
    const auto product = std::uint64_t(mantissa) * scale;
    // 2^(exponent - 127 + 4 - 23 - 23)
    const auto index = static_cast<unsigned>(product >> (169u - exponent));
    return ((bits >> 31) ? 0u - index : index) & 8191u;
}
}
