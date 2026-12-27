// MASM x64 -> C port (PS Vita / ARM): source_bmp_splash_x64.asm.
// fraction: FLD step; FADD phase; FLD st(0) (duplicate); FSTCW chop; FISTP
// qword (truncate toward zero, the full int64 domain); FILD the low dword;
// FSUBR st(0),st(1) (sum - trunc(sum) = the fractional remainder, sign kept);
// FSTP [dst]. The C path: trunc via C cast (the full int64 domain like FISTP),
// then double subtract. y: FLD phase; FMUL pi; FSIN; FMUL amplitude;
// FSUBR 240.0f; FSTP — the fsin-дивергенция class (oracle over the real
// phase domain).
#include <bit>
#include <cstdint>
#include <cmath>

extern "C" void sgn_bmp_splash_fraction_45b669_port(const std::uint32_t *args,
                                                    std::uint32_t *dst) noexcept
{
    const auto step = std::bit_cast<float>(args[0]);
    const auto phase = std::bit_cast<float>(args[1]);
    const auto sum = static_cast<double>(step) + static_cast<double>(phase);
    const auto truncated = static_cast<std::int64_t>(sum); // RC_CHOP: truncate
    const auto low = static_cast<float>(static_cast<std::int32_t>(
        static_cast<std::uint64_t>(truncated))); // FILD reloads the LOW dword
    *dst = std::bit_cast<std::uint32_t>(static_cast<float>(sum - low));
}
extern "C" void sgn_bmp_splash_y_45b6b1_port(const std::uint32_t *args,
                                             std::uint32_t *dst) noexcept
{
    const auto phase = std::bit_cast<float>(args[0]);
    const auto amplitude = std::bit_cast<float>(args[1]);
    constexpr float splash_pi = 3.14159274f;  // 040490FDB
    constexpr float splash_origin = 240.0f;   // 043700000
    const auto waved = std::sin(static_cast<double>(phase) * splash_pi) * amplitude;
    *dst = std::bit_cast<std::uint32_t>(static_cast<float>(splash_origin - waved));
}
