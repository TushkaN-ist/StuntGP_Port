// MASM x64 -> C port (PS Vita / ARM): source_vehicle_draw_presentation_x64.asm
// — the vehicle draw-presentation leaves (13 exports). All chains widen to
// double with the asm's spill pattern (which words round at FST/FSTP, which
// stay extended); compare gates use the C0/C3 unordered-inclusive forms.
//
// glow's return packs the captured control words (oldCW<<16)|truncCW; the
// callers run at the CRT ambient 0x027f, trunc = 0x027f|0x0c00 = 0x0e7f.
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace
{
constexpr double k_zero = 0.0;
constexpr double k_one = std::bit_cast<float>(0x3f800000u);
constexpr double k_65_33 = std::bit_cast<float>(0x42855555u);
constexpr double k_speed_gain = std::bit_cast<float>(0x3cc49ba6u);
constexpr double k_inv255 = std::bit_cast<float>(0x3b808081u);
constexpr double k_dist_scale = std::bit_cast<float>(0x332bcc77u);
constexpr double k_70 = std::bit_cast<float>(0x428c0000u);
constexpr double k_glow_scale = std::bit_cast<float>(0x3983126fu);
constexpr double k_0p1 = std::bit_cast<float>(0x3dcccccdu);
constexpr double k_0p01 = std::bit_cast<float>(0x3c23d70au);
constexpr double k_glow_alpha = std::bit_cast<float>(0x43400000u);
constexpr double k_angle_factor = std::bit_cast<float>(0x41b60b61u); // 22.755556

float f32(double v) noexcept { return static_cast<float>(v); }
double rnd53(double v) noexcept { return v; } // CRT ambient PC=53 for x87
std::uint32_t bits(float v) noexcept { return std::bit_cast<std::uint32_t>(v); }
double fl(std::uint32_t w) noexcept { return std::bit_cast<float>(w); }

std::int64_t trunc64(double x) noexcept
{
    if (x != x || x >= 9223372036854775808.0 || x < -9223372036854775808.0)
        return static_cast<std::int64_t>(0x8000000000000000ull); // indefinite
    return static_cast<std::int64_t>(x);
}
} // namespace

extern "C" void sgn_vdp_normalize_44ed40_port(std::uint32_t *v) noexcept
{
    const double x = fl(v[0]), y = fl(v[1]), z = fl(v[2]);
    const double len2 = x * x + y * y + z * z;
    if (!(len2 > k_zero || len2 < k_zero)) // C3: equal or unordered
    {
        v[0] = v[1] = v[2] = 0;
        return;
    }
    const double len = std::sqrt(len2);
    const double inv = k_one / len; // FDIVR, extended
    v[0] = bits(f32(inv * x));
    v[1] = bits(f32(inv * y));
    v[2] = bits(f32(inv * z));
}

extern "C" void sgn_vdp_steering_44f800_port(std::uint32_t *out, std::uint32_t angle,
                                              const std::uint32_t *table) noexcept
{
    const std::int64_t folded = trunc64(fl(angle) * k_angle_factor);
    const std::uint32_t idx = static_cast<std::uint32_t>(folded) & 0x1fffu;
    const std::uint32_t hi_word = table[2048 + idx]; // [r8+rax*4+8192 bytes]
    const std::uint32_t lo_word = table[idx];        // [r8+rax*4]
    const std::uint32_t neg_lo = bits(f32(-fl(lo_word)));
    out[0] = hi_word;
    out[1] = 0;
    out[2] = neg_lo;
    out[3] = 0;
    out[4] = 0;
    out[5] = 0x3f800000u;
    out[6] = 0;
    out[7] = 0;
    out[8] = lo_word;
    out[9] = 0;
    out[10] = hi_word;
    out[11] = 0;
    out[12] = 0;
    out[13] = 0;
    out[14] = 0;
    out[15] = 0x3f800000u;
}

extern "C" void sgn_vdp_multiply_44efd0_port(std::uint32_t *dst,
                                               const std::uint32_t *rot,
                                               const std::uint32_t *st) noexcept
{
    for (unsigned i = 0; i < 3; ++i, dst += 4, rot += 4)
    {
        dst[0] = bits(f32(fl(st[8]) * fl(rot[2]) + fl(rot[1]) * fl(st[4]) +
                           fl(st[0]) * fl(rot[0])));
        dst[1] = bits(f32(fl(rot[1]) * fl(st[5]) + fl(st[1]) * fl(rot[0]) +
                           fl(rot[2]) * fl(st[9])));
        dst[2] = bits(f32(fl(rot[1]) * fl(st[6]) + fl(st[2]) * fl(rot[0]) +
                           fl(rot[2]) * fl(st[10])));
    }
}

extern "C" void sgn_vdp_cross_413b60_port(std::uint32_t *out,
                                            const std::uint32_t *s) noexcept
{
    const float c0 = f32(fl(s[1]) * fl(s[6]) - fl(s[2]) * fl(s[5]));
    const float c1 = f32(fl(s[2]) * fl(s[4]) - fl(s[6]) * fl(s[0]));
    const float c2 = f32(fl(s[5]) * fl(s[0]) - fl(s[1]) * fl(s[4]));
    out[0] = bits(c0);
    out[1] = bits(c1);
    out[2] = bits(c2);
    // The second triple reads the ROUNDED out words back.
    out[4] = bits(f32(c1 * fl(s[2]) - c2 * fl(s[1])));
    out[5] = bits(f32(c2 * fl(s[0]) - c0 * fl(s[2])));
    out[6] = bits(f32(c0 * fl(s[1]) - c1 * fl(s[0])));
}

extern "C" void sgn_vdp_segment_start_port(std::uint32_t *out,
                                            const void *const *bundle) noexcept
{
    const auto *v = static_cast<const std::uint32_t *>(bundle[0]);
    const auto *m = static_cast<const std::uint32_t *>(bundle[1]);
    const auto *o = static_cast<const std::uint32_t *>(bundle[2]);
    const double row0 = fl(m[8]) * fl(v[2]) + fl(m[4]) * fl(v[1]) +
                        fl(m[0]) * fl(v[0]); // stays extended
    out[1] = bits(f32(fl(m[9]) * fl(v[2]) + fl(m[5]) * fl(v[1]) +
                       fl(m[1]) * fl(v[0])));
    out[2] = bits(f32(fl(m[10]) * fl(v[2]) + fl(m[6]) * fl(v[1]) +
                       fl(m[2]) * fl(v[0])));
    out[0] = bits(f32(row0));
    out[1] = bits(f32(fl(out[1]) + fl(o[0]))); // rounded reload + add
}

extern "C" void sgn_vdp_segment_step_port(std::uint32_t *io,
                                           const void *const *bundle) noexcept
{
    const auto *v = static_cast<const std::uint32_t *>(bundle[0]);
    const auto *m = static_cast<const std::uint32_t *>(bundle[1]);
    const auto *scale = static_cast<const std::uint32_t *>(bundle[2]);
    io[4] = bits(f32(fl(m[8]) * fl(v[2]) + fl(m[4]) * fl(v[1]) + fl(m[0]) * fl(v[0])));
    io[5] = bits(f32(fl(m[9]) * fl(v[2]) + fl(m[5]) * fl(v[1]) + fl(m[1]) * fl(v[0])));
    io[6] = bits(f32(fl(m[10]) * fl(v[2]) + fl(m[6]) * fl(v[1]) + fl(m[2]) * fl(v[0])));
    const double p0 = fl(scale[0]) * fl(io[4]);        // extended into [rcx]
    io[9] = bits(f32(fl(scale[0]) * fl(io[5])));      // rounded words
    io[10] = bits(f32(fl(scale[0]) * fl(io[6])));
    io[7] = v[3];
    io[0] = bits(f32(fl(io[0]) + p0));
    io[1] = bits(f32(fl(io[1]) + fl(io[9])));
    io[2] = bits(f32(fl(io[2]) + fl(io[10])));
}

extern "C" void sgn_vdp_segment_world_port(std::uint32_t *out,
                                           const void *const *bundle) noexcept
{
    // X stays in the x87 accumulator; Y and Z are stored after each addition.
    const auto *f = static_cast<const std::uint32_t *>(bundle[0]);
    const auto *g = static_cast<const std::uint32_t *>(bundle[1]);
    const auto *h = static_cast<const std::uint32_t *>(bundle[2]);
    const auto *kk = static_cast<const std::uint32_t *>(bundle[3]);
    const auto *pivot = static_cast<const std::uint32_t *>(bundle[4]);
    const double fx_neg = -fl(f[0]); // extended -f.x
    const float w1 = f32(rnd53(fx_neg * fl(g[1])));  // [rsp+48]
    const float w2 = f32(rnd53(fx_neg * fl(g[2]))); // [rsp+52]: -f0*g2 (line 9 multiplies the RETAINED -f0)
    const double s = rnd53(k_70 - fl(f[1]));         // retained under the chain
    const float s0 = f32(rnd53(s * fl(h[0])));       // [rsp+60]
    const float s1 = f32(rnd53(s * fl(h[1])));       // [rsp+64]
    const float s2 = f32(rnd53(s * fl(h[2])));       // [rsp+68]
    const float p0 = f32(rnd53(fl(f[2]) * fl(kk[0]))); // [rsp+12]
    const float p1 = f32(rnd53(fl(f[2]) * fl(kk[1]))); // [rsp+16]
    const float p2 = f32(rnd53(fl(f[2]) * fl(kk[2]))); // [rsp+20]
    // The stack keeps x53 = -f.x*g.x EXTENDED under everything; line 30's
    // fadd [60] lands on x53, and line 37's fadd [12] continues on it.
    const double zsum = rnd53(rnd53(fx_neg * fl(g[0]) + static_cast<double>(s0)) +
                              static_cast<double>(p0));
    const float mid_y = f32(double(p1) + f32(double(w1) + s1));
    const float mid_z = f32(double(p2) + f32(double(w2) + s2));
    out[0] = bits(f32(rnd53(fl(pivot[0]) - zsum)));
    out[1] = bits(f32(rnd53(fl(pivot[1]) - static_cast<double>(mid_y))));
    out[2] = bits(f32(rnd53(fl(pivot[2]) - static_cast<double>(mid_z))));
}

extern "C" void sgn_vdp_anchor_port(std::uint32_t *out,
                                     const void *const *bundle) noexcept
{
    const auto *v = static_cast<const std::uint32_t *>(bundle[0]);
    const auto *m = static_cast<const std::uint32_t *>(bundle[1]);
    const auto *o = static_cast<const std::uint32_t *>(bundle[2]);
    const double t = fl(v[1]) + fl(o[0]); // extended across all rows
    out[0] = bits(f32(fl(m[8]) * fl(v[2]) + fl(m[0]) * fl(v[0]) + fl(m[4]) * t));
    out[1] = bits(f32(fl(m[9]) * fl(v[2]) + fl(m[1]) * fl(v[0]) + fl(m[5]) * t));
    out[2] = bits(f32(fl(m[10]) * fl(v[2]) + fl(m[2]) * fl(v[0]) + fl(m[6]) * t));
}

extern "C" void sgn_vdp_project_415190_port(std::uint32_t *out,
                                             const void *const *bundle) noexcept
{
    const auto *anchor = static_cast<const std::uint32_t *>(bundle[0]);
    const auto *matrix = static_cast<const std::uint32_t *>(bundle[1]);
    const auto *right = static_cast<const std::uint32_t *>(bundle[2]);
    const auto *up = static_cast<const std::uint32_t *>(bundle[3]);
    const auto *forward = static_cast<const std::uint32_t *>(bundle[4]);
    const auto *position = static_cast<const std::uint32_t *>(bundle[5]);
    const auto *heave = static_cast<const std::uint32_t *>(bundle[6]);
    const auto rotated = [&](unsigned axis) {
        return (fl(anchor[1]) * fl(matrix[4 + axis]) + fl(anchor[2]) * fl(matrix[8 + axis])) +
               fl(anchor[0]) * fl(matrix[axis]);
    };
    // At 4151FB, popping Z leaves the unrounded X on the x87 stack for FCHS.
    const double side = -rotated(0);
    const double lift = (k_70 - f32(rotated(1))) - fl(heave[0]);
    const float depth = f32(rotated(2));
    for (unsigned axis = 0; axis < 2; ++axis)
    {
        const float side_offset = f32(side * fl(right[axis]));
        const float lift_offset = f32(lift * fl(up[axis]));
        const float planar = f32(double(lift_offset) + side_offset);
        const float offset = f32(double(f32(depth * fl(forward[axis]))) + planar);
        out[axis] = bits(f32(fl(position[axis]) - offset));
    }
    // The Z components of the side and lift vectors remain on the stack until 41527D.
    const double z_offset = (side * fl(right[2]) + lift * fl(up[2])) + f32(depth * fl(forward[2]));
    out[2] = bits(f32(fl(position[2]) - z_offset));
#ifdef SGN_PROJ_TRACE
    std::fprintf(stderr, "PROJ side=%.9g lift=%.9g depth=%.9g out=(%.9g,%.9g,%.9g)\n",
                 side, lift, double(depth), fl(out[0]), fl(out[1]), fl(out[2]));
#endif
}

extern "C" std::uint32_t sgn_vdp_speed_alpha_port(const std::uint32_t *speed,
                                                   std::uint32_t *out) noexcept
{
    const double d = fl(*speed) - k_65_33;
    if (!(d >= k_zero)) // C0 set (below or unordered): no alpha
        return 0;
    const double a = d * k_speed_gain;
    *out = bits(f32(a)); // FST keeps extended for the compare
    if (a > k_one)       // C0|C3 clear: strictly above one clamps
        *out = 0x3f800000u;
    return 1;
}

extern "C" std::uint32_t sgn_vdp_launch_alpha_port(const std::uint32_t *frame) noexcept
{
    return bits(f32(static_cast<double>(static_cast<std::int32_t>(*frame)) * k_inv255));
}

extern "C" std::uint32_t sgn_vdp_distance_alpha_port(const std::uint32_t *a,
                                                      const std::uint32_t *b) noexcept
{
    const double dx = fl(a[0]) - fl(b[0]);
    const double dy = fl(a[1]) - fl(b[1]);
    const double dz = fl(a[2]) - fl(b[2]);
    const float v = f32((dz * dz + dy * dy + dx * dx) * k_dist_scale);
    if (!(v >= k_zero)) // C0 set (below/unordered): zero
        return 0;
    if (v > k_one)
        return 0x3f800000u;
    return bits(v);
}

extern "C" std::uint32_t sgn_vdp_glow_port(std::uint32_t *out,
                                             const void *const *bundle) noexcept
{
    const auto *a = static_cast<const std::uint32_t *>(bundle[0]);
    const auto *b = static_cast<const std::uint32_t *>(bundle[1]);
    const std::uint32_t phase0 = *static_cast<const std::uint32_t *>(bundle[2]);
    const std::uint32_t phase1 = *static_cast<const std::uint32_t *>(bundle[3]);
    const auto *table = static_cast<const std::uint32_t *>(bundle[4]);
    const double dx = fl(a[0]) - fl(b[0]);
    const double dy = fl(a[1]) - fl(b[1]);
    const double dz = fl(a[2]) - fl(b[2]);
    const double v = std::sqrt(dz * dz + dy * dy + dx * dx) * k_glow_scale + k_0p1;
    const double clamped = (v > k_one) ? k_one : v; // C0|C3 set keeps v
    const double scale = fl(table[phase0]) * k_0p01 + (clamped + clamped);
    const auto alpha = static_cast<std::uint16_t>(trunc64(clamped * k_glow_alpha));
    std::memcpy(reinterpret_cast<unsigned char *>(out) + 6, &alpha, sizeof(alpha));
    const std::uint32_t angle = (0u - phase1) & 0x1fffu;
    out[18] = table[2048 + angle];
    out[19] = table[angle];
    out[20] = 0;
    out[10] = out[11] = out[12] = bits(f32(scale));
    // Captured control words: ambient 0x027f, truncation profile 0x0e7f.
    return (0x027fu << 16) | 0x0e7fu;
}
