#pragma once
#include <cstdint>

namespace sgn::retail::detail
{
// A PMD part uses consecutive eight-byte headers. Check the allocation
// identity once per 32 headers. Never retain a PMD pointer, a camera mask,
// an index from the file or a transformed vertex address.
template<class Owner>
struct VitaModelPackets
{
    using Word = std::uint32_t;
    struct Record
    {
        Word header_token, corner_token, corner_offset;
    };
    struct Page
    {
        Owner owner{};
        Word first{}, valid{};
        Record records[32];
    };
    struct Set
    {
        Page pages[3];
        unsigned next{};
    };
    Set sets[64];

    // One run borrows this table with a fixed, already admitted owner.
    // The index is a hint, a full owner comparison is required on a hit.
    struct Run
    {
        VitaModelPackets *cache;
        const Owner &owner;
        Word salt;
        Page *page{};

        Record &lookup(Word header) noexcept
        {
            // Preserve all three low bits, including unaligned headers.
            const Word first = header & ~0xf8u;
            if (!page || page->first != first)
                page = &cache->admit(owner, first, salt);
            const Word index = (header >> 3) & 31u;
            auto &record = page->records[index];
            if (!(page->valid & (1u << index)))
            {
                page->valid |= 1u << index;
                record = {};
            }
            return record;
        }
    };

  private:
    Page &admit(const Owner &owner, Word first, Word salt) noexcept
    {
        auto &set = sets[(salt + (first >> 8)) & 63u];
        for (auto &page : set.pages)
            if (page.first == first && page.valid && page.owner == owner)
                return page;
        auto &page = set.pages[set.next];
        set.next = set.next == 2 ? 0u : set.next + 1u;
        page.first = first;
        page.owner = owner;
        page.valid = 0;
        return page;
    }
};
} // namespace sgn::retail::detail
