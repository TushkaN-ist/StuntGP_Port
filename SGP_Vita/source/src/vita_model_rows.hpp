#pragma once
#include <cstdint>
#include <cstring>
#include <span>

namespace sgn::retail::detail
{
// One admitted, non-opaque PMD allocation. No payload is copied. The
// descriptor, active part record and transform pointer may all be rewritten
// during production, so each read is from the original bytes at its source site.
struct VitaModelRows
{
    using Word = std::uint32_t;
    std::span<std::uint8_t> file;

    template <class T> bool field(Word at, Word offset, T &value) const noexcept
    {
        // Check the whole addition before forming a pointer, including the
        // case where an invalid reference wraps a DWORD.
        if (at > file.size() || offset > file.size() - at || sizeof(T) > file.size() - at - offset)
            return false;
        std::memcpy(&value, file.data() + at + offset, sizeof(T));
        return true;
    }

    // The part row has already passed captured_base_part_42b055(). Match
    // pointed_section(8,1,80,0x44) before borrowing the transform. A failed
    // admission falls back to the original location/error path.
    std::span<const std::uint8_t> transform(Word part) const noexcept
    {
        constexpr Word header = 0x148, stride = 80;
        Word raw, base, size;
        if (file.size() < header || !field(part, 8, raw) || !field(0, 0x44, base) ||
            !field(0, 0xd8, size) || base > file.size() - header)
            return {};
        const auto start = base + header;
        if (size > file.size() - start || size < stride || raw < start ||
            raw - start > size - stride || (raw - start) % stride)
            return {};
        return file.subspan(raw, stride);
    }

    // Only XYZ is needed from the final 16-byte vertex. A short span
    // retains the scalar consumer's original partial-write/error behaviour.
    std::span<std::uint8_t> xyz(Word raw, std::uint16_t count) const noexcept
    {
        if (!raw || !count || raw > file.size())
            return {};
        const Word bytes = Word(count) * 16u - 4u;
        return bytes <= file.size() - raw ? file.subspan(raw, bytes) : std::span<std::uint8_t>{};
    }
};
} // namespace sgn::retail::detail
