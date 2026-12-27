// MASM x64 -> C port (PS Vita / ARM): source_music_buffer_size_x64.asm — the
// streaming music buffer sizing (45FE6D..45FF0A). Integer plan preserved
// bit-for-bit (quarter store, magic rate/1000 product, unsigned compares,
// 32-bit wraparound); the two x87 chains (bytes = period*rate*scale through
// the truncating FISTP; seconds = rate/(1000/period) with its two roundings)
// run in double with the batch-2 FISTP semantics.
#include <bit>
#include <cstdint>

namespace
{
constexpr double music_scale = std::bit_cast<float>(0x3a83126fu); // 0.001f ;46EC68
constexpr double music_thousand = std::bit_cast<float>(0x447a0000u); // 1000.0f ;46E2C0

std::uint32_t ftol_low_dword(double x) noexcept
{
    if (x != x) return 0;
    if (x >= 9223372036854775808.0 || x < -9223372036854775808.0) return 0;
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(x));
}
} // namespace

// ctx: [0] period*, [8] rate*, [16] buffer-scale*, [24] quarter*, [32]
// buffer-bytes*, [40] sector-count*, [48] stop-threshold*, [56] shift (raw).
extern "C" std::uint32_t source_music_buffer_size_x64_port(const std::uint64_t *ctx) noexcept
{
    const auto period_ptr = reinterpret_cast<const std::uint32_t *>(static_cast<std::uintptr_t>(ctx[0]));
    const auto rate_ptr = reinterpret_cast<const std::uint32_t *>(static_cast<std::uintptr_t>(ctx[1]));
    const auto scale_ptr = reinterpret_cast<const std::uint32_t *>(static_cast<std::uintptr_t>(ctx[2]));
    const auto quarter_ptr = reinterpret_cast<std::uint32_t *>(static_cast<std::uintptr_t>(ctx[3]));
    const auto bytes_ptr = reinterpret_cast<std::uint32_t *>(static_cast<std::uintptr_t>(ctx[4]));
    const auto sectors_ptr = reinterpret_cast<std::uint32_t *>(static_cast<std::uintptr_t>(ctx[5]));
    const auto stop_ptr = reinterpret_cast<std::uint32_t *>(static_cast<std::uintptr_t>(ctx[6]));

    const std::uint32_t period = *period_ptr;
    const std::uint32_t quarter = period >> 2;
    *quarter_ptr = quarter;
    const std::uint32_t rate = *rate_ptr;

    const double scaled = static_cast<double>(period) * static_cast<double>(rate) * music_scale;
    std::uint32_t bytes = ftol_low_dword(scaled);
    // rate / (1000 / period): the x87 chain keeps BOTH roundings.
    const double seconds = static_cast<double>(rate) / (music_thousand / static_cast<double>(period));
    bytes = bytes * *scale_ptr; // IMUL, wraps at 32 bits
    *bytes_ptr = bytes;

    const unsigned shift = static_cast<std::uint8_t>(ctx[7]);
    const std::uint32_t sectors = (bytes >> shift) + 1;
    *sectors_ptr = sectors;

    const std::uint32_t seconds_i = ftol_low_dword(seconds);
    std::uint32_t need = 1u << shift;
    need = need * sectors; // unsigned wrap
    if (need < seconds_i)  // unsigned compare, JB
        return 0;          // insufficient

    const std::uint32_t sum = quarter + *period_ptr; // reload, wraps
    // 45FF0A: unsigned high product of rate * 0x10624DD3, >> 6 (rate/1000).
    const std::uint64_t magic =
        static_cast<std::uint64_t>(rate) * static_cast<std::uint64_t>(0x10624dd3ull);
    const std::uint32_t per_mille = static_cast<std::uint32_t>(magic >> 32) >> 6;
    *stop_ptr = sum * per_mille;
    return 1;
}
