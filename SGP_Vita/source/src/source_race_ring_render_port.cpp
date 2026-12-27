// MASM x64 -> C port (PS Vita / ARM): source_race_ring_render_x64.asm — ring
// guide render leaves.
//
// mul_extended: the asm parks the product as a 10-byte TBYTE transport. A
// float32 x float32 product is exact in 48 bits, so the port parks the plain
// double (same VALUE, 8 bytes) — the ring_x87 consumer family is ported as a
// pair with this layout.
//
// world_point: width-scaled shape vector through the orientation matrix
// (4-float stride rows); X/Y rows spill to float32 words, Z stays extended.
//
// screen_head: frame writes at NEGATIVE offsets from the EBP argument (the
// oracle passes a buffer with ebp pointing 0x104 bytes in); duplicate stores
// of the same rounded word are kept verbatim.
#include <bit>
#include <cstdint>

namespace
{
constexpr double ring_one = std::bit_cast<float>(0x3f800000u);     // 1.0f ;46E264
constexpr double ring_hundred = std::bit_cast<float>(0x42c80000u); // 100.0f ;46E2F0

float f32(double v) noexcept { return static_cast<float>(v); }
std::uint32_t bits(float v) noexcept { return std::bit_cast<std::uint32_t>(v); }

std::uint32_t ftol_low_dword(double x) noexcept
{
    if (x != x) return 0;
    if (x >= 9223372036854775808.0 || x < -9223372036854775808.0) return 0;
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(x));
}
} // namespace

extern "C" std::uint32_t sgn_source_ring_nonzero_41f313_port(const std::uint32_t *in) noexcept
{
    const double v = std::bit_cast<float>(in[0]);
    return (v == 0.0 || v != v) ? 0u : 1u; // setz on C3: 1 only for ordered non-zero
}

extern "C" std::uint32_t sgn_source_ring_depth_41ee19_port(const std::uint32_t *in) noexcept
{
    const double z = std::bit_cast<float>(in[2]);
    return (!(z < 0.0) && !(z > ring_one)) ? 1u : 0u; // NaN rejects via the C0 gate
}

extern "C" void sgn_source_ring_mul_float_port(const std::uint32_t *a, const std::uint32_t *b,
                                               std::uint32_t *out) noexcept
{
    *out = bits(f32(static_cast<double>(std::bit_cast<float>(*a)) *
                    static_cast<double>(std::bit_cast<float>(*b))));
}

extern "C" void sgn_source_ring_mul_extended_port(const std::uint32_t *a, const std::uint32_t *b,
                                                  std::uint64_t *out) noexcept
{
    // Exact 48-bit product parked as double (TBYTE transport, same value).
    *out = std::bit_cast<std::uint64_t>(static_cast<double>(std::bit_cast<float>(*a)) *
                                        static_cast<double>(std::bit_cast<float>(*b)));
}

extern "C" std::uint32_t sgn_source_ring_mul_integer_port(const std::uint32_t *a,
                                                          const std::uint32_t *b) noexcept
{
    return ftol_low_dword(static_cast<double>(std::bit_cast<float>(*a)) *
                          static_cast<double>(std::bit_cast<float>(*b)));
}

extern "C" std::uint32_t sgn_source_ring_uint_alpha_port(const std::uint32_t *a,
                                                         const std::uint32_t *b) noexcept
{
    return ftol_low_dword(static_cast<double>(*a) * // FILD zero-extended unsigned
                          static_cast<double>(std::bit_cast<float>(*b)));
}

extern "C" void sgn_source_ring_world_point_41e792_port(const std::uint64_t *owners,
                                                        std::uint32_t *out) noexcept
{
    const auto *shape = reinterpret_cast<const std::uint32_t *>(static_cast<std::uintptr_t>(owners[0]));
    const auto *m = reinterpret_cast<const std::uint32_t *>(static_cast<std::uintptr_t>(owners[1]));
    const auto *ring = reinterpret_cast<const std::uint32_t *>(static_cast<std::uintptr_t>(owners[2]));
    const auto *width_owner = reinterpret_cast<const std::uint32_t *>(static_cast<std::uintptr_t>(owners[3]));
    const double w = std::bit_cast<float>(width_owner[0]);
    const double a = w * std::bit_cast<float>(shape[0]);
    const double b = w * std::bit_cast<float>(shape[1]);
    const double c = w * std::bit_cast<float>(shape[2]);
    // Rows keep the asm's operand pairing: X = A*m0 + C*m8 + B*m4 (the
    // FLD st(1)/st(2) depths pair C with m8 and B with m4), Y/Z as written.
    const float x_row = f32(a * std::bit_cast<float>(m[0]) + c * std::bit_cast<float>(m[8]) +
                            b * std::bit_cast<float>(m[4]));
    const float y_row = f32(c * std::bit_cast<float>(m[9]) + b * std::bit_cast<float>(m[5]) +
                            a * std::bit_cast<float>(m[1]));
    const double z_row =
        (a * std::bit_cast<float>(m[2]) + c * std::bit_cast<float>(m[10])) +
        b * std::bit_cast<float>(m[6]); // unrounded through the offset add
    out[0] = bits(f32(x_row + std::bit_cast<float>(ring[0])));
    out[1] = bits(f32(y_row + std::bit_cast<float>(ring[1])));
    out[2] = bits(f32(z_row + std::bit_cast<float>(ring[2])));
}

extern "C" void sgn_source_ring_screen_head_41ee41_port(const std::uint64_t *owners,
                                                        std::uint32_t * /*unused*/) noexcept
{
    const auto *profile = reinterpret_cast<const std::uint32_t *>(static_cast<std::uintptr_t>(owners[0]));
    const auto *ring = reinterpret_cast<const std::uint32_t *>(static_cast<std::uintptr_t>(owners[1]));
    const auto *scale = reinterpret_cast<const std::uint32_t *>(static_cast<std::uintptr_t>(owners[2]));
    auto *frame = reinterpret_cast<std::uint32_t *>(static_cast<std::uintptr_t>(owners[3])); // logical EBP
    // Slots live at frame[-1], frame[-0x41] (=-0x104 bytes) .. frame[-0x28];
    // indices below are dword offsets.
    const std::ptrdiff_t slot_x = -1;            // [r11-4]
    const std::ptrdiff_t slot_left_x = -0x41;    // [r11-104h]
    const std::ptrdiff_t slot_upper_y = -0x40;   // [r11-100h]
    const std::ptrdiff_t slot_right_x2 = -0x39;  // [r11-E4h]
    const std::ptrdiff_t slot_lower_y2 = -0x38;  // [r11-E0h]
    const std::ptrdiff_t slot_right_x3 = -0x31;  // [r11-C4h]
    const std::ptrdiff_t slot_lower_y3 = -0x30;  // [r11-C0h]
    const std::ptrdiff_t slot_left_x2 = -0x29;   // [r11-A4h]
    const std::ptrdiff_t slot_lower_y4 = -0x28;  // [r11-A0h]

    const double scale_f = std::bit_cast<float>(scale[0]);
    const float local_x = f32(scale_f * std::bit_cast<float>(profile[0x100 / 4]) *
                              std::bit_cast<float>(ring[2]) * ring_hundred);
    const float local_y = f32(scale_f * std::bit_cast<float>(profile[0x104 / 4]) *
                              std::bit_cast<float>(ring[2]) * ring_hundred);
    const double left_x =
        std::bit_cast<float>(ring[0]) - static_cast<double>(local_x);
    frame[slot_left_x] = bits(f32(left_x));
    const double upper_y =
        std::bit_cast<float>(ring[1]) - static_cast<double>(local_y);
    frame[slot_upper_y] = bits(f32(upper_y));
    const double right_x = static_cast<double>(local_x) + std::bit_cast<float>(ring[0]);
    frame[slot_x] = bits(f32(right_x));
    frame[slot_right_x2] = frame[slot_x];
    frame[slot_lower_y2] = bits(f32(upper_y)); // popped extended copy of upperY
    const double lower_y = static_cast<double>(local_y) + std::bit_cast<float>(ring[1]);
    frame[slot_lower_y3] = bits(f32(lower_y));
    frame[slot_right_x3] = frame[slot_x];
    frame[slot_left_x2] = bits(f32(left_x));
    frame[slot_lower_y4] = frame[slot_lower_y3];
}
