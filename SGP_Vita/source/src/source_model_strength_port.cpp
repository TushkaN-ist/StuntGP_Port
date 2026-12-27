// MASM x64 -> C port (PS Vita / ARM): source_model_strength_x64.asm.
// Original 42E3BD: fld [strength]; fmul [f0]; fmul [f1]; fstp [strength].
// x87 computes a*b and (a*b)*c exactly in the 80-bit format (24-bit
// mantissas: the first product is 48 bits, exact; the second rounds once at
// the final float store). The double port reproduces this: a*b is exact in
// double (48 <= 53 bits), (a*b)*c rounds once in double, and the float store
// rounds once more — no intermediate binary32 spill, same as the assembler.
#include <bit>
#include <cstdint>

extern "C" void sgn_source_light_strength_42e3bd_port(void *strength,
                                                      const std::uint32_t *factors) noexcept
{
    auto *out = static_cast<float *>(strength);
    const auto a = *out;
    const auto b = std::bit_cast<float>(factors[0]);
    const auto c = std::bit_cast<float>(factors[1]);
    *out = static_cast<float>(static_cast<double>(a) * static_cast<double>(b) * static_cast<double>(c));
}
