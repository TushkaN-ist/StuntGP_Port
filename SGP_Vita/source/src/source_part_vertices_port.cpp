// MASM x64 -> C port (PS Vita / ARM): source_part_vertices_x64.asm — part
// mesh vertex transforms (429544 clipped / 429673 inside). Same 4x4
// row-major matrix and mask extraction as the track vertices, with the
// part-specific spill pattern: clipped keeps Z full width (no stamp store);
// inside keeps X full width, spills Y and Z to float32 (the offset add uses
// the ROUNDED Z word), stores W before XYZ.
#include <bit>
#include <cstdint>

namespace
{
float f32(double v) noexcept { return static_cast<float>(v); }
std::uint32_t bits(float v) noexcept { return std::bit_cast<std::uint32_t>(v); }
} // namespace

extern "C" void sgn_source_part_vertex_clipped_429544_port(const std::uint32_t *m,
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
        ((std::bit_cast<float>(m[2]) * x + std::bit_cast<float>(m[6]) * y) +
         std::bit_cast<float>(m[10]) * z) +
        std::bit_cast<float>(m[14]);
    const double px = std::bit_cast<float>(view[0]), py = std::bit_cast<float>(view[1]),
                 pz = std::bit_cast<float>(view[2]),
                 offset = std::bit_cast<float>(view[3]),
                 near = std::bit_cast<float>(view[4]);

    const double proj_x = px * row_x;
    const double proj_y = py * row_y;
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
    out[4] = (out[4] & 0xffff0000u) | (mask & 0xffffu); // WORD store at +16 only (no stamp)
    out[7] = bits(f32(row_z));
}

extern "C" void sgn_source_part_vertex_inside_429673_port(const std::uint32_t *m,
                                                          const std::uint32_t *xyz,
                                                          const std::uint32_t *view,
                                                          std::uint32_t *out) noexcept
{
    const double x = std::bit_cast<float>(xyz[0]), y = std::bit_cast<float>(xyz[1]),
                 z = std::bit_cast<float>(xyz[2]);
    const double row_x =
        ((std::bit_cast<float>(m[4]) * y + std::bit_cast<float>(m[8]) * z) +
         std::bit_cast<float>(m[0]) * x) +
        std::bit_cast<float>(m[12]);
    const float row_y = f32(((std::bit_cast<float>(m[5]) * y + std::bit_cast<float>(m[9]) * z) +
                             std::bit_cast<float>(m[1]) * x) +
                            std::bit_cast<float>(m[13]));
    const float row_z = f32(((std::bit_cast<float>(m[6]) * y + std::bit_cast<float>(m[10]) * z) +
                             std::bit_cast<float>(m[2]) * x) +
                            std::bit_cast<float>(m[14]));
    const double px = std::bit_cast<float>(view[0]), py = std::bit_cast<float>(view[1]),
                 pz = std::bit_cast<float>(view[2]),
                 offset = std::bit_cast<float>(view[3]);
    out[7] = bits(row_z);                        // W stored before XYZ
    out[0] = bits(f32(px * row_x));              // extended X product
    out[1] = bits(f32(py * row_y));
    out[2] = bits(f32(pz * row_z + offset));     // ROUNDED Z word feeds the offset add
}
