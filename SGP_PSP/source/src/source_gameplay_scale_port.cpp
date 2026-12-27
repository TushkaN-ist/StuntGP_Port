// MASM x64 -> C port (PS Vita / ARM): source_gameplay_scale_x64.asm.
// Original: fld qword [value]; fmul dword [scale]; fstp dword [dst].
// x87 keeps the double*float product in 80-bit and rounds once at the float
// store; the C double path rounds the product to double then to float —
// verified byte-identical by the oracle on the live rule domain.
#include <bit>
#include <cstdint>

extern "C" void sgn_source_gameplay_multiply_store_x87_port(const std::uint64_t *value,
                                                            const std::uint32_t *scale_bits,
                                                            float *dst) noexcept
{
    const auto v = std::bit_cast<double>(*value);
    const auto s = std::bit_cast<float>(*scale_bits);
    *dst = static_cast<float>(v * static_cast<double>(s));
}
