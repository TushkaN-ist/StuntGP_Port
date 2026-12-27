// MASM x64 -> C port (PS Vita / ARM): source_arcade_score_x64.asm (438759).
// Original: fld [alpha_bits]; fmul 255.0f; FSTCW/OR 0x0C00/FLDCW (rounding
// control = truncation); FISTP qword; return eax (the LOW dword). No clamp.
// FISTP semantics: in-domain values truncate toward zero; a value beyond the
// signed64 domain produces the x87 integer indefinite 0x8000000000000000,
// whose LOW dword is zero. The oracle caught the naive int32 cast returning
// INT32_MIN there — this port reproduces the full FISTP behaviour.
#include <bit>
#include <cstdint>
#include <limits>

extern "C" std::uint32_t source_frontend_sprite_alpha_438759_port(std::uint32_t alpha_bits) noexcept
{
    const auto alpha = std::bit_cast<float>(alpha_bits);
    const auto product = static_cast<double>(alpha) * 255.0;
    std::int64_t truncated;
    if (!(product >= -9223372036854775808.0) || product >= 9223372036854775808.0)
        truncated = std::numeric_limits<std::int64_t>::min(); // the x87 integer indefinite
    else
        truncated = static_cast<std::int64_t>(product); // RC_CHOP: truncate toward zero
    return static_cast<std::uint32_t>(static_cast<std::uint64_t>(truncated));
}
