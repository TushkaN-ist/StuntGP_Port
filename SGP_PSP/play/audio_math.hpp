#pragma once
#include "sgn/vehicle_audio_math.hpp"
namespace sgn::retail::audio_detail {
inline std::uint32_t psp_integer(float value) {
    if (value >= -2147483648.f && value < 2147483648.f)
        return static_cast<std::uint32_t>(static_cast<std::int32_t>(value));
    return integer(value);
}
}
