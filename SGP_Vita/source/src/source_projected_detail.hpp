#pragma once
#include <cstdint>

namespace sgn::retail::detail
{
// 42B580 and 42B620 use the same dot-product order, binary32 scale at
// 46E6F8 and FCOM / TEST AH,41h. Unordered is in the nearest band.
inline std::uint32_t projected_detail(double x, double y, double z, float fx, float fy, float fz,
                                      float lens) noexcept
{
    const double d = ((z * fz + y * fy) + x * fx) * double(3.2f) / lens;
    if (d > 5000.0) return d > 10000.0 ? 3u : 2u;
    return d > 3000.0 ? 1u : 0u;
}

inline std::uint32_t detail_bias(std::uint32_t quality) noexcept
{
    return quality < 25 ? 2u : quality < 50 ? 1u : 0u;
}
}
