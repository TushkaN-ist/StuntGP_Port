// MASM x64 -> C port (PS Vita / ARM): source_audio_region_x64.asm — the
// oriented-bounding-box "contains camera point" test (4278A0). The structure
// mirrors the asm spill pattern exactly: the cross-product row and the X
// corner stay EXTENDED through their consumers; every other intermediate is
// rounded to float32 at its store. The six plane gates reproduce the
// jl-continues semantics (fail when the tested dot is >= 0).
#include <bit>
#include <cstdint>
#ifdef SGN_AUDIO_TRACE
#include <cstdio>
#endif

namespace
{
float f32(double v) noexcept { return static_cast<float>(v); }
std::uint32_t bits(float v) noexcept { return std::bit_cast<std::uint32_t>(v); }
double fl(std::uint32_t w) noexcept { return std::bit_cast<float>(w); }

// Pinned plane normals (z, y, x) component order used by the asm tables.
constexpr double n0_z = 0.0, n0_y = 0.0, n0_x = -1.0; // 00477660/5c/58
constexpr double n1_z = 0.0, n1_y = 1.0, n1_x = 0.0;  // 00477670/6c/68
constexpr double n2_z = -1.0, n2_y = 0.0, n2_x = 0.0; // 00477680/7c/78
constexpr double n3_z = 0.0, n3_y = 0.0, n3_x = 1.0;  // 00477690/8c/88
constexpr double n4_z = 0.0, n4_y = -1.0, n4_x = 0.0; // 004776a0/9c/98
constexpr double n5_z = 1.0, n5_y = 0.0, n5_x = 0.0;  // 004776b0/ac/a8

constexpr double k_r0_x = -0.5, k_r0_y = 0.5, k_r0_z = -0.5; // 004776d8/dc/e0
constexpr double k_r1_x = 0.5, k_r1_y = -0.5, k_r1_z = 0.5;  // 00477738/3c/40
} // namespace

extern "C" std::uint32_t sgn_source_audio_contains_4278a0_port(
    const std::uint32_t *region, const std::uint32_t *camera) noexcept
{
    // Region: center [0..8], size [16..24], orientation rows [32..64].
    const double cx = fl(region[0]), cy = fl(region[1]), cz = fl(region[2]);
    const double sx = fl(region[16 / 4]), sy = fl(region[20 / 4]),
                 sz = fl(region[24 / 4]);
    const double A0 = fl(region[32 / 4]), A1 = fl(region[36 / 4]),
                 A2 = fl(region[40 / 4]);
    const double B0 = fl(region[44 / 4]), B1 = fl(region[48 / 4]),
                 B2 = fl(region[52 / 4]);
    const double C0 = fl(region[56 / 4]);   // [rsi+56]
    const double C1 = fl(region[60 / 4]);   // [rsi+60]

    // Cross-product row (rounded words; the matrix rows copy region words).
    const float xp = f32(A1 * C0 - B2 * A2);
    const float yp = f32(B1 * A2 - A0 * C0);
    const float zp = f32(B2 * A0 - B1 * A1);

    // Transposed row 0 of the local transform is the cross-product vector.
    const double T0x = xp;
    // The [rsp+20..80] 4x4 is a FLAT copy: row1 = (A0,A1,A2,B0), row2 =
    // (B1,B2,C0,C1) — the "W" column carries B0/C1 as a translation added by
    // the local transform. Row 0 = (xp,yp,zp,0).
    const double dx = fl(camera[0]) - cx;
    const double dy = fl(camera[1]) - cy;
    const double dz = fl(camera[2]) - cz;
    const float local_x = f32(T0x * dx + yp * dy + zp * dz);
    const float local_y = f32(A0 * dx + A1 * dy + A2 * dz + B0);
    const float local_z = f32(B1 * dx + B2 * dy + C0 * dz + C1);
    // Plus the center (each store rounds).
    const double lx = static_cast<double>(f32(local_x + cx));
    const double ly = static_cast<double>(f32(local_y + cy));
    const double lz = static_cast<double>(f32(local_z + cz));

    // Slab rounds: the corner is computed ONCE per round of three plane
    // tests; the X corner stays EXTENDED for delta.x, Y/Z corners are
    // rounded words.
    const auto round_deltas = [&](double kx, double ky, double kz) noexcept {
        struct Deltas
        {
            float x, y, z;
        };
        const double corner_x_ext = kx * sx + cx;   // extended (stays on stack)
        const float corner_y = f32(ky * sy + cy);   // rounded store
        const float corner_z = f32(kz * sz + cz);   // rounded store
        return Deltas{f32(lx - corner_x_ext), f32(ly - corner_y),
                      f32(lz - corner_z)};
    };
    const auto dot3 = [](double nz, double ny, double nx, const float *d) noexcept {
        return nz * d[2] + ny * d[1] + nx * d[0];
    };

#ifdef SGN_AUDIO_TRACE
    std::fprintf(stderr, "local=%g/%g/%g d0:", lx, ly, lz);
#endif
    const auto d0v = round_deltas(k_r0_x, k_r0_y, k_r0_z);
    const float d0[3] = {d0v.x, d0v.y, d0v.z};
#ifdef SGN_AUDIO_TRACE
    std::fprintf(stderr, " %g/%g/%g", dot3(n0_z, n0_y, n0_x, d0),
                 dot3(n1_z, n1_y, n1_x, d0), dot3(n2_z, n2_y, n2_x, d0));
#endif
    if (dot3(n0_z, n0_y, n0_x, d0) >= 0.0)
        return 0;
    if (dot3(n1_z, n1_y, n1_x, d0) >= 0.0)
        return 0;
    if (dot3(n2_z, n2_y, n2_x, d0) >= 0.0)
        return 0;

    const auto d1v = round_deltas(k_r1_x, k_r1_y, k_r1_z);
    const float d1[3] = {d1v.x, d1v.y, d1v.z};
    if (dot3(n3_z, n3_y, n3_x, d1) >= 0.0)
        return 0;
    if (dot3(n4_z, n4_y, n4_x, d1) >= 0.0)
        return 0;
#ifdef SGN_AUDIO_TRACE
    std::fprintf(stderr, " d1: %g/%g/%g\n", dot3(n3_z, n3_y, n3_x, d1),
                 dot3(n4_z, n4_y, n4_x, d1), dot3(n5_z, n5_y, n5_x, d1));
#endif
    // Final gate: setl al — 1 when the last dot is < 0.
    return dot3(n5_z, n5_y, n5_x, d1) < 0.0 ? 1u : 0u;
}
