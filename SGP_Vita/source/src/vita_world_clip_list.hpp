#pragma once

#include "sgn/source_clip_packet_codec.hpp"
#include "sgn/detail/world_polygon_clip_kernel.hpp"
#include "sgn/race_session.hpp"

namespace sgn::retail::detail
{
// One synchronous 4277B0 traversal. This code is confined to the Vita
// build without opaque-byte provenance, where address_bytes(token) returns
// the same suffix as decode_address followed by known_prefix. A token-table
// growth cannot move a payload. No source allocation is replaced in a list.
class VitaWorldClipList
{
    using Bytes = std::span<const std::uint8_t>;
    using Word = std::uint32_t;
    struct Input
    {
        Word token{};
        Bytes bytes{};
    };
    const std::shared_ptr<RaceSessionPlatform> &platform_;
    SourceAllocationBank &bank_;
    SourceAllocationBank::PacketReader reader_;
    WorldPolygonClipStorage &clip_;
    WorldPolygonPacketPointer::SourceRun run_;
    std::array<Word, 5> *record_{};
    Input attributes_, vertices_;
    std::span<const std::uint16_t> indices_;
    std::span<WorldPolygonHeader> output_headers_;
    std::span<WorldPolygonAttribute> output_attributes_;
    std::span<WorldPolygonVertex> output_vertices_;

    // Clip storage rewinds for every camera. Polygon lengths and therefore
    // offsets vary; cache exact addresses, never the number of corners or
    // any generated vertex bytes. The first store to each lane in EVERY
    // traversal still admits its allocation through encode_address.
    struct OutputTokens
    {
        struct Slot { Word offset{}, token{}; };
        SourceAllocationRef owner;
        std::array<Slot,1024> slots{};
    };
    using Lanes = std::array<OutputTokens,3>;
    static Lanes &tokens()
    {
        static thread_local Lanes lanes;
        return lanes;
    }
    Lanes &cache_ = tokens();
    unsigned admitted_{};

    template <class T> std::span<const T> input(unsigned lane, Input &cached)
    {
        const auto token = (*record_)[lane];
        if (!token)
            throw SourceAllocationError(0x427530, "packet pointer is NULL");
        if (cached.token != token)
        {
            const auto bytes = reader_.bytes(token);
            if (reinterpret_cast<std::uintptr_t>(bytes.data()) % alignof(T))
                throw SourceAllocationError(0x427530, "packet pointer alignment outside typed domain");
            cached = {token, bytes};
        }
        return {reinterpret_cast<const T *>(cached.bytes.data()), cached.bytes.size() / sizeof(T)};
    }

    template<unsigned Lane, class T> Word encode(const SourceClipCurrentPointer &cursor)
    {
        const auto &p = cursor.source_pointer();
        if (p.bank != &bank_ || p.platform.owner_before(platform_) || platform_.owner_before(p.platform))
            throw SourceAllocationError(0x4276c8, "clip pointer belongs to another platform");
        auto &table = cache_[Lane];
        auto &slot = table.slots[(p.byte_offset / sizeof(T)) & (table.slots.size()-1)];
        const bool same = table.owner == p.allocation;
        if ((admitted_ & (1u<<Lane)) && same && slot.token && slot.offset == p.byte_offset)
            return slot.token;
        const auto token = bank_.encode_address(p.allocation, p.byte_offset);
        if (!same)
        {
            table.owner = p.allocation;
            table.slots.fill({});
        }
        slot = {p.byte_offset, token};
        admitted_ |= 1u<<Lane;
        return token;
    }

  public:
    ClipScratch clip_scratch{};

    VitaWorldClipList(const std::shared_ptr<RaceSessionPlatform> &platform, WorldPolygonPacketPointer &first)
        : platform_(platform), bank_(platform->source_allocations()), reader_(bank_), clip_(platform->state().polygon_frame.clip),
          run_(first)
    {
        if (!first.source_bound())
            throw SourceAllocationError(0x4276c8, "packet codec requires raw source records");
        run_.require_source_platform(platform);
    }
    template <class Clip> void visit_clipped(Word count, Clip &&clip)
    {
        // Keep the five words live. This pointer is local to the traversal,
        // which owns a copy of the input packet cursor.
        if (auto records = run_.native_records(count); !records.empty())
        {
            for (auto &record : records)
                if (const auto common = record[4]; common != 63)
                {
                    record_ = &record;
                    clip(common);
                }
            return;
        }
        // A short list must still publish its valid prefix before failing.
        for (; count; --count)
        {
            record_ = run_.native_records(1).data();
            const auto common = mask();
            if (common != 63)
                clip(common);
            run_.advance();
        }
    }
    Word mask() { return (*record_)[4]; }
    Word capture_indices_427543() { return (*record_)[1]; }
    WorldPolygonHeaderRef header()
    {
        Input record;
        const auto headers = input<WorldPolygonHeader>(0, record);
        if (headers.empty())
            throw SourceAllocationError(0x427530, "packet header out of bounds");
        return world_polygon_header_ref(headers.front());
    }
    std::uint16_t index_at_427576(Word token, Word ordinal)
    {
        // The first dereference follows the header count. Defer malformed
        // offsets to the codec to retain the exact 427576 error and site.
        if (!ordinal)
        {
            indices_ = {};
            if (token == 0x6244a8)
                indices_ = clip_.sequential_indices;
            else if (token)
            {
                const auto bytes = reader_.bytes(token);
                if (!(reinterpret_cast<std::uintptr_t>(bytes.data()) % alignof(std::uint16_t)))
                    indices_ = {reinterpret_cast<const std::uint16_t *>(bytes.data()), bytes.size() / 2};
            }
        }
        if (ordinal < indices_.size())
            return indices_[ordinal];
        return SourceClipPacketCodec(platform_, run_.pointer()).index_at_427576(token, ordinal);
    }
    std::span<const std::uint16_t> indices() const { return indices_; }
    WorldPolygonAttributeView attributes() { return input<WorldPolygonAttribute>(2, attributes_); }
    std::span<const WorldPolygonVertex> vertices() { return input<WorldPolygonVertex>(3, vertices_); }
    // These are the list's three fixed output owners. Resolve each lazily at
    // the first actual store. Each polygon still checks the current slice.
    WorldPolygonHeader &output_header(std::size_t index)
    {
        if (output_headers_.empty())
            output_headers_ = clip_.headers.view();
        if (index >= output_headers_.size())
            throw SourceAllocationError(0x42e430, "source world buffer index outside owner");
        return output_headers_[index];
    }
    std::span<WorldPolygonAttribute> output_view(const SourceWorldSpan<WorldPolygonAttribute> &owner)
    {
        if (output_attributes_.empty())
            output_attributes_ = owner.view();
        return output_attributes_;
    }
    std::span<WorldPolygonVertex> output_view(const SourceWorldSpan<WorldPolygonVertex> &owner)
    {
        if (output_vertices_.empty())
            output_vertices_ = owner.view();
        return output_vertices_;
    }
    void reject_427520() { (*record_)[0] = 0; }
    const SourceClipCurrentPointer &publish_output_4276c8()
    {
        // Preserve the live 2,0,1,3 store sequence, including partial stores
        // on failure. The fields below are stable session members, never
        // stored inside the packet/clip allocations that may alias each other.
        const auto &attributes = clip_.attribute_count;
        const auto &header = clip_.header_count;
        (*record_)[2] = encode<0,WorldPolygonAttribute>(attributes);
        const auto &vertices = clip_.vertex_count;
        (*record_)[0] = encode<1,WorldPolygonHeader>(header);
        (*record_)[1] = 0x6244a8;
        (*record_)[3] = encode<2,WorldPolygonVertex>(vertices);
        return header;
    }
};
} // namespace sgn::retail::detail
