// MASM x64 -> C port (PS Vita / ARM): source_race_scene_small_children_x64.asm
// — the scene ambient table and the pow() capture/evaluate family.
//
#include "source_scene_extended80.hpp"
#include <bit>
#include <cstdint>
#include <cstring>

namespace
{
constexpr double scene_one = 1.0; // 46E2C8 binary64
constexpr double scene_ambient_scale = std::bit_cast<float>(0x3b808081u); // 1/255 ;46E444
constexpr double scene_raster_max = std::bit_cast<float>(0x477f0000u);    // 65280 ;46E668
constexpr double scene_raster_min = std::bit_cast<float>(0x45000000u);    // 2048  ;46E5F4

std::uint32_t ftol_low_dword(double x) noexcept
{
    if (x != x) return 0;
    if (x >= 9223372036854775808.0 || x < -9223372036854775808.0) return 0;
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(x));
}
} // namespace

extern "C" void sgn_scene_ambient_4468b4_port(const std::uint32_t *in,
                                              std::uint32_t *out) noexcept
{
    out[0] = std::bit_cast<std::uint32_t>(static_cast<float>(
        static_cast<double>(static_cast<std::int32_t>(in[0])) * scene_ambient_scale));
    out[1] = std::bit_cast<std::uint32_t>(
        static_cast<float>(static_cast<std::int32_t>(in[1]))); // FILD/FSTP convert only
    out[2] = std::bit_cast<std::uint32_t>(static_cast<float>(static_cast<std::int32_t>(in[2])));
    out[3] = std::bit_cast<std::uint32_t>(static_cast<float>(static_cast<std::int32_t>(in[3])));
}

extern "C" void sgn_scene_pow_capture64_port(std::uint32_t *capture, const std::uint64_t *base,
                                             const std::uint64_t *exponent) noexcept
{
    // FSTP order: the TOP (exponent) lands at offset 0, the base at offset 10.
    const double exponent_value = std::bit_cast<double>(*exponent);
    auto *bytes = reinterpret_cast<unsigned char *>(capture);
    sgn::scene_math::store(bytes, exponent_value);
    sgn::scene_math::store(bytes + 10, std::bit_cast<double>(*base));
    const std::uint16_t control = 0x027f, status = 0x3000;
    std::memcpy(bytes + 20, &control, 2);
    std::memcpy(bytes + 22, &status, 2);
}

extern "C" void sgn_scene_pow_capture32_port(std::uint32_t *capture, const std::uint64_t *base,
                                             const std::uint32_t *exponent) noexcept
{
    const double exponent_value = std::bit_cast<float>(*exponent);
    auto *bytes = reinterpret_cast<unsigned char *>(capture);
    sgn::scene_math::store(bytes, exponent_value);
    sgn::scene_math::store(bytes + 10, std::bit_cast<double>(*base));
    const std::uint16_t control = 0x027f, status = 0x3000;
    std::memcpy(bytes + 20, &control, 2);
    std::memcpy(bytes + 22, &status, 2);
}

extern "C" void sgn_scene_pow_reciprocal_port(const std::uint32_t *capture,
                                              std::uint32_t *out) noexcept
{
    const double base = sgn::scene_math::load(capture);
    *out = std::bit_cast<std::uint32_t>(static_cast<float>(scene_one / base));
}

extern "C" void sgn_scene_pow_raster_port(const std::uint32_t *capture, const std::uint32_t *scale,
                                          std::uint32_t *out, std::uint64_t *counter) noexcept
{
    const double base = sgn::scene_math::load(capture);
    double v = base * std::bit_cast<float>(scale[0]) * scene_raster_max;
    if (!(v >= scene_raster_min)) // C0 set: below minimum or unordered -> minimum
        v = scene_raster_min;
    else if (!(v <= scene_raster_max)) // C0|C3 clear: strictly above maximum
        v = scene_raster_max;
    *out = ftol_low_dword(v);
    const double counted = std::bit_cast<double>(*counter) + scene_one;
    std::memcpy(counter, &counted, 8);
}

extern "C" void sgn_scene_pow_curve_first_port(const std::uint32_t *capture,
                                               const std::uint32_t *scale, std::uint32_t *out,
                                               std::uint64_t *counter) noexcept
{
    const double base = sgn::scene_math::load(capture);
    *out = std::bit_cast<std::uint32_t>(
        static_cast<float>(base * std::bit_cast<float>(scale[0])));
    const double counted = std::bit_cast<double>(*counter) + scene_one;
    std::memcpy(counter, &counted, 8);
}

extern "C" void sgn_scene_pow_curve_second_port(const std::uint32_t *capture,
                                                const std::uint32_t *scale, std::uint32_t *out,
                                                std::uint64_t *counter) noexcept
{
    const double base = sgn::scene_math::load(capture);
    *out = std::bit_cast<std::uint32_t>(
        static_cast<float>(base * std::bit_cast<float>(scale[0])));
    const double counted = std::bit_cast<double>(*counter) + scene_one;
    std::memcpy(counter, &counted, 8);
}
