// MASM x64 -> C port (PS Vita / ARM): source_enter_name_x64.asm.
// Seven x87 leaves for the name-entry screen. Every chain computes in
// double (the x87 80-bit intermediate is emulated by per-step double
// rounding; oracle-verified on the real caller domain for the fsin-class
// functions). FISTP truncate: C cast (full int64 domain, RC_CHOP).
#include <bit>
#include <cstdint>
#include <cmath>

namespace
{
constexpr float enter_step = 0.03f;    // 03cf5c28f, 46EBC0
constexpr float enter_224 = 224.0f;    // 043600000, 46EBF4
constexpr float enter_32 = 32.0f;      // 042000000, 46E5FC
constexpr float enter_96 = 96.0f;      // 042c00000, 46E624
constexpr float enter_256 = 256.0f;    // 043800000, 46E2E0
constexpr float enter_128 = 128.0f;    // 043000000, 46E3EC
constexpr float enter_64 = 64.0f;      // 042800000, 46E570
constexpr float enter_one = 1.0f;      // 03f800000, 46E264
constexpr float enter_200 = 200.0f;    // 043480000, 46E378
constexpr float enter_pi = 3.14159274f;// 040490fdbh, 46E540
constexpr float enter_20 = 20.0f;      // 041a00000, 46E358
constexpr float enter_80 = 80.0f;      // 042a00000, 46E46C
} // namespace

// 4546AD..D5: phase + step → the fractional remainder (sign kept).
// The FISTP truncates in the full int64 domain; only the LOW dword reloads.
extern "C" void sgn_enter_name_fraction_port(const std::uint32_t *args,
                                             std::uint32_t *dst) noexcept
{
    const auto phase = std::bit_cast<float>(args[0]);
    const auto sum = static_cast<double>(phase) + static_cast<double>(enter_step);
    const auto truncated = static_cast<std::int64_t>(sum); // RC_CHOP
    const auto low = static_cast<float>(static_cast<std::int32_t>(
        static_cast<std::uint64_t>(truncated))); // FILD reloads the LOW dword
    *dst = std::bit_cast<std::uint32_t>(static_cast<float>(sum - low));
}

// 43D8F0: linear interpolation with edge direction handling.
extern "C" void sgn_enter_name_linear_43d8f0_port(const std::uint32_t *args,
                                                  std::uint32_t *dst) noexcept
{
    const auto current = std::bit_cast<float>(args[0]);
    const auto target = std::bit_cast<float>(args[1]);
    const auto speed = std::bit_cast<float>(args[2]);
    if (current == target || std::isunordered(current, target))
    {
        *dst = args[0];
        return;
    }
    const double distance = std::abs(static_cast<double>(target) - current);
    if (speed >= distance)
    {
        *dst = args[1];
        return;
    }
    const double step = target < current ? -static_cast<double>(speed) : speed;
    *dst = std::bit_cast<std::uint32_t>(static_cast<float>(current + step));
}

// FILD/FSTP: int32 → float (exact).
extern "C" void sgn_enter_name_integer_float_port(const std::uint32_t *args,
                                                  std::uint32_t *dst) noexcept
{
    *dst = std::bit_cast<std::uint32_t>(
        static_cast<float>(static_cast<std::int32_t>(args[0])));
}

// 454836..454895: the 6-value frame layout from {x,y}.
extern "C" void sgn_enter_name_layout_port(const std::uint32_t *args,
                                           std::uint32_t *dst) noexcept
{
    const auto x = std::bit_cast<float>(args[0]);
    const auto y = std::bit_cast<float>(args[1]);
    const double left = static_cast<double>(x) - enter_224;
    const double top = static_cast<double>(y) - enter_96;
    dst[0] = std::bit_cast<std::uint32_t>(static_cast<float>(left));
    dst[1] = std::bit_cast<std::uint32_t>(static_cast<float>(top));
    dst[2] = std::bit_cast<std::uint32_t>(static_cast<float>(left - enter_32));
    dst[3] = std::bit_cast<std::uint32_t>(static_cast<float>(top - enter_32));
    dst[4] = std::bit_cast<std::uint32_t>(x + enter_256);
    dst[5] = std::bit_cast<std::uint32_t>(y + enter_128);
}

// 4548BF/45491D/4549C9/454A3B: cell coordinate = x*64 + y.
extern "C" void sgn_enter_name_cell_port(const std::uint32_t *args,
                                         std::uint32_t *dst) noexcept
{
    const auto x = std::bit_cast<float>(args[0]);
    const auto y = std::bit_cast<float>(args[1]);
    *dst = std::bit_cast<std::uint32_t>(static_cast<float>(static_cast<double>(x) * enter_64 + y));
}

// 45492F..454968: the edit panel {slide, original_bottom} → {y,top,bottom}.
// FSTs retain the unrounded 80-bit intermediate until the final FSTP.
extern "C" void sgn_enter_name_edit_panel_port(const std::uint32_t *args,
                                               std::uint32_t *dst) noexcept
{
    const auto slide = std::bit_cast<float>(args[0]);
    const auto bottom = std::bit_cast<float>(args[1]);
    const double y = (static_cast<double>(enter_one) - slide) * enter_200 + bottom + enter_64;
    dst[0] = std::bit_cast<std::uint32_t>(static_cast<float>(y));
    dst[1] = std::bit_cast<std::uint32_t>(static_cast<float>(y - enter_32));
    dst[2] = std::bit_cast<std::uint32_t>(static_cast<float>(y + enter_32));
}

// 454A5F..454A92: the player X from the slide (FSIN class — oracle domain).
extern "C" void sgn_enter_name_player_x_port(const std::uint32_t *args,
                                             std::uint32_t *dst) noexcept
{
    const auto slide = std::bit_cast<float>(args[0]);
    const auto angle = static_cast<double>(slide) * static_cast<double>(enter_pi);
    const auto x = std::sin(angle) * enter_20 + enter_80;
    *dst = std::bit_cast<std::uint32_t>(static_cast<float>(enter_224 - x));
}
