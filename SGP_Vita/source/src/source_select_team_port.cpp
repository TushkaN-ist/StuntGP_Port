// MASM x64 -> C port (PS Vita / ARM): source_select_team_x64.asm — three
// select-team screen position leaves. Each is a one-store x87 chain; the
// operands (float32 by 1.0/280.0) load exactly into double and every product
// fits, so the double chain equals the 80-bit chain and the single final
// float rounding is byte-identical.
#include <bit>
#include <cstdint>

namespace
{
constexpr double team_one = std::bit_cast<float>(0x3f800000u);     // 1.0f   ;46E264
constexpr double team_spacing = std::bit_cast<float>(0x438c0000u); // 280.0f ;46EC3C
constexpr double team_center = std::bit_cast<float>(0x43a00000u);  // 320.0f ;46E1D4
} // namespace

extern "C" void sgn_select_team_index_45b831_port(const std::uint32_t *in,
                                                  std::uint32_t *out) noexcept
{
    const double index = static_cast<std::int32_t>(in[0]); // FILD
    *out = std::bit_cast<std::uint32_t>(static_cast<float>(index - team_one));
}

extern "C" void sgn_select_team_strip_45ba34_port(const std::uint32_t *in,
                                                  std::uint32_t *out) noexcept
{
    const double f = std::bit_cast<float>(in[0]);
    *out = std::bit_cast<std::uint32_t>(static_cast<float>(team_center - f * team_spacing));
}

extern "C" void sgn_select_team_next_45ba89_port(const std::uint32_t *in,
                                                 std::uint32_t *out) noexcept
{
    const double f = std::bit_cast<float>(in[0]);
    *out = std::bit_cast<std::uint32_t>(static_cast<float>(f + team_spacing));
}
