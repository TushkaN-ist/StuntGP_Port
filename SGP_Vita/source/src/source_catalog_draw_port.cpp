// MASM x64 -> C port (PS Vita / ARM): source_catalog_draw_x64.asm (4528C6).
// Original: FILD index; FSUBR phase; FMUL 230.4f; FSUBR center; FSTP [dst].
#include <bit>
#include <cstdint>

// PORT-ENTRY catalog
extern "C" void sgn_catalog_coordinate_4528c6_port(const std::uint32_t *args, std::uint32_t *dst) noexcept
{
    const auto index = static_cast<std::int32_t>(args[0]);
    const auto phase = std::bit_cast<float>(args[1]);
    const auto center = std::bit_cast<float>(args[2]);
    constexpr float catalog_spacing = std::bit_cast<float>(0x43666667u);
    const auto stepped = (static_cast<double>(phase) - static_cast<double>(index)) * catalog_spacing;
    *dst = std::bit_cast<std::uint32_t>(static_cast<float>(center - stepped));
}
