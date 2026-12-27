#pragma once
#include <bit>
#include <cstdint>
#include <cstring>

namespace sgn::vita::packet
{
// Packed PC PMD data can start at any byte. Do not alias a float or a
// possibly unaligned byte buffer through a uint32_t pointer on ARM.
inline std::uint32_t word(const void *p, unsigned offset) noexcept
{
    std::uint32_t value;
    std::memcpy(&value, static_cast<const std::uint8_t *>(p) + offset, sizeof(value));
    return value;
}

inline std::uint32_t add_uv(std::uint32_t a, std::uint32_t b) noexcept
{
    // Track materials normally have a stationary UV origin. Adding either
    // signed zero to an ordinary nonzero coordinate preserves every bit.
    // Keep cancellation, denormals, infinities and NaNs on the original path.
    const auto normal = [](std::uint32_t word) {
        return ((word & 0x7f800000u) - 0x00800000u) < 0x7f000000u;
    };
    // Identical signed zeroes also add exactly, in every rounding mode.
    if ((b << 1) == 0 && (a == b || normal(a))) return a;
    if ((a << 1) == 0 && normal(b)) return b;
    const double u = std::bit_cast<float>(a), v = std::bit_cast<float>(b);
    return std::bit_cast<std::uint32_t>(static_cast<float>(u + v));
}

template <auto route>
inline void write_uv(std::uint32_t *out, const void *attribute, const void *vertex, const void *motion) noexcept
{
    using Route = decltype(route);
    if constexpr (route == Route::multitexture) // 433DD3
    {
        out[6] = word(attribute, 0);
        out[7] = word(attribute, 4);
        out[8] = word(vertex, 20);
        out[9] = word(vertex, 24);
    }
    else
    {
        if constexpr (route == Route::sky)
            out[6] = add_uv(word(motion, 0), word(attribute, 0));
        else
            out[6] = add_uv(word(attribute, 0), word(motion, 0));
        out[7] = add_uv(word(attribute, 4), word(motion, 4));
    }
}

template <auto route>
inline void write_color(std::uint32_t *out, const void *attribute, std::uint32_t mode, std::uint32_t alpha) noexcept
{
    using Route = decltype(route);
    if constexpr (route == Route::sky) // 4333E9
    {
        out[4] = 0xffffffffu;
        out[5] = 0;
    }
    else
    {
        const auto color = word(attribute, 12);
        if constexpr (route == Route::opaque) // 4335E8
        {
            out[4] = color | 0xff000000u;
            out[5] = 0;
        }
        else if constexpr (route == Route::alpha) // 433B07
        {
            out[4] = mode == 0x50 ? color : (color & 0x00ffffffu) | alpha;
            out[5] = 0;
        }
        else // 4337FC and 433DD3
        {
            out[4] = color;
            out[5] = (color >> 24) * 0x010101u;
        }
    }
}

// Original 40-byte D3D FVF 0x2c4. Only the multi-texture route writes
// the second UV pair. The other routes retain those two scratch words.
template <auto route>
inline void write(std::uint32_t *out, const void *attribute, const void *vertex, const void *motion,
                  std::uint32_t mode, std::uint32_t alpha) noexcept
{
    out[0] = word(vertex, 0);
    out[1] = word(vertex, 4);
    out[2] = out[3] = word(vertex, 28);
    write_uv<route>(out,attribute,vertex,motion);
    write_color<route>(out,attribute,mode,alpha);
}
}
