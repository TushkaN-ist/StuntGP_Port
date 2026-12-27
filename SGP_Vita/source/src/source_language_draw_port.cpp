// MASM x64 -> C port (PS Vita / ARM): source_language_draw_x64.asm — the
// language-screen flag carousel position (Source452EE1).
// x87: FILD index; FSUB phase; FMUL tau; FIDIV count; FDUP; FCOS path stores
// x; FSIN path stores y. Both trig paths round ONCE at the final FSTP32; the
// port mirrors the chain in double (exact operand loads, exact small products)
// and rounds once per store. FSIN/FCOS = the documented fsin-class platform
// divergence (x87 microcode vs libm); the oracle checks the real caller
// domain (index int, phase float, count small positive).
#include <bit>
#include <cmath>
#include <cstdint>

namespace
{
constexpr double language_tau = std::bit_cast<float>(0x40c90fdbu); // 6.2831855f ;46E478
constexpr double language_200 = std::bit_cast<float>(0x43480000u); // 200.0f     ;46E378
constexpr double language_68 = std::bit_cast<float>(0x42880000u);  // 68.0f      ;46EBE0
constexpr double language_130 = std::bit_cast<float>(0x43020000u); // 130.0f     ;46EB50
constexpr double language_240 = std::bit_cast<float>(0x43700000u); // 240.0f     ;46E1D0
} // namespace

extern "C" void sgn_language_flag_xy_452ee1_port(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    const std::int32_t index = static_cast<std::int32_t>(in[0]);
    const double phase = std::bit_cast<float>(in[1]);
    const std::int32_t count = static_cast<std::int32_t>(in[2]);
    const double theta = ((static_cast<double>(index) - phase) * language_tau) /
                         static_cast<double>(count);
    out[0] = std::bit_cast<std::uint32_t>(
        static_cast<float>(language_68 + language_200 * std::cos(theta)));
    out[1] = std::bit_cast<std::uint32_t>(
        static_cast<float>(language_240 + language_130 * std::sin(theta)));
}
