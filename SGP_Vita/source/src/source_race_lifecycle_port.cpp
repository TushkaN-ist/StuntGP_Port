// MASM x64 -> C port (PS Vita / ARM): source_race_lifecycle_x64.asm — the
// race lifecycle numeric leaves. Compare gates reproduce the C0/C3 edges
// (unordered follows the asm branch); the 462860 FTOLs carry the batch-2
// indefinite-low-dword semantics. xmm0 returns become plain returns.
#include <bit>
#include <cmath>
#include <cstdint>

namespace
{
constexpr double lc_half = std::bit_cast<float>(0x3f000000u);           // 0.5f
constexpr double lc_turn = std::bit_cast<float>(0x43b40000u);           // 360
constexpr double lc_damping = std::bit_cast<float>(0x3f7ae148u);        // 0.98f
constexpr double lc_four = std::bit_cast<float>(0x40800000u);           // 4
constexpr double lc_ten = std::bit_cast<float>(0x41200000u);            // 10
constexpr double lc_quarter = std::bit_cast<float>(0x3e800000u);        // 0.25f
constexpr double lc_one = std::bit_cast<float>(0x3f800000u);            // 1.0f
constexpr double lc_accel = std::bit_cast<float>(0xbc23d70au);          // -0.01f
constexpr double lc_drag = std::bit_cast<float>(0x3f733333u);           // 0.95f
constexpr double lc_percent = std::bit_cast<float>(0x3c23d70au);        // 0.01f
constexpr double lc_rolling_margin = std::bit_cast<float>(0x46ea6000u); // 30000
constexpr double trial_five_thousand = std::bit_cast<float>(0x459c4000u); // 5000
constexpr double overlay_subtract = std::bit_cast<float>(0x3d4ccccdu);  // 0.05f
constexpr double hud_hundred = std::bit_cast<float>(0x42c80000u);       // 100
constexpr double hud_sixteenth = std::bit_cast<float>(0x3d800000u);     // 0.0625f
constexpr double hud_minimum = std::bit_cast<float>(0x3dcccccdu);       // 0.1f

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

extern "C" float sgn_lifecycle_i32_float_port(std::uint32_t value) noexcept
{
    return f32(static_cast<double>(static_cast<std::int32_t>(value)));
}

extern "C" std::uint32_t sgn_lifecycle_float_low_port(const std::uint32_t *in) noexcept
{
    return ftol_low_dword(fl(*in));
}

extern "C" std::uint32_t sgn_lifecycle_rolling_port(const std::uint32_t *progress,
                                                    const std::uint32_t *length) noexcept
{
    const double lhs = fl(*progress) * fl(*length) * lc_percent; // st1
    const double rhs = fl(*progress) - lc_rolling_margin;        // st0 (FCOMPP)
    // C0 set: st0 < st1 or unordered -> rolling arm.
    return (rhs < lhs) || (rhs != rhs) ? 1u : 0u;
}

extern "C" void sgn_lifecycle_finish_speed_port(const std::uint32_t *speed,
                                                std::uint32_t *out) noexcept
{
    const float mag = f32(std::fabs(fl(*speed)));
    out[0] = bits(mag);
    out[1] = 0;
    if (mag < 33.333332061767578125)          // C0: below minimum
        out[0] = 0x42055555u;
    else if (!(mag <= 100.0))                 // strictly above maximum
        out[0] = 0x42c80000u;
}

extern "C" std::uint32_t sgn_lifecycle_settle_port(std::uint32_t *state) noexcept
{
    const bool accel_settled = !(std::fabs(fl(state[2])) < 0.25f);
    const bool vel_settled = !(std::fabs(fl(state[1])) < 0.25f);
    const bool pos_settled = !(std::fabs(fl(state[0])) < 1.0f);
    if (!accel_settled && !vel_settled && !pos_settled)
    {
        state[2] = state[1] = state[0] = 0;
        return 1;
    }
    const double accel = fl(state[0]) * lc_accel;
    state[2] = bits(f32(accel)); // FST spill; extended feeds the chain
    const double vel = (accel + fl(state[1])) * lc_drag;
    state[1] = bits(f32(vel));
    state[0] = bits(f32(vel + fl(state[0])));
    return 0;
}

extern "C" std::uint32_t sgn_lifecycle_spinner_port(std::uint32_t *spinner) noexcept
{
    std::uint32_t sound = 0, stopped = 0;
    const double angle_sum = fl(spinner[1]) * lc_half + fl(spinner[0]);
    spinner[0] = bits(f32(angle_sum)); // FST stores, compare reads extended
    if (!(angle_sum < lc_turn))        // C0 clear: wrapped past the turn
    {
        spinner[0] = bits(f32(angle_sum - lc_turn));
        sound = 46;
    }
    const double speed = fl(spinner[1]) * lc_damping;
    spinner[1] = bits(f32(speed)); // FST keeps the extended value
    if (speed < lc_four)
        spinner[1] = 0x40800000u;
    const double speed_now = fl(spinner[1]);
    if (!(speed_now > lc_four)) // C0|C3: not strictly above four
    {
        if (!(fl(spinner[0]) > lc_ten))
        {
            if (spinner[2] == 0)
            {
                spinner[2] = 1;
                sound = 50;
            }
            spinner[0] = 0;
            spinner[1] = 0;
            stopped = 0x100u;
        }
    }
    return sound | stopped;
}

extern "C" void sgn_score_factory_add_port(std::uint32_t *accum,
                                           std::uint32_t value) noexcept
{
    *accum = bits(f32(fl(*accum) + static_cast<double>(value))); // FILD zero-ext
}

extern "C" void sgn_score_factory_layout_port(std::uint32_t *owner,
                                              std::uint32_t mode) noexcept
{
    const float half_w = f32(fl(owner[0xbc / 4]) * lc_half);
    const float half_h = f32(fl(owner[0xc0 / 4]) * lc_half);
    const double width = (mode <= 2) ? fl(owner[0xbc / 4])
                                     : static_cast<double>(half_w);
    owner[0xe4 / 4] = bits(f32(width)); // FST
    owner[0xe8 / 4] = bits(half_h);     // FLD st(1) of the height chain
    owner[0xb0 / 4] = bits(f32(320.0 - width));
    owner[0xb4 / 4] = bits(f32(240.0 - static_cast<double>(half_h)));
}

extern "C" void sgn_lifecycle_results_hud_port(std::uint32_t *value,
                                               std::uint32_t *active,
                                               const std::uint32_t *phase) noexcept
{
    if (*active == 0)
        return;
    const double v = fl(*value);
    const double p = fl(*phase);
    if (v < p || v != v) // C0: below (or unordered) runs the up arm
    {
        const double rate = (hud_hundred - (p - v)) * hud_sixteenth;
        const double step = (rate < hud_minimum || rate != rate) ? hud_minimum : rate;
        const double next = step + v;
        *value = bits(f32(next)); // FST keeps the extended value
        if (next > p)             // strictly above: snap to the phase
        {
            *value = *phase;
            *active = 0;
        }
    }
    else
    {
        const double rate = (v - p) * hud_sixteenth;
        const double step = (rate < hud_minimum || rate != rate) ? hud_minimum : rate;
        const double next = v - step;
        *value = bits(f32(next));
        if (next < p || next != next) // below: snap
        {
            *value = *phase;
            *active = 0;
        }
    }
}

extern "C" void sgn_lifecycle_all_overlay_rate_port(std::uint64_t *rate,
                                                    std::uint32_t *out) noexcept
{
    double r = std::bit_cast<double>(*rate);
    if (r < lc_one) // C0: subtract the 0.05 correction
        r -= overlay_subtract;
    out[0] = bits(f32(r)); // FST float word
    *rate = std::bit_cast<std::uint64_t>(r);
}

extern "C" float sgn_trial_distance_port(std::uint32_t offset,
                                         const std::uint32_t *base) noexcept
{
    return f32(fl(*base) - static_cast<double>(offset)); // FSUBR, zero-ext FILD
}

extern "C" std::uint32_t sgn_trial_quotient_port(std::uint32_t counter,
                                                 const std::uint32_t *scale,
                                                 const std::uint32_t *span,
                                                 std::uint32_t *spill) noexcept
{
    const double q = static_cast<double>(counter) * fl(*scale) / fl(*span);
    *spill = bits(f32(q)); // FST spill; the FTOL sees the unrounded value
    return ftol_low_dword(q);
}

extern "C" std::uint32_t sgn_trial_special_offset_port(std::uint32_t descriptor,
                                                       const std::uint32_t *divisor) noexcept
{
    const double v = fl(*divisor) / static_cast<double>(descriptor); // FDIVR
    return ftol_low_dword(trial_five_thousand / v);                 // FDIVR again
}

extern "C" void sgn_trial_normalize_port(std::uint32_t *v) noexcept
{
    const double x = fl(v[0]), y = fl(v[1]), z = fl(v[2]);
    const double len2 = x * x + y * y + z * z;
    if (len2 == 0.0) // C3: exact zero clears the vector
    {
        v[0] = v[1] = v[2] = 0;
        return;
    }
    const double inv = lc_one / std::sqrt(len2);
    v[0] = bits(f32(inv * x));
    v[1] = bits(f32(inv * y));
    v[2] = bits(f32(inv * z));
}
