// MASM x64 -> C port (PS Vita / ARM): source_world_lighting_x64.asm — the
// world/model lighting leaves. All products widen to double (float*float
// would round at 24 bits); compare gates keep the C0/C3 edges (pass on
// <=/C0|C3-set, reject on strictly-greater where the asm tests that way);
// the 462860 FTOLs carry the indefinite-low-dword semantics.
#include <bit>
#include <cmath>
#include <cstdint>

namespace
{
constexpr double light_one = std::bit_cast<float>(0x3f800000u);        // 1.0f
constexpr double light_radius = std::bit_cast<float>(0x43fa0000u);     // 500 ;PE46E22C
constexpr double light_far_radius = std::bit_cast<float>(0x459c4000u); // 5000 ;PE46E290
constexpr double light_scale = std::bit_cast<float>(0x437f0000u);      // 255 ;PE46E1E4
constexpr double light_half_scale = std::bit_cast<float>(0x443f4000u); // 765 ;PE46E6F4
constexpr double light_half = std::bit_cast<float>(0x3f000000u);       // 0.5f ;PE46E1D8
constexpr double light_intensity = std::bit_cast<float>(0x4a7f0000u);  // 4177920 ;PE46E6F0
constexpr double fade_delta = std::bit_cast<float>(0x3e4ccccdu);       // 0.2f
constexpr double fade_current_down = std::bit_cast<float>(0xbd4ccccdu); // -0.05f
constexpr double fade_current_threshold = std::bit_cast<float>(0x40400000u); // 3
constexpr double fade_blend_up = std::bit_cast<float>(0x3bf5c28fu);    // 0.006f
constexpr double fade_blend_down = std::bit_cast<float>(0x3d4ccccdu);  // 0.05f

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

extern "C" std::uint32_t sgn_source_light_visibility_42d9e7_port(
    std::uint32_t *light, const void *const *bundle) noexcept
{
    const auto *camera = static_cast<const std::uint32_t *>(bundle[0]);
    light[8] = bits(f32(fl(light[4]) - fl(camera[0])));  // +10h
    light[9] = bits(f32(fl(light[5]) - fl(camera[1])));  // +14h
    light[10] = bits(f32(fl(light[6]) - fl(camera[2]))); // +18h
    const auto dot = [&](const std::uint32_t *forward) noexcept {
        return fl(light[10]) * fl(forward[2]) + fl(light[9]) * fl(forward[1]) +
               fl(light[8]) * fl(forward[0]);
    };
    if (light[1] != 0) // point light
    {
        std::uint32_t visible = 0;
        // C0 set (strength < 1, or unordered) loads the constant 1.0;
        // C0 clear (strength >= 1) keeps the field strength.
        const double strength = (fl(light[2]) < light_one) ? light_one : fl(light[2]);
        const float radius_word = f32(strength * light_radius);
        const auto *forward = static_cast<const std::uint32_t *>(bundle[1]);
        const auto *far_owner = static_cast<const std::uint32_t *>(bundle[3]);
        const auto *planes = static_cast<const std::uint32_t *>(bundle[2]);
        if (dot(forward) > fl(*far_owner)) // reject only above far
            goto point_done;
        for (unsigned p = 0; p < 4; ++p)
            if (dot(planes + p * 4) > radius_word) // reject only above radius
                goto point_done;
        visible = 1;
    point_done:
        // The point path RETURNS its visible flag (the directional path
        // returns 1); +0x84 publishes only at quality 3.
        light[0x84 / 4] = (light[0x50 / 4] == 3) ? visible : 0;
        return visible;
    }
    if (light[0x50 / 4] != 3)
    {
        light[0x84 / 4] = 0;
        return 1;
    }
    {
        const auto *forward = static_cast<const std::uint32_t *>(bundle[1]);
        const auto *far_owner = static_cast<const std::uint32_t *>(bundle[3]);
        const auto *near_owner = static_cast<const std::uint32_t *>(bundle[4]);
        const auto *planes = static_cast<const std::uint32_t *>(bundle[2]);
        // Directional gates: forward-dot <= far(bundle[3]), then >= near
        // (bundle[4]; reject when below), then EVERY plane dot <= 5000.
        if (dot(forward) <= fl(*far_owner) && dot(forward) >= fl(*near_owner))
        {
            bool all_within = true;
            for (unsigned p = 0; p < 4; ++p)
                all_within = all_within && dot(planes + p * 4) <= light_far_radius;
            if (all_within)
            {
                light[0x84 / 4] = 1;
                return 1;
            }
        }
        light[0x84 / 4] = 0;
    }
    return 1;
}

extern "C" void sgn_source_light_rotation_44fb00_port(const std::uint32_t *samples,
                                                      std::uint32_t *out) noexcept
{
    // Six pinned samples in FLD order: cx, cy, cz, sx, sy, sz.
    const double cx = fl(samples[0]), cy = fl(samples[1]), cz = fl(samples[2]);
    const double sx = fl(samples[3]), sy = fl(samples[4]), sz = fl(samples[5]);
    out[3] = 0;
    out[7] = 0;
    out[11] = 0;
    out[12] = 0;
    out[13] = 0;
    out[14] = 0;
    out[0] = bits(f32(cz * cy));
    out[1] = bits(f32(sz * cy));
    out[2] = bits(f32(-sy));
    out[4] = bits(f32(sy * sx * cz - sz * cx));   // m10
    out[5] = bits(f32(sy * sx * sz + cz * cx));   // m11
    out[6] = bits(f32(sx * cy));                  // m12
    out[8] = bits(f32(cz * sy * cx + sz * sx));   // m20
    out[9] = bits(f32(sz * sy * cx - cz * sx));   // m21
    out[15] = 0x3f800000u;
    out[10] = bits(f32(cy * cx));
}

extern "C" void sgn_source_light_rotate_44eb8f_port(std::uint32_t *direction,
                                                    const std::uint32_t *m) noexcept
{
    const double x = fl(direction[0]), y = fl(direction[1]), z = fl(direction[2]);
    direction[0] = bits(f32(fl(m[8]) * z + fl(m[4]) * y + fl(m[0]) * x));
    direction[1] = bits(f32(fl(m[9]) * z + fl(m[5]) * y + fl(m[1]) * x));
    direction[2] = bits(f32(fl(m[10]) * z + fl(m[6]) * y + fl(m[2]) * x));
}

extern "C" void sgn_source_model_light_basis_44efd0_port(std::uint32_t *destination,
                                                         const std::uint32_t *outer,
                                                         const std::uint32_t *part) noexcept
{
    destination[0] = bits(f32(fl(part[8]) * fl(outer[2]) + fl(outer[1]) * fl(part[4]) +
                              fl(part[0]) * fl(outer[0])));
    destination[1] = bits(f32(fl(outer[1]) * fl(part[5]) + fl(part[1]) * fl(outer[0]) +
                              fl(outer[2]) * fl(part[9])));
    destination[2] = bits(f32(fl(outer[1]) * fl(part[6]) + fl(part[2]) * fl(outer[0]) +
                              fl(outer[2]) * fl(part[10])));
    destination[4] = bits(f32(fl(part[8]) * fl(outer[6]) + fl(outer[5]) * fl(part[4]) +
                              fl(part[0]) * fl(outer[4])));
    destination[5] = bits(f32(fl(outer[5]) * fl(part[5]) + fl(part[1]) * fl(outer[4]) +
                              fl(outer[6]) * fl(part[9])));
    destination[6] = bits(f32(fl(outer[5]) * fl(part[6]) + fl(part[2]) * fl(outer[4]) +
                              fl(outer[6]) * fl(part[10])));
    destination[8] = bits(f32(fl(part[8]) * fl(outer[10]) + fl(outer[9]) * fl(part[4]) +
                              fl(part[0]) * fl(outer[8])));
    destination[9] = bits(f32(fl(outer[9]) * fl(part[5]) + fl(part[1]) * fl(outer[8]) +
                              fl(outer[10]) * fl(part[9])));
    destination[10] = bits(f32(fl(outer[9]) * fl(part[6]) + fl(part[2]) * fl(outer[8]) +
                               fl(outer[10]) * fl(part[10])));
}

extern "C" void sgn_source_model_light_camera_42b406_port(const std::uint32_t *color,
                                                          std::uint32_t *out) noexcept
{
    for (unsigned i = 0; i < 3; ++i)
        out[i] = bits(f32(fl(color[i]) * light_scale));
}

extern "C" void sgn_source_model_light_position_42b462_port(const std::uint32_t *part,
                                                            const std::uint32_t *outer,
                                                            std::uint32_t *out,
                                                            std::uint32_t *offset) noexcept
{
    for (unsigned i = 0; i < 3; ++i)
        out[i] = bits(f32(fl(part[i]) + fl(outer[i])));
    *offset = 0;
}

extern "C" void sgn_source_model_light_record_42b499_port(
    std::uint32_t *light, std::uint32_t *prepared, const std::uint32_t *rotation,
    const std::uint32_t *camera_position, std::uint32_t *offset) noexcept
{
    const double r0 = fl(light[0x30 / 4]) * light_scale;
    const double r1 = fl(light[0x34 / 4]) * light_scale;
    const double r2 = fl(light[0x38 / 4]) * light_scale;
    prepared[0] = bits(f32(r0 * fl(rotation[0]) + r2 * fl(rotation[8]) +
                           r1 * fl(rotation[4])));
    prepared[1] = bits(f32(r0 * fl(rotation[1]) + r2 * fl(rotation[9]) +
                           r1 * fl(rotation[5])));
    prepared[2] = bits(f32(r0 * fl(rotation[2]) + r2 * fl(rotation[10]) +
                           r1 * fl(rotation[6])));
    *offset += 0x24;
    light[0x20 / 4] = bits(f32(fl(light[4]) - fl(camera_position[3])));
    light[0x24 / 4] = bits(f32(fl(light[5]) - fl(camera_position[4])));
    light[0x28 / 4] = bits(f32(fl(light[6]) - fl(camera_position[5])));
    // X keeps its extended sum; Y/Z round to words before the 765 scale.
    const double hx = (fl(camera_position[0]) + fl(prepared[0])) * light_half_scale;
    const float hy = f32(f32(fl(camera_position[1]) + fl(prepared[1])) * light_half_scale);
    const float hz = f32(f32(fl(camera_position[2]) + fl(prepared[2])) * light_half_scale);
    prepared[4] = bits(f32(hx * light_half));
    prepared[5] = bits(f32(hy * light_half));
    prepared[6] = bits(f32(hz * light_half));
}

extern "C" std::uint32_t sgn_source_model_light_dot_port(const std::uint32_t *prepared,
                                                         const std::uint32_t *normal,
                                                         std::uint32_t order) noexcept
{
    const double dx = (order != 0) ? fl(normal[0]) * fl(prepared[0])
                                   : fl(prepared[0]) * fl(normal[0]);
    return bits(f32(fl(prepared[2]) * fl(normal[2]) + fl(prepared[1]) * fl(normal[1]) +
                    dx));
}

extern "C" std::uint32_t sgn_source_model_light_ftol_port(std::uint32_t value) noexcept
{
    return ftol_low_dword(fl(value));
}

extern "C" std::uint32_t sgn_source_model_light_point_port(const std::uint32_t *light,
                                                           const std::uint32_t *vertex) noexcept
{
    const double dx = fl(light[8]) - fl(vertex[0]);
    const double dy = fl(light[9]) - fl(vertex[1]);
    const double dz = fl(light[10]) - fl(vertex[2]);
    const double atten = fl(light[2]) * light_intensity;
    const double dist2 = dz * dz + dy * dy + dx * dx;
    return ftol_low_dword(atten / dist2); // FDIVP: atten numerator over |rel|^2
}

extern "C" std::uint32_t sgn_source_light_fade_42d88f_port(std::uint32_t *fields,
                                                           std::uint32_t forced) noexcept
{
    if (forced != 0)
    {
        fields[1] = 0x3f800000u;
        fields[0] = 0x3f800000u;
        return 0x3f800000u;
    }
    const double diff = fl(fields[0]) - fl(fields[1]);
    // JNZ skips when |diff| <= delta (C0|C3 set); the update arm runs when
    // |diff| > 0.2, choosing -0.05 for diff <= 0 and +0.5 above.
    if (std::fabs(diff) > fade_delta)
    {
        const double rate = (diff <= 0.0) ? fade_current_down : light_half;
        fields[1] = bits(f32(fl(fields[1]) + rate));
    }
    // Blend arms adjust the FADE FIELD itself: gamma <= 3 subtracts 0.05
    // (clamped at 0); gamma > 3 adds 0.006 (clamped at 1). The FST stores the
    // word; the clamp compares the unrounded value.
    const double gamma = fl(fields[1]);
    if (gamma <= fade_current_threshold)
    {
        const double next = fl(fields[2]) - fade_blend_down;
        fields[2] = bits(f32(next));
        if (next < 0.0)
            fields[2] = 0;
    }
    else
    {
        const double next = fl(fields[2]) + fade_blend_up;
        fields[2] = bits(f32(next));
        if (next > light_one)
            fields[2] = 0x3f800000u;
    }
    return bits(f32(fl(fields[1]) - fl(fields[2])));
}
