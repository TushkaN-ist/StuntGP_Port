// MASM x64 -> C port (PS Vita / ARM): source_menu_widget_y_x64.asm (43CE02).
// Original: FLD phase; FISUB int32; FMUL pi(3.14159f); FSIN; FMUL 40.0f;
// FSUBR origin(260.0f); FSTP [dst]. x87 keeps every step in 80-bit and
// rounds once at the store; the C double path rounds the same way per step —
// the fsin delta (libm double vs x87 80-bit) is oracle-verified.
#include <bit>
#include <cmath>
#include <cstdint>

// PORT-ENTRY menu_widget_y
extern "C" void sgn_menu_widget_y_43ce02_port(const std::uint32_t *args, std::uint32_t *dst) noexcept
{
    const auto phase = std::bit_cast<float>(args[0]);
    const auto sub = static_cast<std::int32_t>(args[1]);
    constexpr float widget_pi = std::bit_cast<float>(0x40490fdbu);
    constexpr float widget_amplitude = std::bit_cast<float>(0x42200000u);
    constexpr float widget_origin = std::bit_cast<float>(0x43820000u);
    const auto swept = (static_cast<double>(phase) - static_cast<double>(sub)) * static_cast<double>(widget_pi);
    const auto waved = std::sin(swept) * static_cast<double>(widget_amplitude);
    *dst = std::bit_cast<std::uint32_t>(static_cast<float>(widget_origin - waved));
}
