#pragma once
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

namespace sgn::scene_math
{
// The scene passes packed ten-byte x87 values across the three separate
// capture, pow and evaluation functions, including on 32-bit ARM.
inline void store(void *out, double value) noexcept
{
    const auto bits = std::bit_cast<std::uint64_t>(value);
    auto exponent = static_cast<unsigned>((bits >> 52) & 0x7ff);
    std::uint64_t mantissa = bits & 0x000fffffffffffffull;
    std::uint16_t sign_exponent = (bits >> 48) & 0x8000;
    if (exponent == 0x7ff) {
        sign_exponent |= 0x7fff;
        mantissa = (1ull << 63) | (mantissa << 11);
    } else if (value != 0) {
        int power;
        const double fraction = std::frexp(std::abs(value), &power);
        mantissa = static_cast<std::uint64_t>(std::ldexp(fraction, 64));
        sign_exponent |= static_cast<std::uint16_t>(power - 1 + 16383);
    }
    std::memcpy(out, &mantissa, 8);
    std::memcpy(static_cast<unsigned char *>(out) + 8, &sign_exponent, 2);
}
inline double load(const void *data) noexcept
{
    std::uint64_t mantissa;
    std::uint16_t sign_exponent;
    std::memcpy(&mantissa, data, 8);
    std::memcpy(&sign_exponent, static_cast<const unsigned char *>(data) + 8, 2);
    const auto exponent = sign_exponent & 0x7fff;
    double result;
    if (exponent == 0x7fff)
        result = mantissa == (1ull << 63) ? std::numeric_limits<double>::infinity()
                                          : std::numeric_limits<double>::quiet_NaN();
    else
        result = std::ldexp(static_cast<double>(mantissa), (exponent ? exponent : 1) - 16383 - 63);
    return (sign_exponent & 0x8000) ? -result : result;
}
}
