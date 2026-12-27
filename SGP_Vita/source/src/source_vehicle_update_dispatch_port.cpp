// MASM x64 -> C port (PS Vita / ARM): source_vehicle_update_dispatch_x64.asm
// — clutch ramp, wheel-speed relaxation, the 4-pass auxiliary integrator,
// the abs compare, ambience ftol and the pose template.
#include <bit>
#include <cmath>
#include <cstdint>

namespace
{
constexpr double dispatch_zero = std::bit_cast<float>(0x00000000u);        // 0.0f
constexpr double dispatch_half = std::bit_cast<float>(0x3f000000u);        // 0.5f ;PE46E1D8
constexpr double dispatch_sixty = std::bit_cast<float>(0x42700000u);       // 60.0f ;PE46E1E0
constexpr double dispatch_one = std::bit_cast<float>(0x3f800000u);         // 1.0f ;PE46E264
constexpr double dispatch_aux_force = std::bit_cast<float>(0x3d088889u);   // 0.033333335f ;PE46E538
constexpr double dispatch_aux_decay = std::bit_cast<float>(0x3f666666u);   // 0.9f ;PE46E2E4
constexpr double dispatch_height = std::bit_cast<float>(0x428c0000u);      // 70.0f ;PE46E53C
constexpr double dispatch_ambience = std::bit_cast<float>(0x44000000u);    // 512.0f ;PE46E5AC

float f32(double v) noexcept { return static_cast<float>(v); }
std::uint32_t bits(float v) noexcept { return std::bit_cast<std::uint32_t>(v); }

std::uint32_t ftol_low_dword(double x) noexcept
{
    if (x != x) return 0;
    if (x >= 9223372036854775808.0 || x < -9223372036854775808.0) return 0;
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(x));
}

std::uint32_t compare_ah(double a, double b) noexcept
{
    if (a != a || b != b) return 0x45u;
    if (a < b) return 0x01u;
    if (a == b) return 0x40u;
    return 0x00u;
}
} // namespace

extern "C" void sgn_source_vehicle_clutch_40e470_port(const std::uint32_t *shift_time,
                                                      std::uint32_t *clutch,
                                                      std::uint32_t *throttle) noexcept
{
    if (std::bit_cast<float>(*clutch) >= dispatch_one) // C0 clear: done
        return;
    const double ramp = dispatch_one / (std::bit_cast<float>(*shift_time) * dispatch_sixty);
    const double sum = ramp + std::bit_cast<float>(*clutch);
    *clutch = bits(f32(sum)); // FST keeps the extended value for the compare
    if (!(sum < dispatch_one))
        *clutch = 0x3f800000u; // clamp to 1.0f when not below
    if (std::bit_cast<float>(*clutch) < dispatch_half) // C0 set: below half
    {
        if (!(std::bit_cast<float>(*throttle) <= dispatch_zero)) // strictly > 0
            *throttle = 0;
    }
}

extern "C" void sgn_source_vehicle_wheel_speed_406270_port(const std::uint32_t *speed,
                                                           std::uint64_t *wheels) noexcept
{
    const double base = std::bit_cast<float>(*speed); // stays extended
    for (unsigned i = 0; i < 4; ++i)
    {
        const auto wheel = reinterpret_cast<std::uint32_t *>(static_cast<std::uintptr_t>(wheels[i]));
        const double w = std::bit_cast<float>(*wheel);
        *wheel = bits(f32(w + (base - w) * dispatch_half));
    }
}

extern "C" void sgn_source_vehicle_auxiliary_413330_port(std::uint32_t *displacement,
                                                         std::uint32_t *velocity) noexcept
{
    for (unsigned pass = 0; pass < 4; ++pass)
    {
        // All three force lanes multiply by aux_force; X stays extended
        // (the raw displacement is loaded once and multiplied in place).
        const double fx = std::bit_cast<float>(displacement[0]) * dispatch_aux_force;
        const float fy = f32(std::bit_cast<float>(displacement[1]) * dispatch_aux_force);
        const float fz = f32(std::bit_cast<float>(displacement[2]) * dispatch_aux_force);
        velocity[0] = bits(f32(std::bit_cast<float>(velocity[0]) - fx));
        velocity[1] = bits(f32(std::bit_cast<float>(velocity[1]) - fy));
        velocity[2] = bits(f32(std::bit_cast<float>(velocity[2]) - fz));
        displacement[0] = bits(f32(std::bit_cast<float>(velocity[0]) +
                                   std::bit_cast<float>(displacement[0])));
        displacement[1] = bits(f32(std::bit_cast<float>(velocity[1]) +
                                   std::bit_cast<float>(displacement[1])));
        displacement[2] = bits(f32(std::bit_cast<float>(velocity[2]) +
                                   std::bit_cast<float>(displacement[2])));
        velocity[0] = bits(f32(std::bit_cast<float>(velocity[0]) * dispatch_aux_decay));
        velocity[1] = bits(f32(std::bit_cast<float>(velocity[1]) * dispatch_aux_decay));
        velocity[2] = bits(f32(std::bit_cast<float>(velocity[2]) * dispatch_aux_decay));
    }
}

extern "C" std::uint32_t sgn_source_vehicle_abs_compare_port(std::uint32_t float_bits,
                                                             std::uint64_t double_bits) noexcept
{
    return compare_ah(std::fabs(std::bit_cast<float>(float_bits)),
                      std::bit_cast<double>(double_bits));
}

extern "C" std::uint32_t sgn_source_vehicle_ambience_418150_port(const std::uint32_t *value) noexcept
{
    return ftol_low_dword(std::bit_cast<float>(*value) * dispatch_ambience);
}

// pose: 20 dwords; owners: position, up, basis_z, basis_y_w, origin_y_offset.
extern "C" void sgn_source_vehicle_pose_4181f5_port(std::uint32_t *pose,
                                                    const void *const *owners) noexcept
{
    const auto *position = static_cast<const std::uint32_t *>(owners[0]);
    const auto *up = static_cast<const std::uint32_t *>(owners[1]);
    const auto *basis_z = static_cast<const std::uint32_t *>(owners[2]);
    const auto *basis_y_w = static_cast<const std::uint32_t *>(owners[3]);
    const auto *y_offset = static_cast<const std::uint32_t *>(owners[4]);
    const double h = dispatch_height - std::bit_cast<float>(*y_offset);
    pose[0] = position[0];
    pose[1] = position[1];
    pose[2] = position[2];
    pose[3] = position[3];
    const float hup0 = f32(h * std::bit_cast<float>(up[0])); // rounded spills
    const float hup1 = f32(h * std::bit_cast<float>(up[1]));
    const double hup2 = h * std::bit_cast<float>(up[2]); // extended
    pose[0] = bits(f32(std::bit_cast<float>(pose[0]) - hup0));
    pose[1] = bits(f32(std::bit_cast<float>(pose[1]) - hup1));
    pose[2] = bits(f32(std::bit_cast<float>(pose[2]) - hup2));
    pose[12] = up[0];
    pose[13] = up[1];
    pose[14] = up[2];
    pose[15] = *basis_y_w;
    pose[8] = bits(f32(std::bit_cast<float>(basis_z[0]) + std::bit_cast<float>(pose[0])));
    pose[9] = bits(f32(std::bit_cast<float>(basis_z[1]) + std::bit_cast<float>(pose[1])));
    pose[10] = bits(f32(std::bit_cast<float>(basis_z[2]) + std::bit_cast<float>(pose[2])));
    pose[11] = basis_z[3];
}
