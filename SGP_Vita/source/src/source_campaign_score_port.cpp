// MASM x64 -> C port (PS Vita / ARM): source_campaign_score_x64.asm — the
// campaign score column layout. add/next consume a binary64 accumulator;
// bounds stores the row top with FST (float32) while the chain keeps the
// unrounded value — reproduced by rounding only the stored word.
#include <bit>
#include <cstdint>

namespace
{
constexpr double campaign_gap = std::bit_cast<float>(0x40800000u);   // 4.0f   ;46E20C
constexpr double campaign_padding = std::bit_cast<float>(0x41a00000u); // 20.0f ;46E358
constexpr double campaign_half = std::bit_cast<float>(0x3f000000u);  // 0.5f   ;46E1D8
constexpr double campaign_center = std::bit_cast<float>(0x43be0000u); // 380.0f ;46EC20
constexpr double campaign_bottom = std::bit_cast<float>(0x43c00000u); // 384.0f ;46EBC4
} // namespace

extern "C" void sgn_campaign_score_add_45a52a_port(const std::uint64_t *accumulator,
                                                   const std::uint32_t *value,
                                                   std::uint32_t *out) noexcept
{
    const double acc = std::bit_cast<double>(*accumulator);
    *out = std::bit_cast<std::uint32_t>(static_cast<float>(acc + std::bit_cast<float>(*value)));
}

extern "C" void sgn_campaign_score_bounds_45a543_port(const std::uint32_t *in,
                                                      std::uint32_t *out) noexcept
{
    const double top = static_cast<std::int32_t>(in[0]) * campaign_gap + // FILD
                       std::bit_cast<float>(in[1]);
    out[0] = std::bit_cast<std::uint32_t>(static_cast<float>(top)); // FST: stored copy rounds
    const double centre = (top + campaign_padding) * campaign_half;
    out[1] = std::bit_cast<std::uint32_t>(static_cast<float>(campaign_center - centre));
    out[2] = std::bit_cast<std::uint32_t>(static_cast<float>(centre + campaign_bottom));
}

extern "C" void sgn_campaign_score_y_45a5ad_port(const std::uint32_t *in,
                                                 std::uint32_t *out) noexcept
{
    *out = std::bit_cast<std::uint32_t>(
        static_cast<float>(campaign_center - std::bit_cast<float>(in[0]) * campaign_half));
}

extern "C" void sgn_campaign_score_next_45a5ec_port(const std::uint64_t *accumulator,
                                                    const std::uint32_t *value,
                                                    std::uint32_t *out) noexcept
{
    const double acc = std::bit_cast<double>(*accumulator);
    *out = std::bit_cast<std::uint32_t>(
        static_cast<float>(acc + std::bit_cast<float>(*value) + campaign_gap));
}
