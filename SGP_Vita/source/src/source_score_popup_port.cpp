// MASM x64 -> C port (PS Vita / ARM): source_score_popup_update_x64.asm —
// the score popup animation leaves (prefix/overlay/tail/sparkle). The popup
// fields live at popup+0x18 ("p" below); the asm's ECX dataflow is tracked
// explicitly (band paths load [p+0x14]; the caller's ECX is the popup
// pointer low dword, so the port derives it the same way from the pointer).
#include <bit>
#include <cstdint>

namespace
{
constexpr double score_terminal_y = std::bit_cast<float>(0x4326aaabu);  // 165.333
constexpr double score_turn = std::bit_cast<float>(0x43b40000u);         // 360
constexpr double score_zero = 0.0;
constexpr double score_scale = std::bit_cast<float>(0x437f0000u);        // 255
constexpr double score_speed_squared = std::bit_cast<float>(0x46d9038eu); // 27777.78
constexpr double score_random_scale = std::bit_cast<float>(0x38000100u); // 3.05185e-5
constexpr double score_noise_y = std::bit_cast<float>(0x40f00000u);     // 7.5
constexpr double score_half = std::bit_cast<float>(0x3f000000u);        // 0.5
constexpr double score_screen_x = std::bit_cast<float>(0x43a00000u);    // 320
constexpr double score_screen_y = std::bit_cast<float>(0x43700000u);    // 240
constexpr double score_timer = std::bit_cast<float>(0x42700000u);        // 60

float f32(double v) noexcept { return static_cast<float>(v); }
std::uint32_t bits(float v) noexcept { return std::bit_cast<std::uint32_t>(v); }
double fl(std::uint32_t w) noexcept { return std::bit_cast<float>(w); }

std::uint32_t ftol_low(std::uint64_t &hi, double x) noexcept
{
    if (x != x || x >= 9223372036854775808.0 || x < -9223372036854775808.0)
    {
        hi = 0x8000000000000000ull; // integer indefinite: LOW dword is 0
        return 0u;
    }
    const std::int64_t v = static_cast<std::int64_t>(x);
    hi = (static_cast<std::uint64_t>(v) >> 32) & 0xffffffffu;
    return static_cast<std::uint32_t>(v);
}

// score_blend: pure 32-bit DWORD math (green<<16 | red<<8 | blue).
std::uint32_t score_blend(std::uint32_t from_ecx, std::uint32_t from_edx,
                          std::uint32_t amount) noexcept
{
    std::uint32_t r9 = (from_ecx >> 16) & 0xff;
    std::uint32_t r11 = (from_edx >> 16) & 0xff;
    r11 = ((r11 - r9) * amount) & 0xffffff00u;
    r11 += r9 << 8;
    std::uint32_t eax = r11 << 8;
    r9 = (from_ecx >> 8) & 0xff;
    r11 = (from_edx >> 8) & 0xff;
    r11 = ((r11 - r9) * amount) & 0xffffff00u;
    r11 += r9 << 8;
    eax |= r11;
    std::uint32_t low_d = from_edx & 0xff;
    std::uint32_t low_c = from_ecx & 0xff;
    std::uint32_t blue = (low_d - low_c) * amount;
    blue = static_cast<std::uint32_t>(static_cast<std::int32_t>(blue) >> 8); // SAR
    blue += low_c;
    return eax | blue;
}

// score_random: the MSVC LCG folded to [-16383, 16384] * amp * scale.
double score_random(std::uint32_t *state, double amplitude) noexcept
{
    std::uint32_t v = *state;
    v = v * 0x343fdu + 0x269ec3u;
    *state = v;
    const std::int32_t folded =
        (static_cast<std::int32_t>(v) >> 16 & 0x7fff) - 0x3fff;
    return static_cast<double>(folded) * amplitude * score_random_scale;
}

// p = popup + 0x18 (uint32-indexed view). Byte offset o => word p[o/4].
struct P
{
    std::uint32_t *w;
    explicit P(void *popup) noexcept
        : w(static_cast<std::uint32_t *>(popup) + 0x18 / 4)
    {
    }
    std::uint32_t &operator[](int byte_off) noexcept { return w[byte_off / 4]; }
};
} // namespace

extern "C" void sgn_source_score_prefix_40179a_port(void *popup,
                                                    const std::uint32_t *gravity) noexcept
{
    P p(popup);
    std::uint32_t ecx = static_cast<std::uint32_t>(
        reinterpret_cast<std::uintptr_t>(popup)); // caller ECX = popup low dword

    p[0x98] = bits(f32(fl(p[0x98]) + fl(p[-4])));
    p[0x9c] = bits(f32(fl(p[0x9c]) + fl(p[0])));

    if (!(fl(p[0]) >= score_terminal_y)) // C0 (incl. unordered): gravity applies
    {
        const double scale = fl(p[0xc]);
        const double x = fl(p[-4]), y = fl(p[0]), z = fl(p[4]);
        const double speed2 = x * x + y * y + z * z;
        if (speed2 <= score_speed_squared)
        {
            const double g0 = fl(gravity[0]) * scale;          // extended
            const float g1 = f32(fl(gravity[1]) * scale);     // rounded word
            const float g2 = f32(fl(gravity[2]) * scale);     // rounded word
            p[-4] = bits(f32(g0 + x));
            p[0] = bits(f32(g1 + y));
            p[4] = bits(f32(g2 + z));
        }
    }

    const std::uint32_t flags = p[-8] & 0xffu;

    if (!(flags & 0x10)) // JZ target: copy the base word
        p[0x48] = p[0x3c];
    else // band 1: [0x48]
    {
        const double frame = static_cast<double>(p[0x10]);
        if (!(frame >= fl(p[0x40]))) // C0 (incl. unordered)
            p[0x48] = bits(f32(frame * fl(p[0x3c]) / fl(p[0x40])));
        else
        {
            ecx = p[0x14];
            const double diff = static_cast<double>(ecx) - fl(p[0x44]);
            if (frame > diff) // C0|C3 clear
                p[0x48] = bits(f32(static_cast<double>(ecx - p[0x10]) * fl(p[0x3c]) /
                                   fl(p[0x44])));
            else
                p[0x48] = bits(f32(fl(p[0x3c])));
        }
    }

    if (!(flags & 0x8))
        p[0x38] = p[0x2c];
    else // band 2: [0x38]
    {
        const double frame = static_cast<double>(p[0x10]);
        if (!(frame >= fl(p[0x30])))
            p[0x38] = bits(f32(frame * fl(p[0x2c]) / fl(p[0x30])));
        else
        {
            ecx = p[0x14];
            const double diff = static_cast<double>(ecx) - fl(p[0x34]);
            if (frame > diff)
                p[0x38] = bits(f32(static_cast<double>(ecx - p[0x10]) * fl(p[0x2c]) /
                                   fl(p[0x34])));
            else
                p[0x38] = bits(f32(fl(p[0x2c])));
        }
    }

    if (flags & 0x1) // band 3: rotation [0x58]
    {
        const double frame = static_cast<double>(p[0x10]);
        double acc;
        if (!(frame >= fl(p[0x50]))) // C0
            acc = (fl(p[0x50]) - frame) * fl(p[0x4c]) / fl(p[0x50]);
        else
        {
            ecx = p[0x14];
            const double diff = static_cast<double>(ecx) - fl(p[0x54]);
            if (frame > diff) // C0|C3 clear: FSUB ST0,ST1 = frame - diff
                acc = (frame - diff) * fl(p[0x4c]) / fl(p[0x54]);
            else
            {
                acc = 0.0;
                p[0x58] = 0;
            }
        }
        const double sum = acc + fl(p[0x58]);
        const float word = f32(sum); // FST spill keeps the extended value
        p[0x58] = bits(word);
        // Turn wrap: >= 360 subtracts; < 0 adds; else keeps the stored word.
        if (!(word < score_turn)) // C0 clear
            p[0x58] = bits(f32(word - score_turn));
        else if (word < score_zero)
            p[0x58] = bits(f32(word + score_turn));
    }

    if (!(flags & 0x20))
        p[0xdc] = p[0x64];
    else // band 4: color blend into [0xdc]
    {
        const double frame = static_cast<double>(p[0x10]);
        std::uint64_t hi;
        if (!(frame >= fl(p[0x5c]))) // C0
        {
            const std::uint32_t f255 = p[0x10] * 255u;
            p[0xdc] = score_blend(p[0x64], p[0x68],
                                  ftol_low(hi, static_cast<double>(f255) / fl(p[0x5c])));
        }
        else
        {
            const double diff = static_cast<double>(p[0x14]) - fl(p[0x60]);
            if (frame > diff) // C0|C3 clear
            {
                const std::uint32_t end255 = p[0x14] * 255u;
                const std::uint32_t ecx255 = ecx * 255u;
                const double t = static_cast<double>(end255 - ecx255) / fl(p[0x60]);
                p[0xdc] = score_blend(p[0x68], p[0x6c],
                                      ftol_low(hi, score_scale - t)); // FSUBR 255
            }
            else
                p[0xdc] = p[0x68];
        }
    }
}

extern "C" std::uint32_t sgn_source_score_overlay_401a10_port(void *popup,
                                                               std::uint32_t *out) noexcept
{
    P p(popup);
    if (p[0x80] != 1)
        return 0;
    const double frame = static_cast<double>(p[0x10]);
    if (!(frame >= fl(p[0x8c]))) // C0
        return 0;
    const double diff = static_cast<double>(p[0x14]) - fl(p[0x90]);
    if (frame >= diff) // C0 clear: past the fade
        return 0;
    const double timer_new = fl(p[0x88]) + fl(p[0x84]);
    p[0x84] = bits(f32(timer_new)); // FST keeps extended
    if (!(timer_new > score_timer))  // C0|C3 set (incl. unordered)
        return 0;
    p[0x84] = 0;
    out[1] = p[0x9c];
    out[0] = bits(f32(fl(p[0xcc]) + fl(p[0x98])));
    return 1;
}

extern "C" void sgn_source_score_tail_401a93_port(void *popup) noexcept
{
    P p(popup);
    const std::uint32_t next = p[0x10] + 1;
    p[0x10] = next;
    if (next >= p[0x14]) // JC skips when frame < end (unsigned)
        p[-0x18] = 0;
    std::uint64_t hi;
    p[0xc4] = ftol_low(hi, fl(p[0x48]));
    if (!(fl(p[0x38]) < 0.0) && !(fl(p[0x38]) > 0.0)) // C3: equal or unordered
        p[0x38] = 0x3dcccccdu;
    p[0xd4] = p[0x38];
    p[0xd8] = p[0x38];
    p[0xc8] = p[0x58];
}

extern "C" void sgn_source_score_sparkle_401064_port(void *popup,
                                                      std::uint32_t *rng,
                                                      const float *extra) noexcept
{
    // Sparkle keeps R10 = RCX: offsets are relative to the popup itself.
    std::uint32_t *p = static_cast<std::uint32_t *>(popup);
    p[53] = 2;
    p[47] = p[48] = 0x43800000u;
    p[4] = 0x18;
    p[11] = 0x1e;
    p[9] = 0xbf000000u; // [R10+0x24] between the two random draws
    p[5] = bits(f32(score_random(rng, 15.0)));
    p[6] = bits(f32(score_random(rng, 7.5) - score_noise_y));
    p[28] = 0;
    p[25] = 0x41000000u;
    p[26] = 0;
    p[27] = 0x41700000u;
    p[20] = 0;
    p[17] = 0x3dcccccdu;
    p[18] = 0x40c00000u;
    p[19] = 0x41700000u;
    p[21] = 0x437f0000u;
    p[22] = 0x41100000u;
    p[23] = 0x41700000u;
    p[35] = 0xffffffffu;
    p[0] = 1;
    p[2] = 0;
    p[10] = 0;
    p[16] = 0;
    p[38] = 0;
    p[13] = 0;
    p[54] = 0x58;
    p[43] = p[4];
    p[55] = 0;
    p[56] = 0;
    p[59] = p[60] = 0x3f800000u;
    p[57] = bits(f32(fl(p[47]) * score_half));
    p[58] = bits(f32(fl(p[48]) * score_half));
    p[44] = bits(f32(score_screen_x - fl(p[57])));
    p[45] = bits(f32(score_screen_y - fl(p[58])));
    p[46] = 0x3f800000u;
    p[44] = bits(f32(static_cast<double>(extra[0]) - fl(p[57])));
    p[45] = bits(f32(static_cast<double>(extra[1]) - fl(p[58])));
}
