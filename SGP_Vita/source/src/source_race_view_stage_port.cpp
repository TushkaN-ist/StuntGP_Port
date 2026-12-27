// MASM x64 -> C port (PS Vita / ARM): source_race_view_stage_x64.asm —
// effect angle/alpha ftol leaves and the impact particle scale clamp.
// The 462860 truncating FISTP semantics (toward zero; NaN / out-of-int64 ->
// integer indefinite 0x8000..00, LOW DWORD returned) follow the batch-2 rule.
#include <bit>
#include <cstdint>

namespace
{
constexpr double effect_angle_factor = std::bit_cast<float>(0x41b60b61u); // 22.755556f ;46EBA0
constexpr double impact_one = std::bit_cast<float>(0x3f800000u);          // 1.0f
constexpr double impact_fifteenth = std::bit_cast<float>(0x3d888889u);    // 0.06666667f ;46E564
constexpr double impact_quarter = std::bit_cast<float>(0x3e800000u);      // 0.25f ;46E24C

std::uint32_t ftol_low_dword(double x) noexcept
{
    if (x != x) return 0;                                        // NaN -> indefinite low
    if (x >= 9223372036854775808.0 || x < -9223372036854775808.0) return 0;
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(x)); // truncate + low dword
}
} // namespace

extern "C" std::uint32_t sgn_source_effect_angle_45e4b3_port(const std::uint32_t *in) noexcept
{
    const double scaled = std::bit_cast<float>(in[0]) * effect_angle_factor;
    return ftol_low_dword(scaled);
}

extern "C" std::uint32_t sgn_source_effect_alpha_45e5ad_port(const std::uint32_t *in) noexcept
{
    return ftol_low_dword(static_cast<double>(std::bit_cast<float>(in[0])));
}

extern "C" void sgn_source_impact_scale_41606d_port(const std::uint32_t *lifetime,
                                                    const std::uint32_t *scale,
                                                    std::uint32_t *out) noexcept
{
    const std::int32_t life = static_cast<std::int32_t>(lifetime[0]);
    const double base = (life > 15)
                            ? impact_one
                            : static_cast<double>(life) * impact_fifteenth;
    const double product = base * std::bit_cast<float>(scale[0]);
    out[0] = std::bit_cast<std::uint32_t>(static_cast<float>(product)); // FST: rounded store
    if (!(product >= impact_quarter)) // C0 set (below quarter / unordered): minimum
    {
        out[0] = 0x3e800000u; // 0.25f
        return;
    }
    const float rounded = std::bit_cast<float>(out[0]); // fresh binary32 reload
    if (!(rounded <= impact_one)) // C0|C3 clear: strictly above one: maximum
        out[0] = 0x3f800000u;     // 1.0f
}
