// MASM x64 -> C port (PS Vita / ARM): source_menu_fill_x64.asm — the menu
// fill helper pair.
//
// alpha: ECX carries float32 BITS. Clamp to [0,1] with the asm's edge order
// (NaN -> 0: the first FCOMP is unordered), multiply by 255 exactly, then the
// 462860 truncating FISTP to signed 64 (round-toward-zero CW) taking the low
// dword. After the clamp the product is <= 255 so the FISTP out-of-range
// integer-indefinite path is unreachable.
//
// geometry: row (int32) scales by 32 and adds into two accumulating fields;
// the rectangle spans are plain float32 differences (double-exact).
#include <bit>
#include <cstdint>

namespace
{
constexpr double fill_one = std::bit_cast<float>(0x3f800000u);     // 1.0f
constexpr double fill_alpha_scale = std::bit_cast<float>(0x437f0000u); // 255.0f ;46E1E4
constexpr double fill_row_scale = std::bit_cast<float>(0x42000000u);   // 32.0f  ;46E5FC
} // namespace

extern "C" std::uint32_t source_menu_fill_alpha_x87_port(std::uint32_t alpha_bits) noexcept
{
    const double a = std::bit_cast<float>(alpha_bits);
    double clamped;
    if (!(a >= 0.0)) // C0 set (a < 0 or unordered/NaN) -> minimum
        clamped = 0.0;
    else if (a <= fill_one) // C0|C3 set -> keep the input
        clamped = a;
    else
        clamped = fill_one; // a > 1 -> maximum
    const double scaled = clamped * fill_alpha_scale; // exact (<= 8+24 bits)
    return static_cast<std::uint32_t>(
        static_cast<std::int64_t>(scaled)); // FISTP truncation, low dword
}

extern "C" void source_menu_fill_geometry_x87_port(std::uint32_t *out, const std::uint32_t *rect,
                                                   std::uint32_t row) noexcept
{
    const double row_scaled =
        static_cast<std::int32_t>(row) * fill_row_scale; // FILD + FMUL
    out[1] = rect[0]; // x copy
    out[2] = rect[1]; // y copy
    out[3] = std::bit_cast<std::uint32_t>(static_cast<float>(
        static_cast<double>(std::bit_cast<float>(rect[2])) -
        static_cast<double>(std::bit_cast<float>(rect[0]))));
    out[4] = std::bit_cast<std::uint32_t>(static_cast<float>(
        static_cast<double>(std::bit_cast<float>(rect[3])) -
        static_cast<double>(std::bit_cast<float>(rect[1]))));
    out[6] = std::bit_cast<std::uint32_t>(
        static_cast<float>(std::bit_cast<float>(out[6]) + row_scaled));
    out[8] = std::bit_cast<std::uint32_t>(
        static_cast<float>(std::bit_cast<float>(out[8]) + row_scaled));
}
