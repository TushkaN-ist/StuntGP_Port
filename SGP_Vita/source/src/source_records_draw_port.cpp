// MASM x64 -> C port (PS Vita / ARM): source_records_draw_x64.asm — the
// records screen list geometry.
// first_y (45955F): pure arithmetic (FILD/FMUL/FSUBR chains, one FSTP32);
// every operand and product fits double exactly, so the double chain is
// byte-identical (one final rounding).
// wave (4595E8): phase (+ odd-phase on odd rows) * pi then FSIN * amplitude
// — the documented fsin-class platform divergence; the oracle checks the real
// caller domain.
#include <bit>
#include <cmath>
#include <cstdint>

namespace
{
constexpr double records_line_step = std::bit_cast<float>(0x41e00000u); // 28.0f  ;46EC10
constexpr double records_half = std::bit_cast<float>(0x3f000000u);      // 0.5f   ;46E1D8
constexpr double records_y_center = std::bit_cast<float>(0x436b0000u);  // 235.0f ;46EC0C
constexpr double records_pi = std::bit_cast<float>(0x40490fdbu);        // 3.1415927f ;46E540
} // namespace

extern "C" void sgn_records_first_y_45955f_port(const std::uint32_t *in,
                                                std::uint32_t *out) noexcept
{
    const double visible_minus_1 = static_cast<std::int32_t>(in[0]); // FILD
    const double scroll_int = static_cast<std::int32_t>(in[1]);      // FILD
    const double scroll_f = std::bit_cast<float>(in[2]);
    const double top = records_y_center - visible_minus_1 * records_line_step * records_half;
    const double scroll = (scroll_f - scroll_int) * records_line_step;
    *out = std::bit_cast<std::uint32_t>(static_cast<float>(top - scroll));
}

extern "C" void sgn_records_wave_4595e8_port(const std::uint32_t *in,
                                             std::uint32_t *out) noexcept
{
    double theta = std::bit_cast<float>(in[0]);
    if (in[1] != 0)
        theta += std::bit_cast<float>(in[2]);
    theta *= records_pi;
    *out = std::bit_cast<std::uint32_t>(
        static_cast<float>(std::sin(theta) * std::bit_cast<float>(in[3])));
}
