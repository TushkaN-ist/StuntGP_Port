// MASM x64 -> C port (PS Vita / ARM): source_texture_motion_x64.asm — the
// scrolling UV tables. Adds widen to double (one rounding per store); the
// wrap compares read the ROUNDED words exactly like the reloaded locals.
#include <bit>
#include <cstdint>

namespace
{
constexpr double uv_one = std::bit_cast<float>(0x3f800000u);    // 1.0f
constexpr double uv_minus_one = std::bit_cast<float>(0xbf800000u); // -1.0f
constexpr double uv_wave_factor = std::bit_cast<float>(0x3d400000u); // 0.046875f

float f32(double v) noexcept { return static_cast<float>(v); }
std::uint32_t bits(float v) noexcept { return std::bit_cast<std::uint32_t>(v); }
} // namespace

extern "C" void sgn_source_uv_first_4258de_port(const std::uint32_t *table,
                                                const std::uint32_t * /*kind*/,
                                                std::uint32_t *out) noexcept
{
    *out = bits(f32(static_cast<double>(std::bit_cast<float>(table[0])) * uv_wave_factor));
}

extern "C" void sgn_source_uv_record_425904_port(std::uint32_t *state, const std::uint32_t *kind_src,
                                                 std::uint32_t mode) noexcept
{
    if (mode == 2)
    {
        const float u = f32(static_cast<double>(std::bit_cast<float>(state[3])) +
                            static_cast<double>(std::bit_cast<float>(state[1])));
        state[2] = kind_src[0]; // dword copy before the stores
        state[1] = bits(u);
        if (u > uv_one) // C0|C3 clear: strictly above one -> wrap
            state[1] = bits(f32(static_cast<double>(u) - uv_one));
        return;
    }
    const float u = f32(static_cast<double>(std::bit_cast<float>(state[1])) +
                        static_cast<double>(std::bit_cast<float>(state[3])));
    state[1] = bits(u);
    const float v = f32(static_cast<double>(std::bit_cast<float>(state[4])) +
                        static_cast<double>(std::bit_cast<float>(state[2])));
    state[2] = bits(v);
    if (u > uv_one)
        state[1] = bits(f32(static_cast<double>(u) - uv_one));
    if (v > uv_one)
        state[2] = bits(f32(static_cast<double>(v) - uv_one));
    const float u_now = std::bit_cast<float>(state[1]);
    if (u_now < uv_minus_one) // C0 set: below minus one
        state[1] = bits(f32(static_cast<double>(u_now) + uv_one));
    const float v_now = std::bit_cast<float>(state[2]);
    if (v_now < uv_minus_one)
        state[2] = bits(f32(static_cast<double>(v_now) + uv_one));
}

extern "C" void sgn_source_uv_sky_4259e3_port(std::uint32_t *state) noexcept
{
    state[0] = bits(f32(static_cast<double>(std::bit_cast<float>(state[2])) +
                        static_cast<double>(std::bit_cast<float>(state[0]))));
    state[1] = bits(f32(static_cast<double>(std::bit_cast<float>(state[3])) +
                        static_cast<double>(std::bit_cast<float>(state[1]))));
    float now = std::bit_cast<float>(state[0]);
    if (now > uv_one)
        state[0] = bits(f32(static_cast<double>(now) - uv_one));
    now = std::bit_cast<float>(state[1]);
    if (now > uv_one)
        state[1] = bits(f32(static_cast<double>(now) - uv_one));
    now = std::bit_cast<float>(state[0]);
    if (now < uv_minus_one)
        state[0] = bits(f32(static_cast<double>(now) + uv_one));
    now = std::bit_cast<float>(state[1]);
    if (now < uv_minus_one)
        state[1] = bits(f32(static_cast<double>(now) + uv_one));
}
