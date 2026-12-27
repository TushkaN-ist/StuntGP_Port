// MASM x64 -> C port (PS Vita / ARM): source_trail_packet_writer_x64.asm —
// the trail vertex transform (4344AD). Trail block: [0]=scale/offset owner,
// [1]=position owner, [2]=3x3 matrix owner (row stride 0x10: row r = base +
// 0x10*r, elements m[r][c] at +4*c).
// x87 nuance kept: the X and Y rows are rounded to float32 (local store +
// reload) BEFORE the offset add, while Z stays full-width until its single
// output store. Callers run in the PC53/nearest domain, where double chains
// reproduce the 80-bit stack exactly.
#include <bit>
#include <cstdint>

extern "C" void sgn_source_trail_vertex_4344ad_port(const std::uint32_t *block,
                                                    std::uint32_t *dst) noexcept
{
    const std::uint32_t *const scale = reinterpret_cast<const std::uint32_t *>(static_cast<std::uintptr_t>(*std::bit_cast<const std::uint64_t *>(&block[0])));
    const std::uint32_t *const pos = reinterpret_cast<const std::uint32_t *>(static_cast<std::uintptr_t>(*std::bit_cast<const std::uint64_t *>(&block[2])));
    const std::uint32_t *const m = reinterpret_cast<const std::uint32_t *>(static_cast<std::uintptr_t>(*std::bit_cast<const std::uint64_t *>(&block[4])));

    const double sx = std::bit_cast<float>(scale[4]);  // [r8+10h]
    const double sy = std::bit_cast<float>(scale[5]);  // [r8+14h]
    const double sz = std::bit_cast<float>(scale[6]);  // [r8+18h]
    const double px = std::bit_cast<float>(pos[0]) * sx;
    const double py = std::bit_cast<float>(pos[1]) * sy;
    const double pz = std::bit_cast<float>(pos[2]) * sz;
    // Matrix rows sit at float stride 4 (0x10 bytes): X row reads m[0], m[4],
    // m[8]; Y row m[1], m[5], m[9]; Z row m[2], m[6], m[10] — the asm's
    // FLD/FMUL operand order is column 0, column 1, column 2.
    const double r0c0 = std::bit_cast<float>(m[0]), r0c1 = std::bit_cast<float>(m[4]),
                 r0c2 = std::bit_cast<float>(m[8]);
    const double r1c0 = std::bit_cast<float>(m[1]), r1c1 = std::bit_cast<float>(m[5]),
                 r1c2 = std::bit_cast<float>(m[9]);
    const double r2c0 = std::bit_cast<float>(m[2]), r2c1 = std::bit_cast<float>(m[6]),
                 r2c2 = std::bit_cast<float>(m[10]);

    const float x_row = static_cast<float>(px * r0c0 + py * r0c1 + pz * r0c2); // FSTP/reload
    const float y_row = static_cast<float>(px * r1c0 + py * r1c1 + pz * r1c2); // FSTP/reload
    const double z_row = px * r2c0 + py * r2c1 + pz * r2c2;                    // full width

    dst[0] = std::bit_cast<std::uint32_t>(
        static_cast<float>(static_cast<double>(x_row) + std::bit_cast<float>(scale[0])));
    dst[1] = std::bit_cast<std::uint32_t>(
        static_cast<float>(static_cast<double>(y_row) + std::bit_cast<float>(scale[1])));
    dst[2] = std::bit_cast<std::uint32_t>(
        static_cast<float>(z_row + std::bit_cast<float>(scale[2])));
}
