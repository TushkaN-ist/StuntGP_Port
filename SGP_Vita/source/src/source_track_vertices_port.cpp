// MASM x64 -> C port (PS Vita / ARM): source_track_vertices_x64.asm — track
// mesh vertex transforms (42979A inside / 4298F1 clipped).
// Matrix is 4x4 row-major (m[0..15]); the asm's byte offsets map to indices
// [0]/[4]/[8]/[12] per row. Rounding pattern kept: inside keeps X/Z full
// width (Y spills to float32); clipped spills X and Y, keeps Z, and every
// mask input is the float32 word named in the asm; the mask itself is pure
// bit extraction from those words.
#include <bit>
#include <cstdint>

namespace
{
float f32(double v) noexcept { return static_cast<float>(v); }
std::uint32_t bits(float v) noexcept { return std::bit_cast<std::uint32_t>(v); }
} // namespace

// r8 view = {px, py, pz, offset, near, stamp}; out = 32 bytes (8 words).
extern "C" void sgn_track_vertex_inside_42979a_port(const std::uint32_t *m,
                                                    const std::uint32_t *xyz,
                                                    const std::uint32_t *view,
                                                    std::uint32_t *out) noexcept
{
    const double x = std::bit_cast<float>(xyz[0]), y = std::bit_cast<float>(xyz[1]),
                 z = std::bit_cast<float>(xyz[2]);
    const double row_x =
        ((std::bit_cast<float>(m[0]) * x + std::bit_cast<float>(m[4]) * y) +
         std::bit_cast<float>(m[8]) * z) +
        std::bit_cast<float>(m[12]);
    const float row_y = f32(((std::bit_cast<float>(m[1]) * x + std::bit_cast<float>(m[5]) * y) +
                             std::bit_cast<float>(m[9]) * z) +
                            std::bit_cast<float>(m[13]));
    const double row_z =
        ((std::bit_cast<float>(m[6]) * y + std::bit_cast<float>(m[10]) * z) +
         std::bit_cast<float>(m[2]) * x) +
        std::bit_cast<float>(m[14]);
    const double px = std::bit_cast<float>(view[0]), py = std::bit_cast<float>(view[1]),
                 pz = std::bit_cast<float>(view[2]),
                 offset = std::bit_cast<float>(view[3]);
    out[0] = bits(f32(px * row_x));
    out[1] = bits(f32(py * row_y));
    out[2] = bits(f32(pz * row_z + offset));
    out[7] = bits(f32(row_z));
}

extern "C" void sgn_track_vertex_clipped_4298f1_port(const std::uint32_t *m,
                                                     const std::uint32_t *xyz,
                                                     const std::uint32_t *view,
                                                     std::uint32_t *out) noexcept
{
    const double x = std::bit_cast<float>(xyz[0]), y = std::bit_cast<float>(xyz[1]),
                 z = std::bit_cast<float>(xyz[2]);
    const float row_x = f32(((std::bit_cast<float>(m[0]) * x + std::bit_cast<float>(m[4]) * y) +
                             std::bit_cast<float>(m[8]) * z) +
                            std::bit_cast<float>(m[12]));
    const float row_y = f32(((std::bit_cast<float>(m[1]) * x + std::bit_cast<float>(m[5]) * y) +
                             std::bit_cast<float>(m[9]) * z) +
                            std::bit_cast<float>(m[13]));
    const double row_z =
        ((std::bit_cast<float>(m[6]) * y + std::bit_cast<float>(m[10]) * z) +
         std::bit_cast<float>(m[2]) * x) +
        std::bit_cast<float>(m[14]);
    const double px = std::bit_cast<float>(view[0]), py = std::bit_cast<float>(view[1]),
                 pz = std::bit_cast<float>(view[2]),
                 offset = std::bit_cast<float>(view[3]),
                 near = std::bit_cast<float>(view[4]);

    const double proj_x = px * row_x;      // extended; float32 copy goes to out[0]
    const double proj_y = py * row_y;      // extended; float32 copies out[1]/local
    const double proj_z = pz * row_z + offset;
    out[0] = bits(f32(proj_x));
    const float proj_y_word = f32(proj_y);
    out[1] = bits(proj_y_word);
    out[2] = bits(f32(proj_z));
    const std::uint32_t near_d = bits(f32(near - proj_z));
    const std::uint32_t neg_z = bits(f32(-row_z));
    const std::uint32_t negz_minus_x = bits(f32(-row_z - proj_x));
    const std::uint32_t x_minus_negz = bits(f32(proj_x - row_z));
    const std::uint32_t negz_minus_y = bits(f32(std::bit_cast<float>(neg_z) - proj_y_word));
    const std::uint32_t y_minus_z = bits(f32(proj_y_word - row_z));
    const std::uint32_t mask = ((y_minus_z >> 26) & 32u) | ((negz_minus_y >> 27) & 16u) |
                               ((x_minus_negz >> 28) & 8u) | ((negz_minus_x >> 29) & 4u) |
                               (near_d >> 31) | 2u;
    out[4] = (out[4] & 0xffff0000u) | (mask & 0xffffu);            // WORD store at +16
    out[4] = (out[4] & 0x0000ffffu) | (view[5] << 16);             // WORD store at +18
    out[7] = bits(f32(row_z));
}
