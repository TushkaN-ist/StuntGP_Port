// MASM x64 -> C port (PS Vita / ARM): source_impact_particle_update_x64.asm.
// The jitter RNG is the MSVC LCG (state*0x343FD + 0x269EC3, 32-bit wrap;
// sar 16, &0x7FFF, -0x3FFF) — pure integer math, ported bit-exact. The
// project leaf keeps its rounding split: the X row multiplies the EXTENDED
// depth, the clip/inverse words are the ROUNDED float32 stores.
#include <bit>
#include <cmath>
#include <cstdint>

namespace
{
constexpr double impact_one = std::bit_cast<float>(0x3f800000u);   // 1.0f ;PE46E264
constexpr double impact_two = std::bit_cast<float>(0x40000000u);   // 2.0f ;PE46E200
constexpr double impact_three = std::bit_cast<float>(0x40400000u); // 3.0f
constexpr double impact_gravity_limit = std::bit_cast<float>(0x46d9038eu); // 27777.777f ;PE46E204
constexpr double impact_random_scale = std::bit_cast<float>(0x38000100u);  // 3.0518509e-5 ;PE46E714
constexpr double impact_depth_scale = std::bit_cast<float>(0x42000000u);   // 32.0f ;PE46E5FC

float f32(double v) noexcept { return static_cast<float>(v); }
std::uint32_t bits(float v) noexcept { return std::bit_cast<std::uint32_t>(v); }

double next_random(std::uint32_t *state, double amplitude) noexcept
{
    std::uint32_t v = *state;
    v = v * 0x343fdu + 0x269ec3u;
    *state = v;
    const std::int32_t folded =
        (static_cast<std::int32_t>(v) >> 16 & 0x7fff) - 0x3fff;
    return static_cast<double>(folded) * amplitude * impact_random_scale;
}
} // namespace

extern "C" void sgn_source_impact_move_415f5a_port(std::uint32_t *position,
                                                   const std::uint32_t *velocity) noexcept
{
    for (unsigned i = 0; i < 3; ++i)
        position[i] = bits(f32(static_cast<double>(std::bit_cast<float>(velocity[i])) +
                               static_cast<double>(std::bit_cast<float>(position[i]))));
}

extern "C" void sgn_source_impact_gravity_401d70_port(std::uint32_t *velocity,
                                                      const std::uint32_t *gravity) noexcept
{
    const double vx = std::bit_cast<float>(velocity[0]), vy = std::bit_cast<float>(velocity[1]),
                 vz = std::bit_cast<float>(velocity[2]);
    const double speed2 = (vx * vx + vy * vy) + vz * vz;
    if (speed2 > impact_gravity_limit) // C0|C3 clear: strictly above -> done
        return;                        // (unordered/NaN keeps applying, like the asm)
    const float gx_word = f32(std::bit_cast<float>(gravity[1]) * impact_one); // rounded spills
    const float gy_word = f32(std::bit_cast<float>(gravity[2]) * impact_one);
    const double gx_ext = std::bit_cast<float>(gravity[0]) * impact_one; // extended, X lane
    velocity[0] = bits(f32(gx_ext + vx));
    velocity[1] = bits(f32(gx_word + vy));
    velocity[2] = bits(f32(gy_word + vz));
}

extern "C" void sgn_source_impact_decay_415f82_port(std::uint32_t *velocity,
                                                    const std::uint32_t *decay) noexcept
{
    const double d = std::bit_cast<float>(*decay);
    for (unsigned i = 0; i < 3; ++i)
        velocity[i] = bits(f32(d * std::bit_cast<float>(velocity[i])));
}

extern "C" void sgn_source_impact_jitter_415fa5_port(std::uint32_t *particle,
                                                     std::uint32_t *rng) noexcept
{
    const double amplitude = std::bit_cast<float>(particle[0x438 / 4]);
    const double r0 = next_random(rng, impact_three);
    particle[0x18 / 4] = bits(f32(r0 * amplitude + std::bit_cast<float>(particle[0x18 / 4])));
    const double r1 = next_random(rng, impact_two);
    particle[0x1c / 4] = bits(f32(std::fabs(r1) * amplitude +
                                  std::bit_cast<float>(particle[0x1c / 4])));
    const double r2 = next_random(rng, impact_three);
    particle[0x20 / 4] = bits(f32(r2 * amplitude + std::bit_cast<float>(particle[0x20 / 4])));
}

extern "C" void sgn_source_impact_length_415ebd_port(const std::uint32_t *motion,
                                                     const std::uint32_t *velocity_w,
                                                     std::uint32_t *payload,
                                                     std::uint32_t *travel) noexcept
{
    const double z = std::bit_cast<float>(motion[2]), y = std::bit_cast<float>(motion[1]),
                 x = std::bit_cast<float>(motion[0]);
    payload[0] = velocity_w[0]; // dword copy before the additions
    *travel = bits(f32(std::sqrt(z * z + y * y + x * x)));
}

extern "C" void sgn_source_impact_reflect_421c30_port(std::uint32_t *motion,
                                                      const std::uint32_t *normal) noexcept
{
    const double nx = std::bit_cast<float>(normal[0]), ny = std::bit_cast<float>(normal[1]),
                 nz = std::bit_cast<float>(normal[2]);
    const double vx = std::bit_cast<float>(motion[0]), vy = std::bit_cast<float>(motion[1]),
                 vz = std::bit_cast<float>(motion[2]);
    const double dot = nz * vz + ny * vy + nx * vx;
    const double restitution_scale = impact_two; // 2-(1-1) with restitution 1
    const double two_dot = dot * restitution_scale;
    const float px = f32(nx * two_dot);  // rounded spills
    const float py = f32(ny * two_dot);
    const double pz = two_dot * nz;      // extended
    motion[0] = bits(f32(vx - px));
    motion[1] = bits(f32(vy - py));
    motion[2] = bits(f32(vz - pz));
}

extern "C" std::uint32_t sgn_source_impact_project_41e410_port(const std::uint32_t *position,
                                                               std::uint32_t *out,
                                                               const void *const *bundle) noexcept
{
    const auto *view = static_cast<const std::uint32_t *>(bundle[0]);
    const auto *projection = static_cast<const std::uint32_t *>(bundle[1]);
    const auto *viewport = static_cast<const std::uint32_t *>(bundle[2]);
    const auto *near_owner = static_cast<const std::uint32_t *>(bundle[3]);
    const double x = std::bit_cast<float>(position[0]), y = std::bit_cast<float>(position[1]),
                 z = std::bit_cast<float>(position[2]);
    // World-view rows (4-float stride): cy spills, cz stays extended.
    const double cx = y * std::bit_cast<float>(view[4]) +
                      z * std::bit_cast<float>(view[8]) +
                      x * std::bit_cast<float>(view[0]) +
                      std::bit_cast<float>(view[12]);
    const double cy = f32(y * std::bit_cast<float>(view[5]) +
                          z * std::bit_cast<float>(view[9]) +
                          x * std::bit_cast<float>(view[1]) +
                          std::bit_cast<float>(view[13])); // rounded word, double-held
    const double cz = y * std::bit_cast<float>(view[6]) +
                      z * std::bit_cast<float>(view[10]) +
                      x * std::bit_cast<float>(view[2]) +
                      std::bit_cast<float>(view[14]);
    if (!(cz >= std::bit_cast<float>(*near_owner))) // C0 set: behind near -> reject
        return 0;
    // After the FCOMP gate pops the depth, the EXTENDED world-view X row sits
    // on top of the stack and feeds the projection multiply.
    const double projected = cx * std::bit_cast<float>(projection[0]);
    // The rounded clip/inverse words are held as double so the products below
    // stay double (float*float would round early — the batch-10 lesson).
    const double clip_y = f32(std::bit_cast<float>(projection[5]) * cy);
    const double inv = f32(impact_one /
                           (static_cast<double>(f32(cz)) + impact_one));
    const double screen_x = projected * (std::bit_cast<float>(viewport[6]) * inv) +
                            std::bit_cast<float>(viewport[4]);
    const float screen_y = f32((std::bit_cast<float>(viewport[7]) * inv) * clip_y +
                               std::bit_cast<float>(viewport[5]));
    out[0] = bits(f32(screen_x));
    out[1] = bits(screen_y);
    out[2] = bits(f32(inv * impact_depth_scale));
    return 1;
}
