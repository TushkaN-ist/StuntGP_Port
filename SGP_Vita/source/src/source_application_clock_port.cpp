// MASM x64 -> C port (PS Vita / ARM): source_application_clock_x64.asm.
// Original: FILD qword (the zero-extended uint32 millis — exact), FMUL
// 0x3D75C28F (the pinned 60 Hz tick scale 0.006f), FSTP float. The C double
// path: the integer is exact in double, the product rounds to double then to
// float — verified byte-identical by the oracle.
#include <bit>
#include <cstdint>

extern "C" float source_application_frame_scale_x87_port(std::uint32_t milliseconds) noexcept
{
    constexpr auto frame_scale = 0x3D75C28Fu; // pinned image 0046EB9C
    const auto millis = static_cast<double>(milliseconds);
    const auto scale = std::bit_cast<float>(frame_scale);
    return static_cast<float>(millis * static_cast<double>(scale));
}
