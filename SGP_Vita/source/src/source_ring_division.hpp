#pragma once
#include <cstdint>
#include <limits>

namespace sgn::retail::detail
{
// The x87 significands are normalized. The divisor has its top bit set and
// high < divisor, so the quotient fits in two base-2^32 digits.
inline std::uint64_t divide_normalized_128(std::uint64_t high, std::uint64_t low, std::uint64_t divisor,
                                          std::uint64_t *remainder) noexcept
{
    constexpr auto max_digit = std::numeric_limits<std::uint32_t>::max();
    const auto divisor_high = static_cast<std::uint32_t>(divisor >> 32);
    const auto divisor_low = static_cast<std::uint32_t>(divisor);
    auto next_digit = [&](std::uint32_t next) -> std::uint64_t {
        std::uint64_t digit = (high >> 32) == divisor_high ? max_digit : high / divisor_high;
        auto rest = high - digit * divisor_high;
        // The high digit can overestimate the quotient by at most two.
        while (rest <= max_digit && digit * divisor_low > ((rest << 32) | next))
        {
            --digit;
            rest += divisor_high;
        }
        // Leading products cancel. The true remainder fits in 64 bits.
        high = ((high << 32) | next) - digit * divisor;
        return digit;
    };
    const auto quotient_high = next_digit(static_cast<std::uint32_t>(low >> 32));
    const auto quotient_low = next_digit(static_cast<std::uint32_t>(low));
    *remainder = high;
    return (quotient_high << 32) | quotient_low;
}
} // namespace sgn::retail::detail
