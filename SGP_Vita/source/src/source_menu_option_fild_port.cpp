// MASM x64 -> C port (PS Vita / ARM): source_menu_option_fild_x64.asm.
// Original: FILD the signed dword; FSTP float; return the float bits. One
// exact int->float conversion (any int32 is exact in the 80-bit and double
// formats), one float rounding — identical in the C path.
#include <bit>
#include <cstdint>

extern "C" std::uint32_t sgn_menu_option_fild_fstp_port(std::uint32_t bits) noexcept
{
    return std::bit_cast<std::uint32_t>(static_cast<float>(static_cast<std::int32_t>(bits)));
}
