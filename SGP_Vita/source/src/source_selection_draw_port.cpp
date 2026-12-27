// MASM x64 -> C port (PS Vita / ARM): source_selection_draw_x64.asm — the
// vehicle-selection screen positions. FSIN paths carry the documented
// fsin-class divergence; every other op is a double-exact chain with one
// final float rounding per store.
#include <bit>
#include <cmath>
#include <cstdint>

namespace
{
constexpr double selection_pi = std::bit_cast<float>(0x40490fdbu); // 3.1415927f
constexpr double selection_twenty = std::bit_cast<float>(0x41a00000u); // 20.0f
constexpr double selection_120 = std::bit_cast<float>(0x42f00000u);    // 120.0f
constexpr double selection_140 = std::bit_cast<float>(0x430c0000u);    // 140.0f
constexpr double selection_half = std::bit_cast<float>(0x3f000000u);   // 0.5f
constexpr double selection_100 = std::bit_cast<float>(0x42c80000u);    // 100.0f
constexpr double selection_200 = std::bit_cast<float>(0x43480000u);    // 200.0f
} // namespace

extern "C" void sgn_selection_player_x_port(const std::uint32_t *in,
                                            std::uint32_t *out) noexcept
{
    const double x = std::bit_cast<float>(in[0]);
    const double phase = std::bit_cast<float>(in[1]);
    if (in[2] == 0) // non-player: x - (120 + 20*sin(phase*pi))
    {
        const double wave = std::sin(phase * selection_pi) * selection_twenty + selection_120;
        *out = std::bit_cast<std::uint32_t>(static_cast<float>(x - wave));
    }
    else // player: (x - 140) - 20*sin(phase*pi)
    {
        const double wave = std::sin(phase * selection_pi) * selection_twenty;
        *out = std::bit_cast<std::uint32_t>(static_cast<float>(x - selection_140 - wave));
    }
}

extern "C" void sgn_selection_frame_xy_port(const std::uint32_t *in,
                                            std::uint32_t *out) noexcept
{
    const double w = std::bit_cast<float>(in[0]);
    const std::int32_t h = static_cast<std::int32_t>(in[1]); // FISUB
    const double f = std::bit_cast<float>(in[2]);
    const double y = std::bit_cast<float>(in[3]);
    const double s = w + selection_half - static_cast<double>(h);
    // The asm stores [rdx+4] first (the (h-w)*200 + y word), then [rdx].
    out[0] = std::bit_cast<std::uint32_t>(
        static_cast<float>(std::sin(s * selection_pi) * selection_100 + f - selection_100));
    out[1] = std::bit_cast<std::uint32_t>(
        static_cast<float>((selection_half - s) * selection_200 + y));
}
