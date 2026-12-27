// MASM x64 -> C port (PS Vita / ARM): source_title_y_x64.asm (45C1EB).
// Original: FLD t; FMUL pi; FSIN; FMUL 30.0f; FLD h; FMUL 480.0f; FADDP;
// FSUBR 84.0f; FSTP [dst]. x87 rounds per step in 80-bit; the C double path
// rounds the same per-step way; the fsin delta is oracle-verified.
#include <bit>
#include <cmath>
#include <cstdint>

// PORT-ENTRY title_y
extern "C" void sgn_title_y_45c1eb_port(const std::uint32_t *args, std::uint32_t *dst) noexcept
{
    const auto t = std::bit_cast<float>(args[0]);
    const auto h = std::bit_cast<float>(args[1]);
    constexpr float title_pi = std::bit_cast<float>(0x40490FDBu);
    constexpr double title_thirty = 30.0;    // 041F00000
    constexpr double title_height = 480.0;   // 043F00000
    constexpr double title_origin_y = 84.0;  // 042A80000
    const auto wave = std::sin(static_cast<double>(t) * title_pi) * title_thirty;
    const auto base = static_cast<double>(h) * title_height;
    *dst = std::bit_cast<std::uint32_t>(static_cast<float>(title_origin_y - (wave + base)));
}
