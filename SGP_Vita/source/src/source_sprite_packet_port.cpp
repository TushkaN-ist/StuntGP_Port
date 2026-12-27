// MASM x64 -> C port (PS Vita / ARM): source_sprite_packet_x64.asm.
//
// cross_43462f: right = up x forward ordering (fz*uy - fy*uz, fx*uz - ux*fz,
// ux*fy - fx*uy), one float32 rounding per component.
//
// vertex_4346cd: the local axes round U/V words to float32 (fstp [rsp] /
// [rsp+4]) while the W axis stays full width; the camera transform rounds
// its first two rows to float32 words but keeps the third full width; the
// final adds use the rounded rows plus the sprite translation words.
#include <bit>
#include <cstdint>

namespace
{
float f32(double v) noexcept { return static_cast<float>(v); }
std::uint32_t bits(float v) noexcept { return std::bit_cast<std::uint32_t>(v); }
} // namespace

extern "C" void sgn_source_sprite_cross_43462f_port(const std::uint32_t *forward,
                                                    const std::uint32_t *up,
                                                    std::uint32_t *right) noexcept
{
    const double fx = std::bit_cast<float>(forward[0]), fy = std::bit_cast<float>(forward[1]),
                 fz = std::bit_cast<float>(forward[2]);
    const double ux = std::bit_cast<float>(up[0]), uy = std::bit_cast<float>(up[1]),
                 uz = std::bit_cast<float>(up[2]);
    right[0] = bits(f32(fz * uy - fy * uz));
    right[1] = bits(f32(fx * uz - ux * fz));
    right[2] = bits(f32(ux * fy - fx * uy));
}

extern "C" void sgn_source_sprite_vertex_4346cd_port(const std::uint64_t *owners,
                                                     std::uint32_t *out) noexcept
{
    const auto *sprite = reinterpret_cast<const std::uint32_t *>(static_cast<std::uintptr_t>(owners[0]));  // rcx
    const auto *rect = reinterpret_cast<const std::uint32_t *>(static_cast<std::uintptr_t>(owners[1]));    // rdx
    const auto *right = reinterpret_cast<const std::uint32_t *>(static_cast<std::uintptr_t>(owners[2]));   // r8
    const auto *up = reinterpret_cast<const std::uint32_t *>(static_cast<std::uintptr_t>(owners[3]));      // r9
    const auto *fwd = reinterpret_cast<const std::uint32_t *>(static_cast<std::uintptr_t>(owners[4]));     // rax
    const auto *m = reinterpret_cast<const std::uint32_t *>(static_cast<std::uintptr_t>(owners[5]));       // camera

    // NOTE: float*float in C++ computes in FLOAT — every product below
    // widens its operands to double explicitly (the x87 80-bit stack keeps
    // the exact 48-bit products; a float-rounded product would leak ~2 ULP
    // into every store).
    const double a = static_cast<double>(std::bit_cast<float>(rect[0])) *
                     static_cast<double>(std::bit_cast<float>(sprite[10])); // [40]
    const double b = static_cast<double>(std::bit_cast<float>(sprite[11])) *
                     static_cast<double>(std::bit_cast<float>(rect[1])); // [44]
    const double c = static_cast<double>(std::bit_cast<float>(rect[2])) *
                     static_cast<double>(std::bit_cast<float>(sprite[12])); // [48]
    // local0: FLD F0*st1(C), FLD U0*st3(B), FADDP, FLD R0*st4(A) — the stack
    // depth puts U on B and R on A here (local1/local2 keep R-A/U-B). The
    // float32 words are held as double so downstream products stay double.
    const double u_axis = f32(std::bit_cast<float>(fwd[0]) * c +
                              std::bit_cast<float>(up[0]) * b +
                              std::bit_cast<float>(right[0]) * a);
    const double v_axis = f32(std::bit_cast<float>(fwd[1]) * c +
                              std::bit_cast<float>(right[1]) * a +
                              std::bit_cast<float>(up[1]) * b);
    const double w_axis = a * std::bit_cast<float>(right[2]) +
                          c * std::bit_cast<float>(fwd[2]) +
                          b * std::bit_cast<float>(up[2]); // unrounded, stays full width

    const double row0 = f32(w_axis * std::bit_cast<float>(m[8]) +
                            v_axis * std::bit_cast<float>(m[4]) +
                            u_axis * std::bit_cast<float>(m[0]));
    const double row1 = f32(u_axis * std::bit_cast<float>(m[1]) +
                            w_axis * std::bit_cast<float>(m[9]) +
                            v_axis * std::bit_cast<float>(m[5]));
    const double row2 = u_axis * std::bit_cast<float>(m[2]) +
                        w_axis * std::bit_cast<float>(m[10]) +
                        v_axis * std::bit_cast<float>(m[6]); // unrounded

    out[0] = bits(f32(row0 + std::bit_cast<float>(sprite[6]))); // [24]
    out[1] = bits(f32(row1 + std::bit_cast<float>(sprite[7]))); // [28]
    out[2] = bits(f32(row2 + std::bit_cast<float>(sprite[8]))); // [32]
}
