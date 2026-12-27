// MASM x64 -> C port (PS Vita / ARM): source_vehicle_bootstrap_x64.asm.
// maximum_z: FCOM/FNSTSW branch — keep the larger of the two floats in [rcx]
// (the x87 FCOM status check C0=1 means st0 < src, swap in the source).
// negate_x: FCHS — negate in place. extent: FLD/FMUL 0.97015f/FSTP — one
// 80-bit multiply, one float rounding; the C double path matches.
#include <bit>
#include <cstdint>

extern "C" void sgn_bootstrap_maximum_z_port(float *dst, const float *src) noexcept
{
    if (*dst < *src)
        *dst = *src;
}
extern "C" void sgn_bootstrap_negate_x_port(float *value) noexcept
{
    *value = -*value;
}
extern "C" void sgn_bootstrap_extent_port(const float *extent, float *dst) noexcept
{
    constexpr float bootstrap_extent_scale = 0.99000001f; // 03F7D70A4 = 0.99f, pinned 46E3B8
    *dst = static_cast<float>(*extent * static_cast<double>(bootstrap_extent_scale));
}
