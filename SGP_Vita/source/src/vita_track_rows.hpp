#pragma once
#include "sgn/retail_world_spatial_producer.hpp"

namespace sgn::retail::detail
{
// One synchronous, observer-free traversal of the 42ABB0 results. The
// source buffers cannot be replaced during this traversal. Read the actual
// DWORDs at their original sites, including after any aliased output store.
// Never carry the view across passes, cameras or frame/scene boundaries.
class VitaTrackRows
{
    using Row = std::array<std::uint32_t, 2>;
    std::span<Row> rows_;
public:
    explicit VitaTrackRows(const WorldSpatialRecords &records)
    {
        const auto bytes = source_world_buffer_bytes(records.source_binding());
        if (reinterpret_cast<std::uintptr_t>(bytes.data()) % alignof(Row))
            throw SourceAllocationError(0x42e430, "source world buffer alignment mismatch");
        rows_ = {reinterpret_cast<Row *>(bytes.data()), bytes.size() / sizeof(Row)};
    }

    Row &at(std::size_t row) const
    {
        if (row >= rows_.size())
            throw SourceAllocationError(0x42e430, "source world buffer index outside owner");
        return rows_[row];
    }

    template<unsigned Lane> std::uint32_t word(std::size_t row) const
    {
        static_assert(Lane < 2);
        return at(row)[Lane];
    }
};

// 42ABB0 writes the same two immutable bank addresses for each appearance
// of a node in different views. Only use this table after the root's
// allocation was admitted in the current call. A key is the full offset in
// that live generation, not a row number or a pointer to mutable PMD data.
class VitaTrackListTokens
{
    struct Address
    {
        std::uint32_t offset{}, token{};
    };
    struct Pair { Address lane[2]; };
    SourceAllocationRef owner_;
    std::array<Pair,1024> pairs_{};
public:
    void bind(const SourceAllocationRef &owner)
    {
        if (owner == owner_) return;
        owner_ = owner;
        pairs_.fill({});
    }

    template<unsigned Lane>
    std::uint32_t resolve(SourceAllocationBank &bank, std::uint16_t first, std::uint32_t offset)
    {
        static_assert(Lane < 2);
        auto &slot = pairs_[(first >> 3) & (pairs_.size() - 1)].lane[Lane];
        if (!slot.token || slot.offset != offset)
            slot = {offset,bank.encode_address(owner_,offset)};
        return slot.token;
    }
};
} // namespace sgn::retail::detail
