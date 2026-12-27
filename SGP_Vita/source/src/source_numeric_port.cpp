// MASM x64 -> C port (PS Vita / ARM): source_numeric_x64.asm.
//
// read/write_x87_control: the pair is the game's save/restore around x87
// precision changes. ARM has no control word; the port keeps a SHADOW word
// (initialized to the CRT default 0x027F: all masks set, round-to-nearest,
// PC=53 — matching the port baseline of double chains). The pair is
// self-consistent on Vita; the desktop oracle compares against the real
// FNSTCW/FLDCW of a fresh process (0x027F).
//
// viewport_424bd0: the FXSAVE admission (exception masks, PC, empty tags,
// TOP=0) has no ARM analog — the port always admits (documented deviation,
// as level_settings). The NativeCall entry-CW cross-check stays: it compares
// the shadow word against call->expected. The two 462860 conversions keep
// their exact rounding split: X converts the UNROUNDED sum (the float word
// stores after), Y converts the ROUNDED float32 word. The observer writes
// are plain dword copies, ported verbatim.
#include <bit>
#include <cstdint>

namespace
{
std::uint16_t g_x87_control_shadow = 0x027fu;

float f32(double v) noexcept { return static_cast<float>(v); }
std::uint32_t bits(float v) noexcept { return std::bit_cast<std::uint32_t>(v); }

std::uint32_t ftol_low_dword(double x) noexcept
{
    if (x != x) return 0;
    if (x >= 9223372036854775808.0 || x < -9223372036854775808.0) return 0;
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(x));
}
} // namespace

extern "C" std::uint32_t sgn_source_read_x87_control_port() noexcept
{
    return g_x87_control_shadow;
}

extern "C" void sgn_source_write_x87_control_port(std::uint32_t control) noexcept
{
    g_x87_control_shadow = static_cast<std::uint16_t>(control);
}

// state: [6]=scaleX [7]=scaleY [2]=x_low32 [3]=y_low32 [4]=x_f32 [5]=y_f32
// [20]=originX [21]=originY (dword indices).
extern "C" std::uint32_t sgn_source_viewport_424bd0_port(std::uint32_t *state,
                                                         std::uint32_t x_bits,
                                                         std::uint32_t y_bits,
                                                         std::uint16_t *native_call) noexcept
{
    if (native_call != nullptr)
    {
        native_call[1] = g_x87_control_shadow; // entry CW parked at +2
        native_call[2] = 1;                    // finalizer flag at +4
        if (g_x87_control_shadow != native_call[0])
            return 1; // vp_reject_control
    }
    // Masks/precision/tag/TOP admission: always admits on ARM (no x87 state).
    const double x_sum =
        static_cast<double>(std::bit_cast<float>(state[6])) +
        static_cast<double>(std::bit_cast<float>(x_bits));
    const double y_sum =
        static_cast<double>(std::bit_cast<float>(state[7])) +
        static_cast<double>(std::bit_cast<float>(y_bits));
    state[20] = x_bits; // originX raw
    state[21] = y_bits; // originY raw
    const float y_word = f32(y_sum);
    state[2] = ftol_low_dword(x_sum);                       // UNROUNDED X convert
    state[3] = ftol_low_dword(static_cast<double>(y_word)); // ROUNDED Y convert
    state[4] = bits(f32(x_sum));                            // direct float store
    state[5] = bits(y_word);
    return 0;
}
