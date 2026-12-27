// MASM x64 -> C port (PS Vita / ARM): source_unlock_draw_x64.asm — the
// unlock-screen row x and text rectangle. All chains are double-exact
// (float32 operands, small integer factors); one float rounding per store.
#include <bit>
#include <cstdint>

namespace
{
constexpr double unlock_width = std::bit_cast<float>(0x44200000u);      // 640.0f ;46E758
constexpr double unlock_center = std::bit_cast<float>(0x43a00000u);     // 320.0f ;46E1D4
constexpr double unlock_scale = std::bit_cast<float>(0x3fa00000u);      // 1.25f  ;45E006
constexpr double unlock_font_height = std::bit_cast<float>(0x41800000u); // 16.0f ;46E49C
constexpr double unlock_line_factor = std::bit_cast<float>(0x3f59999au); // 0.85f ;4793D8
constexpr double unlock_padding = std::bit_cast<float>(0x41a00000u);    // 20.0f  ;46E358
constexpr double unlock_half_width = std::bit_cast<float>(0x43910000u); // 290.0f ;46EBAC
constexpr double unlock_half = std::bit_cast<float>(0x3f000000u);       // 0.5f   ;46E1D8
constexpr double unlock_top = std::bit_cast<float>(0x43ae0000u);        // 348.0f ;46EC58
constexpr double unlock_bottom = std::bit_cast<float>(0x43b00000u);     // 352.0f ;46EC34
} // namespace

extern "C" void sgn_unlock_x_45dfc5_port(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    const double row = static_cast<std::int32_t>(in[0]); // FILD
    const double scroll = std::bit_cast<float>(in[1]);
    *out = std::bit_cast<std::uint32_t>(
        static_cast<float>((row - scroll) * unlock_width + unlock_center));
}

extern "C" void sgn_unlock_rect_45e006_port(const std::uint32_t *in, std::uint32_t *out) noexcept
{
    const double x = std::bit_cast<float>(in[0]);
    const std::int32_t lines = static_cast<std::int32_t>(in[1]); // FIMUL
    const double height = unlock_scale * unlock_font_height * unlock_line_factor *
                              static_cast<double>(lines) +
                          unlock_padding;
    out[0] = std::bit_cast<std::uint32_t>(static_cast<float>(x - unlock_half_width));
    out[2] = std::bit_cast<std::uint32_t>(static_cast<float>(x + unlock_half_width));
    out[1] = std::bit_cast<std::uint32_t>(static_cast<float>(unlock_top - height * unlock_half));
    out[3] = std::bit_cast<std::uint32_t>(static_cast<float>(height * unlock_half + unlock_bottom));
}
