// MASM x64 -> C port (PS Vita / ARM): source_race_hud_draw_x64.asm — the
// HUD numeric leaves. Layout records use the clamped running value; the
// displacement leaf keeps X/Y clamped through double chains and applies the
// 6+1 pair writes with the retained extended X; the 462860 FTOLs carry the
// batch-2 indefinite-low-dword semantics.
#include <bit>
#include <cstdint>

namespace
{
constexpr double hud_zero = 0.0;
constexpr double hud_100 = std::bit_cast<float>(0x42c80000u);       // 100 ;PE46E2F0
constexpr double hud_percent = std::bit_cast<float>(0x3c23d70au);   // 0.01f ;PE46E294
constexpr double hud_128 = std::bit_cast<float>(0x43000000u);       // 128 ;PE46E3EC
constexpr double hud_neg128 = std::bit_cast<float>(0xc3000000u);    // -128 ;PE46EB94
constexpr double hud_200 = std::bit_cast<float>(0x43480000u);       // 200 ;PE46E378
constexpr double hud_256 = std::bit_cast<float>(0x43800000u);       // 256 ;PE46E2E0
constexpr double hud_32 = std::bit_cast<float>(0x42000000u);        // 32 ;PE46E5FC
constexpr double hud_94 = std::bit_cast<float>(0x42bccccdu);        // 94 ;PE46EB4C
constexpr double hud_11 = std::bit_cast<float>(0x41600000u);        // 11 ;PE46EB48
constexpr double hud_4 = std::bit_cast<float>(0x40800000u);         // 4 ;PE46E20C
constexpr double hud_44_6 = std::bit_cast<float>(0x42333333u);      // 44.6 ;PE46EB44
constexpr double hud_82_6 = std::bit_cast<float>(0x42a4cccdu);      // 82.6 ;PE46EB40
constexpr double hud_1_5 = std::bit_cast<float>(0x3fc00000u);       // 1.5 ;PE46E580
constexpr double hud_5_3333 = std::bit_cast<float>(0x40aaaaabu);    // 5.3333 ;PE46EB6C
constexpr double hud_66 = std::bit_cast<float>(0x42840000u);        // 66 ;PE46EB68
constexpr double hud_550 = std::bit_cast<float>(0x440f8000u);       // 550 ;PE46EB64
constexpr double hud_86_8 = std::bit_cast<float>(0x42acccccu);      // 86.8 ;PE46EB70
constexpr double hud_100_2 = std::bit_cast<float>(0x42cccccdu);     // 100.000015 ;PE46EB80
constexpr double hud_20 = std::bit_cast<float>(0x42a00000u);        // 20 ;PE46E46C
constexpr double hud_480 = std::bit_cast<float>(0x43f00000u);       // 480 ;PE46E754

float f32(double v) noexcept { return static_cast<float>(v); }
std::uint32_t bits(float v) noexcept { return std::bit_cast<std::uint32_t>(v); }
double fl(std::uint32_t w) noexcept { return std::bit_cast<float>(w); }

std::uint32_t ftol_low_dword(double x) noexcept
{
    if (x != x) return 0;
    if (x >= 9223372036854775808.0 || x < -9223372036854775808.0) return 0;
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(x));
}
} // namespace

extern "C" void sgn_hud_layout_x87_port(const std::uint32_t *value,
                                        const std::uint32_t *countdown,
                                        const std::uint32_t *input,
                                        std::uint32_t *out) noexcept
{
    double running = fl(*value) + fl(*countdown);
    if (!(running <= hud_100)) // C0|C3 clear: strictly above -> clamp
        running = hud_100;
    // Both lanes multiply the EXTENDED running value.
    out[4] = bits(f32(static_cast<double>(static_cast<std::int32_t>(input[2])) *
                      running * hud_percent + fl(input[0])));
    out[5] = bits(f32(static_cast<double>(static_cast<std::int32_t>(input[3])) *
                      running * hud_percent + fl(input[1])));
}

extern "C" std::uint32_t sgn_hud_displacement_x87_port(const std::uint32_t *delta,
                                                       std::uint32_t *layouts,
                                                       const std::uint32_t *owner) noexcept
{
    double x = fl(delta[0]);
    if (!(x <= hud_128)) // above 128 -> clamp
        x = hud_128;
    else if (x < hud_neg128) // below -128
        x = hud_neg128;
    double y = fl(delta[1]);
    if (!(y <= hud_128))
        y = hud_128;
    else if (y < hud_neg128)
        y = hud_neg128;
    const std::uint32_t selected = owner[0];
    if (selected >= 4)
        return 0;
    std::uint32_t *row = layouts + (628 / 4) * selected;
    // The X lane adds the clamped X word; the Y lane adds the clamped Y
    // (kept extended on the stack across the whole loop).
    const float x_word = f32(x);
    const double y_ext = y;
    for (unsigned i = 0; i < 6; ++i)
    {
        row[4] = bits(f32(fl(row[4]) + x_word));
        row[5] = bits(f32(fl(row[5]) + y_ext));
        row += 24 / 4;
    }
    row[4] = bits(f32(fl(row[4]) + x_word));
    row[5] = bits(f32(fl(row[5]) + y_ext));
    return 1;
}

extern "C" std::uint32_t sgn_hud_energy_ratio_x87_port(const std::uint64_t *owners) noexcept
{
    const auto *energy_owner = reinterpret_cast<const std::uint32_t *>(static_cast<std::uintptr_t>(owners[0]));
    const double energy = fl(energy_owner[0]);
    if (energy == hud_zero) // C3: zero arm
        return 0;
    const auto *capacity = reinterpret_cast<const std::uint32_t *>(static_cast<std::uintptr_t>(owners[1]));
    const auto *capture = reinterpret_cast<const std::uint32_t *>(static_cast<std::uintptr_t>(owners[2]));
    const auto *threshold = reinterpret_cast<const std::uint32_t *>(static_cast<std::uintptr_t>(owners[3]));
    auto *ratio = reinterpret_cast<std::uint32_t *>(static_cast<std::uintptr_t>(owners[4]));   // [rcx+32]
    auto *spill = reinterpret_cast<std::uint32_t *>(static_cast<std::uintptr_t>(owners[5]));   // [rcx+40]
    const double q = energy / fl(*capacity);
    spill[0] = capture[0]; // lossless identity transport
    ratio[0] = bits(f32(q)); // FST; compare uses the unrounded value
    return q < fl(*threshold) ? 1u : 2u;
}

extern "C" std::uint32_t sgn_hud_energy_phase_x87_port(const std::uint32_t *phase) noexcept
{
    return ftol_low_dword(fl(*phase) * hud_200);
}

extern "C" std::uint32_t sgn_hud_energy_volume_x87_port(const std::uint32_t *level,
                                                        const std::uint32_t *base) noexcept
{
    return ftol_low_dword((fl(*level) - fl(*base)) * hud_256 + hud_32);
}

extern "C" void sgn_hud_energy_draw_x87_port(std::uint32_t *out,
                                             const std::uint32_t *motion,
                                             const std::uint32_t *element) noexcept
{
    const double base = fl(motion[0]) * hud_94;
    out[0] = 6;
    out[76 / 4] = 0;
    out[80 / 4] = 0;
    out[84 / 4] = 0;
    out[88 / 4] = 0x442a0000u;
    out[96 / 4] = 0;
    out[104 / 4] = 0x442a0000u;
    out[112 / 4] = 0x41666667u;
    out[120 / 4] = 0x44390000u;
    const double plus11 = base + hud_11;
    out[92 / 4] = bits(f32(plus11)); // FST keeps it extended
    out[100 / 4] = bits(f32(plus11 * hud_4));
    out[124 / 4] = 0;
    out[128 / 4] = 0x41666667u;
    out[132 / 4] = 0;
    out[136 / 4] = 0x44390000u;
    out[12 / 4] = 0x3f51eb85u;
    out[16 / 4] = 0x42bccccdu;
    out[20 / 4] = 0x41666667u;
    out[40 / 4] = 0x0b;
    out[108 / 4] = bits(f32(base)); // FST
    out[116 / 4] = bits(f32(base * hud_4));
    out[44 / 4] = 0x20;
    out[4 / 4] = bits(f32(fl(element[4]) + hud_44_6));
    out[8 / 4] = bits(f32(fl(element[5]) + hud_82_6 - hud_1_5));
}

extern "C" void sgn_hud_notice_first_x87_port(std::uint32_t *out, std::uint32_t ticks,
                                              std::uint32_t arg_r8,
                                              std::uint32_t *motion_out) noexcept
{
    const double motion = static_cast<double>(ticks) * hud_5_3333;
    out[0] = 2;
    out[8 / 4] = 0x42933333u;
    out[12 / 4] = 0x3f7ae148u;
    out[24 / 4] = 0;
    out[28 / 4] = 0;
    out[32 / 4] = 0x44250000u;
    out[36 / 4] = 0x43c00000u;
    out[16 / 4] = 0x43040000u;
    out[20 / 4] = 0x4299999au;
    motion_out[0] = bits(f32(motion)); // FST keeps extended for the FSUB
    out[4 / 4] = bits(f32(motion - hud_66));
    out[40 / 4] = 0x0f;
    out[44 / 4] = 0x48;
    out[48 / 4] = arg_r8;
}

extern "C" void sgn_hud_notice_second_x87_port(std::uint32_t *out,
                                               const std::uint32_t *motion,
                                               std::uint32_t arg_r8) noexcept
{
    out[0] = 2;
    out[8 / 4] = 0x43166666u;
    out[12 / 4] = 0x3f7ae148u;
    out[24 / 4] = 0;
    out[28 / 4] = 0x43c20000u;
    out[4 / 4] = bits(f32(hud_550 - fl(*motion)));
    out[32 / 4] = 0x44500000u;
    out[36 / 4] = 0x44210000u;
    out[16 / 4] = 0x43266667u;
    out[20 / 4] = 0x424ccccdu;
    out[40 / 4] = 0x0f;
    out[44 / 4] = 0x48;
    out[48 / 4] = arg_r8;
}

extern "C" void sgn_hud_finish_x87_port(std::uint32_t *out, const std::uint32_t *motion,
                                        std::uint32_t arg_r8) noexcept
{
    out[0] = 2;
    out[4 / 4] = 0x43266666u;
    out[12 / 4] = 0x3f7d70a4u;
    out[24 / 4] = 0;
    out[28 / 4] = 0;
    out[8 / 4] = bits(f32(hud_86_8 - fl(*motion)));
    out[32 / 4] = 0x44800000u;
    out[36 / 4] = 0x44800000u;
    out[16 / 4] = 0x4399999au;
    out[20 / 4] = 0x4399999au;
    out[40 / 4] = 0x0f;
    out[44 / 4] = 0x48;
    out[48 / 4] = arg_r8;
}

extern "C" void sgn_hud_start_x87_port(std::uint32_t *out, const std::uint32_t *motion,
                                       std::uint32_t arg_r8) noexcept
{
    out[0] = 2;
    out[4 / 4] = 0x43266666u;
    out[12 / 4] = 0x3f7d70a4u;
    out[24 / 4] = 0;
    out[28 / 4] = 0;
    out[8 / 4] = bits(f32(fl(*motion) + hud_100_2));
    out[32 / 4] = 0x44800000u;
    out[36 / 4] = 0x44800000u;
    out[16 / 4] = 0x4399999au;
    out[20 / 4] = 0x4319999au;
    out[40 / 4] = 0x0f;
    out[44 / 4] = 0x48;
    out[48 / 4] = arg_r8;
}

extern "C" std::uint32_t sgn_hud_wrong_y_x87_port(const std::uint32_t *value) noexcept
{
    return bits(f32(fl(*value) + hud_20));
}

extern "C" std::uint32_t sgn_hud_notice_y_x87_port(std::uint32_t frame) noexcept
{
    return bits(f32(hud_480 - static_cast<double>(frame))); // FSUBR, zero-ext FILD
}
