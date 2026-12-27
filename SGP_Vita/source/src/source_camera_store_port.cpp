// MASM x64 -> C port (PS Vita / ARM): source_camera_store_x64.asm (4349A2).
// Original: FLD qword [src]; FSTP dword [dst] — the binary64 camera value
// stored through the current x87 control word into binary32. C: the double
// rounds once to float — identical (no arithmetic, just the store path).
#include <bit>
#include <cstdint>

extern "C" void sgn_source_camera_store_4349a2_port(const std::uint64_t *src, float *dst) noexcept
{
    *dst = static_cast<float>(std::bit_cast<double>(*src));
}
