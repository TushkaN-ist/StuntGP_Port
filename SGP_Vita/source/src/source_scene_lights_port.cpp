// MASM x64 -> C port (PS Vita / ARM): source_scene_lights_x64.asm — the
// per-light record fields and the ambient channel packing. The 462860
// truncating FISTP semantics carry the batch-2 indefinite rule.
#include <bit>
#include <cstdint>

namespace
{
constexpr double light_radius = std::bit_cast<float>(0x40980000u); // 4.75f ;PE46E6FC

std::uint32_t ftol_low_dword(double x) noexcept
{
    if (x != x) return 0;
    if (x >= 9223372036854775808.0 || x < -9223372036854775808.0) return 0;
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(x));
}
} // namespace

extern "C" void sgn_source_light_record_42d756_port(std::uint32_t *record) noexcept
{
    if (record[0] == 1 && record[1] == 1)
    {
        const double scaled = std::bit_cast<float>(record[2]) * light_radius;
        record[2] = std::bit_cast<std::uint32_t>(static_cast<float>(scaled * scaled));
        return;
    }
    // Products widen to double explicitly (C++ float*float would round at
    // 24 bits; the x87 stack holds the exact 48-bit products).
    const double g = static_cast<double>(std::bit_cast<float>(record[0x6c / 4])) *
                     static_cast<double>(std::bit_cast<float>(record[2]));
    const double r = static_cast<double>(std::bit_cast<float>(record[0x70 / 4])) *
                     static_cast<double>(std::bit_cast<float>(record[2]));
    const float r_word = static_cast<float>(r); // FSTP spill, reloaded below
    const double b = static_cast<double>(std::bit_cast<float>(record[0x68 / 4])) *
                     static_cast<double>(std::bit_cast<float>(record[2]));
    record[0x78 / 4] = ftol_low_dword(b);
    record[0x7c / 4] = ftol_low_dword(g);
    record[0x80 / 4] = ftol_low_dword(r_word);
}

extern "C" void sgn_source_light_ambient_42d7e0_port(std::uint32_t *state) noexcept
{
    const double a = std::bit_cast<float>(state[0]);
    const double p1 = a * std::bit_cast<float>(state[1]);
    const double p2 = a * std::bit_cast<float>(state[2]); // [rcx+8]
    const double p3 = a * std::bit_cast<float>(state[3]); // [rcx+12]
    const float p2_word = static_cast<float>(p2); // FST spill
    const float p3_word = static_cast<float>(p3); // FSTP spill
    state[6] = std::bit_cast<std::uint32_t>(p3_word); // raw bit copy
    state[4] = std::bit_cast<std::uint32_t>(static_cast<float>(p1));
    state[5] = std::bit_cast<std::uint32_t>(static_cast<float>(p2));
    const std::uint32_t i1 = ftol_low_dword(p1);
    const std::uint32_t i2 = ftol_low_dword(p2_word);
    const std::uint32_t i3 = ftol_low_dword(p3_word);
    state[7] = i1 << 8;
    state[8] = i2 << 8;
    state[9] = i3 << 8;
}
