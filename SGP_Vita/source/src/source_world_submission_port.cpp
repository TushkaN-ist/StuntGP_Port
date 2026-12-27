// MASM x64 -> C port (PS Vita / ARM): source_world_submission_x64.asm — the
// five world submission packet writers (sky/opaque/specular/multi/alpha).
// Mostly raw word traffic; the two UV words are one-store float adds (double
// operands, one rounding — never float+float). The alpha leaf reads its
// mode/header-alpha arguments from the stack (5th/6th Win64 parameters).
#include <bit>
#include <cstdint>

namespace
{
float f32(double v) noexcept { return static_cast<float>(v); }
std::uint32_t bits(float v) noexcept { return std::bit_cast<std::uint32_t>(v); }
std::uint32_t replicate_byte(std::uint32_t arg) noexcept
{
    const std::uint32_t a = arg >> 24;
    return (a << 16) | (a << 8) | a;
}
} // namespace

extern "C" void sgn_source_submit_sky_4333e9_port(std::uint32_t *out,
                                                  const std::uint32_t *attr,
                                                  const std::uint32_t *vertex,
                                                  const std::uint32_t *uv) noexcept
{
    out[0] = vertex[0];
    out[1] = vertex[1];
    out[2] = vertex[7]; // [r8+28] duplicated into both depth words
    out[3] = vertex[7];
    out[6] = bits(f32(static_cast<double>(std::bit_cast<float>(uv[0])) +
                      static_cast<double>(std::bit_cast<float>(attr[0]))));
    out[7] = bits(f32(static_cast<double>(std::bit_cast<float>(attr[1])) +
                      static_cast<double>(std::bit_cast<float>(uv[1]))));
    out[4] = 0xffffffffu;
    out[5] = 0;
}

extern "C" void sgn_source_submit_opaque_4335e8_port(std::uint32_t *out,
                                                     const std::uint32_t *attr,
                                                     const std::uint32_t *vertex,
                                                     const std::uint32_t *uv) noexcept
{
    out[0] = vertex[0];
    out[1] = vertex[1];
    out[2] = vertex[7];
    out[3] = vertex[7];
    out[6] = bits(f32(static_cast<double>(std::bit_cast<float>(attr[0])) +
                      static_cast<double>(std::bit_cast<float>(uv[0]))));
    out[7] = bits(f32(static_cast<double>(std::bit_cast<float>(attr[1])) +
                      static_cast<double>(std::bit_cast<float>(uv[1]))));
    out[4] = attr[3] | 0xff000000u;
    out[5] = 0;
}

extern "C" void sgn_source_submit_specular_4337fc_port(std::uint32_t *out,
                                                       const std::uint32_t *attr,
                                                       const std::uint32_t *vertex,
                                                       const std::uint32_t *uv) noexcept
{
    out[0] = vertex[0];
    out[1] = vertex[1];
    out[2] = vertex[7];
    out[3] = vertex[7];
    out[6] = bits(f32(static_cast<double>(std::bit_cast<float>(attr[0])) +
                      static_cast<double>(std::bit_cast<float>(uv[0]))));
    out[7] = bits(f32(static_cast<double>(std::bit_cast<float>(attr[1])) +
                      static_cast<double>(std::bit_cast<float>(uv[1]))));
    out[4] = attr[3];
    out[5] = replicate_byte(attr[3]);
}

extern "C" void sgn_source_submit_multi_433dd3_port(std::uint32_t *out,
                                                    const std::uint32_t *attr,
                                                    const std::uint32_t *vertex,
                                                    const std::uint32_t * /*uv*/) noexcept
{
    out[0] = vertex[0];
    out[1] = vertex[1];
    out[2] = vertex[7];
    out[3] = vertex[7];
    out[6] = attr[0];
    out[7] = attr[1];
    out[8] = vertex[5]; // [r8+20]
    out[9] = vertex[6]; // [r8+24]
    out[4] = attr[3];
    out[5] = replicate_byte(attr[3]);
}

extern "C" void sgn_source_submit_alpha_433b07_port(std::uint32_t *out,
                                                    const std::uint32_t *attr,
                                                    const std::uint32_t *vertex,
                                                    const std::uint32_t *uv,
                                                    std::uint32_t mode,
                                                    std::uint32_t header_alpha) noexcept
{
    out[0] = vertex[0];
    out[1] = vertex[1];
    out[2] = vertex[7];
    out[3] = vertex[7];
    out[6] = bits(f32(static_cast<double>(std::bit_cast<float>(attr[0])) +
                      static_cast<double>(std::bit_cast<float>(uv[0]))));
    out[7] = bits(f32(static_cast<double>(std::bit_cast<float>(attr[1])) +
                      static_cast<double>(std::bit_cast<float>(uv[1]))));
    out[5] = 0;
    if (mode == 0x50)
        out[4] = attr[3]; // vertex color passthrough
    else
        out[4] = (attr[3] & 0x00ffffffu) | header_alpha;
}
