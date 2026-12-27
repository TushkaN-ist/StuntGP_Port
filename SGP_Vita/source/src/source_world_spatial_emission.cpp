#include "source_pmd_polygon_visibility.hpp"
#include "sgn/source_world_spatial_emission.hpp"
#include "sgn/detail/world_polygon_emission.hpp"
#include "sgn/source_bank_read_memo.hpp"
#include "sgn/host_profiler.hpp"
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
#include "vita_track_rows.hpp"
#endif
#include <array>
#include <cstring>
#include <limits>
#include <utility>

namespace sgn::retail
{
namespace
{
// Source address tokens are append-only and include the allocation generation.
// Keep the two varying packet words for recently drawn track polygons. Both
// locations have already been read before emission; only their address tokens
// are reused. The live polygon, indices and transformed-mask data are reread.
struct TrackTokens
{
    struct Word
    {
        std::uint32_t offset{}, token{};
        std::uint32_t resolve(SourceAllocationBank &bank, const SourceAllocationRef &owner, std::uint32_t at)
        {
            if (token && offset == at)
                return token;
            const auto value = bank.encode_address(owner, at);
            offset = at;
            token = value;
            return value;
        }
        std::uint32_t resolve(SourceAllocationBank &bank, const SourcePmdLocation &location)
        {
            return resolve(bank, location.allocation, location.offset);
        }
    };
    struct Entry { Word header, indices; };
    std::array<Entry, 4096> entries{};
    SourceAllocationRef headers, indices;
    void bind(const SourceAllocationRef &header_owner, const SourceAllocationRef &index_owner)
    {
        if (headers == header_owner && indices == index_owner)
            return;
        entries.fill({});
        headers = header_owner;
        indices = index_owner;
    }
    Entry &at(std::uint32_t header_offset) { return entries[(header_offset >> 3) % entries.size()]; }
};
thread_local TrackTokens recent_track_tokens;

// NEW HOST performance (R30 perf-tick), not recovered behaviour. One Access lives for ONE synchronous
// 429EA0/42A090 invocation on the owner thread. That invocation reads PMD/transformed words, stores
// known DWORDs into the existing packet records and encodes address tokens; it never allocates or
// releases a bank allocation and never stores an opaque transport word. Therefore:
//  - reads go through SourceBankReadMemo (its documented contract, sgn/source_bank_read_memo.hpp): the
//    first access of an allocation performs the full bank admission, later reads return the same span;
//  - `encode` memoizes the LAST location encoded per lane. SourceAllocationBank::encode_address(A,o) is
//    admission (thread, initialized, live A, o <= size: none of which can change during the call) plus
//    find_token/append_token, and tokens are append-only and never erased, so once (A,o) returned t it
//    returns t again with no side effect. The memo returns that same t without repeating the lookup.
//    The attribute base and the transformed cursor are the same location for every record of a call.
struct Access
{
    SourceAllocationBank &bank;
    SourceBankReadMemo memo;
    TrackTokens *track_tokens{};
    struct Encoded
    {
        SourcePmdLocation location;
        std::uint32_t token{};
        bool valid{};
    };
    // Most fields belong to the same track PMD. The transformed vertex
    // allocation is the other frequent reader. Neither changes owners in a run.
    struct Payload {
        SourceAllocationRef allocation;
        std::span<const std::uint8_t> bytes;
    };
    Payload primary{}, secondary{};
    std::span<const std::uint8_t> payload(const SourceAllocationRef &allocation)
    {
        if (primary.bytes.data() && primary.allocation == allocation)
            return primary.bytes;
        if (secondary.bytes.data() && secondary.allocation == allocation)
            return secondary.bytes;
        const auto bytes = memo.whole(allocation);
        (primary.bytes.data() ? secondary : primary) = {allocation, bytes};
        return bytes;
    }
    std::array<Encoded, 4> encoded{}; // one per packet lane kind: header, indices, vertices, attributes
    explicit Access(SourceAllocationBank &b) : bank(b), memo(b) {}
    Access(const Access &) = delete;
    Access &operator=(const Access &) = delete;
    std::uint32_t encode(unsigned lane, const SourcePmdLocation &location)
    {
        auto &e = encoded[lane];
        if (e.valid && e.location == location)
            return e.token;
        const auto token = bank.encode_address(location.allocation, location.offset);
        e = {location, token, true};
        return token;
    }
};
SourcePmdLocation offset(SourcePmdLocation base, std::uint64_t delta, std::uint32_t site)
{
    if (delta > std::numeric_limits<std::uint32_t>::max() - base.offset)
        throw SourceAllocationError(site, "source spatial emission offset leaves host address domain");
    base.offset += static_cast<std::uint32_t>(delta);
    return base;
}
// == bank.bytes(allocation) + this extent test (same site, message and value), through the memo.
template <class T> T read(Access &a, const SourcePmdLocation &location, std::uint32_t site)
{
    const auto bytes = a.payload(location.allocation);
    if (location.offset > bytes.size() || sizeof(T) > bytes.size() - location.offset)
        throw SourceAllocationError(site, "reached source spatial emission field outside allocation");
    T value;
    std::memcpy(&value, bytes.data() + location.offset, sizeof(value));
    return value;
}
// PMD pointer fields contain this allocation's normalized offsets, unlike
// bank address tokens in world packets/lists. Preserve a literal source NULL.
SourcePmdLocation pointed_word(Access &bank, SourcePmdLocation owner, std::uint32_t member, std::uint32_t site)
{
    const auto word = read<std::uint32_t>(bank, offset(owner, member, site), site);
    return word ? SourcePmdLocation{owner.allocation, word} : SourcePmdLocation{};
}
SourcePmdLocation transformed_pointer(Access &a, const WorldPolygonFrame &frame, std::uint32_t site)
{
    const auto &binding = frame.transformed.allocation.source_binding();
    if (binding.bank != &a.bank)
        throw SourceAllocationError(site, "transformed source cursor belongs to another bank");
    // Capture the current61C510, not a reset61C50C projection. No pointed read.
    return offset({binding.allocation, binding.byte_offset}, std::uint64_t(frame.transformed.count) * 32u, site);
}
std::shared_ptr<RaceSessionPlatform> admit_records(SourceAllocationBank &bank, WorldPolygonFrame &frame,
                                                   const WorldSpatialRecords &records, std::uint32_t site)
{
    frame.indexed.require_owner_thread();
    if (!records.source_bound() || records.source_binding().bank != &bank)
        throw SourceAllocationError(site, "spatial emission needs records from the same source bank");
    auto platform = records.source_binding().platform.lock();
    if (!platform)
        throw SourceAllocationError(site, "source spatial record platform expired");
    return platform; // invocation-only lifetime guard, no payload ownership copy
}
SourcePmdLocation polygon_list(Access &a, const WorldSpatialRecords &records, std::uint32_t row)
{
    const auto location = a.bank.decode_address(records.source_word(row, 0)); // lane1 is never read here
    return {location.allocation, location.offset};
}
// A complete XYZ triplet is contiguous in both PMD arrays. Keep the original
// per-field path for a short allocation, including the reverse normal reads.
bool read_xyz(Access &access, const SourcePmdLocation &location, std::array<float, 3> &xyz)
{
    if (location.offset > std::numeric_limits<std::uint32_t>::max() - 8u)
        return false;
    const auto bytes = access.payload(location.allocation);
    if (location.offset > bytes.size() || sizeof(xyz) > bytes.size() - location.offset)
        return false;
    std::memcpy(xyz.data(), bytes.data() + location.offset, sizeof(xyz));
    return true;
}
bool facing(Access &bank, const WorldPolygonFrame &frame, const SourcePmdLocation &vertices, const SourcePmdLocation &normals,
            const SourcePmdLocation &header, std::uint16_t vertex, std::uint32_t flags, bool clipped)
{
    const auto point = offset(vertices, std::uint32_t(vertex) * 16u, clipped ? 0x429fa0u : 0x42a130u);
    // XYZ subtraction is reached even for a two-sided polygon. W is not read.
    std::array<float, 3> position;
    if (!read_xyz(bank, point, position))
    {
        position[0] = read<float>(bank, point, clipped ? 0x429fa6u : 0x42a136u);
        position[1] = read<float>(bank, offset(point, 4, clipped ? 0x429faeu : 0x42a13eu), clipped ? 0x429faeu : 0x42a13eu);
        position[2] = read<float>(bank, offset(point, 8, clipped ? 0x429fb7u : 0x42a147u), clipped ? 0x429fb7u : 0x42a147u);
    }
    if ((flags & 0x80000000u) != 0)
        return true;
    const auto index =
        read<std::uint16_t>(bank, offset(header, 4, clipped ? 0x429fc7u : 0x42a157u), clipped ? 0x429fc7u : 0x42a157u);
    const auto normal = offset(normals, std::uint32_t(index) * 16u, clipped ? 0x429fceu : 0x42a15eu);
    // The source multiplies Z then Y, adds, then multiplies/adds X. Preserve
    // the existing strict PC53/double numeric policy and C0 unordered branch.
    std::array<float, 3> direction;
    if (!read_xyz(bank, normal, direction))
    {
        direction[2] = read<float>(bank, offset(normal, 8, clipped ? 0x429fd0u : 0x42a160u), clipped ? 0x429fd0u : 0x42a160u);
        direction[1] = read<float>(bank, offset(normal, 4, clipped ? 0x429fd5u : 0x42a165u), clipped ? 0x429fd5u : 0x42a165u);
        direction[0] = read<float>(bank, normal, clipped ? 0x429fdcu : 0x42a16cu);
    }
    const auto &camera = frame.model_view.local_camera;
    const double z = (double(position[2]) - camera.z) * direction[2];
    const double y = (double(position[1]) - camera.y) * direction[1];
    const double zy = z + y;
    const double x = (double(position[0]) - camera.x) * direction[0];
    return !(zy + x >= 0.0); // FCOMP46E1EC(+0), FNSTSW C0 includes unordered
}
struct CapturedFields
{
    SourcePmdLocation normals, indices, vertices, attributes;
    SourceTrackPartPointer part; // source register reloaded only after a nonempty batch
    SourcePmdLocation part_location;
};
CapturedFields capture_clipped(Access &bank, const WorldPolygonFrame &frame)
{
    CapturedFields result;
    const auto descriptor = frame.active_track.source_descriptor().location(); // 429EA6, actual61C52C
    result.normals = pointed_word(bank, descriptor, 0x28, 0x429eb0);
    result.indices = pointed_word(bank, descriptor, 0x38, 0x429eb3);
    result.part = frame.active_track_base_part;             // 429EB9, independent61C530
    const auto part = result.part.source_part().location(); // host relocation/lifetime admission at first part read
    result.part_location = part;
    result.vertices = pointed_word(bank, part, 0x30, 0x429ec4);
    result.attributes = pointed_word(bank, part, 0x2c, 0x429ecd);
    return result;
}
CapturedFields capture_inside(Access &bank, const WorldPolygonFrame &frame)
{
    CapturedFields result;
    result.part = frame.active_track_base_part;                                // 42A0A1, before descriptor capture
    const auto descriptor = frame.active_track.source_descriptor().location(); // 42A0B0
    result.normals = pointed_word(bank, descriptor, 0x28, 0x42a0ba);
    result.indices = pointed_word(bank, descriptor, 0x38, 0x42a0bd);
    const auto part = result.part.source_part().location();
    result.part_location = part;
    result.vertices = pointed_word(bank, part, 0x30, 0x42a0c9);
    result.attributes = pointed_word(bank, part, 0x2c, 0x42a0d1);
    return result;
}
// During a synchronous emission without observers, both output allocations
// stay live and only their cursors advance. Reuse the same checked views
// as the model emitter. A diagnostic observer can mutate a binding after
// any lane store, so its path reacquires the record at every instruction.
struct SpatialEmissionCursors : detail::PacketEmissionCursors
{
    using PacketEmissionCursors::PacketEmissionCursors;
    WorldPolygonPacketPointer::SourceRun opaque_run{opaque}, alpha_run{alpha};
    bool opaque_checked{}, alpha_checked{};

    void store(const std::shared_ptr<RaceSessionPlatform> &platform, bool is_alpha, unsigned lane,
               std::uint32_t word, unsigned pc, WorldPacketWriteKind kind)
    {
        if (observer)
        {
            auto &pointer = is_alpha ? alpha : opaque;
            pointer.require_source_platform(platform);
            pointer.store_source_word(lane, word);
            observe(pc, kind, is_alpha, pointer);
            return;
        }
        auto &run = is_alpha ? alpha_run : opaque_run;
        auto &checked = is_alpha ? alpha_checked : opaque_checked;
        if (!checked)
        {
            run.require_source_platform(platform);
            checked = true;
        }
        run.store_source_word(lane, word);
    }
    void advance(bool is_alpha)
    {
        if (observer)
            (is_alpha ? alpha : opaque).advance();
        else
            (is_alpha ? alpha_run : opaque_run).advance();
    }
};
void emit_record(Access &bank, WorldPolygonFrame &frame, const std::shared_ptr<RaceSessionPlatform> &platform,
                 SpatialEmissionCursors &cursors, const SourcePmdLocation &header, const SourcePmdLocation &indices,
                 const SourcePmdLocation &attributes, std::uint32_t flags, std::uint32_t common, bool clipped)
{
    const bool alpha = (flags & 0x40000000u) != 0; // no model/part alpha override for either spatial leaf
    const std::array<std::uint32_t, 5> pc =
        clipped ? (alpha ? std::array<std::uint32_t, 5>{0x42a000, 0x42a005, 0x42a00e, 0x42a014, 0x42a017}
                         : std::array<std::uint32_t, 5>{0x42a025, 0x42a02a, 0x42a033, 0x42a039, 0x42a03c})
                : (alpha ? std::array<std::uint32_t, 5>{0x42a18b, 0x42a193, 0x42a196, 0x42a199, 0}
                         : std::array<std::uint32_t, 5>{0x42a1b1, 0x42a1b3, 0x42a1b6, 0x42a1b9, 0});
    const auto store = [&](unsigned lane, std::uint32_t word, unsigned instruction, WorldPacketWriteKind kind) {
        cursors.store(platform, alpha, lane, word, instruction, kind);
    };
    auto *cached = bank.track_tokens ? &bank.track_tokens->at(header.offset) : nullptr;
    SourcePmdLocation transformed;
    if (!clipped && !alpha)
        transformed = transformed_pointer(bank, frame, 0x42a1ac); // before header store
    store(0, cached ? cached->header.resolve(bank.bank, header) : bank.encode(0, header), pc[0], WorldPacketWriteKind::header);
    if (!clipped && alpha)
        transformed = transformed_pointer(bank, frame, 0x42a18d); // after header, before indices
    store(1, cached ? cached->indices.resolve(bank.bank, indices) : bank.encode(1, indices), pc[1], WorldPacketWriteKind::indices);
    if (clipped)
        transformed = transformed_pointer(bank, frame, alpha ? 0x42a008u : 0x42a02du);
    store(3, bank.encode(2, transformed), pc[2], WorldPacketWriteKind::vertices);
    store(2, bank.encode(3, attributes), pc[3], WorldPacketWriteKind::attributes);
    if (clipped)
        store(4, common, pc[4], WorldPacketWriteKind::inside_mask);
    // Inside retains DWORD+10. Register advance never publishes a global cursor.
    cursors.advance(alpha);
}
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
// Only after emit_record has admitted both invariant packet addresses. Without
// an observer neither the transformed cursor nor the captured attributes can
// change during this invocation. SourceRun still checks the destination before
// each store. Preserve header encoding before admission and corner encoding
// after the header store, including the partial packet if either throws.
template <bool clipped>
void emit_admitted_record(Access &bank, const std::shared_ptr<RaceSessionPlatform> &platform,
                          SpatialEmissionCursors &cursors, const SourceAllocationRef &file,
                          std::uint32_t header, std::uint32_t corner, const detail::PmdPolygonVisibility &decision)
{
    const bool alpha = (decision.flags & 0x40000000u) != 0;
    auto &run = alpha ? cursors.alpha_run : cursors.opaque_run;
    auto &checked = alpha ? cursors.alpha_checked : cursors.opaque_checked;
    auto &cached = bank.track_tokens->at(header);
    const auto header_token = cached.header.resolve(bank.bank, file, header);
    if (!checked)
    {
        run.require_source_platform(platform);
        checked = true;
    }
    auto &record = run.native_records(1).front();
    record[0] = header_token;
    record[1] = cached.indices.resolve(bank.bank, file, corner);
    record[3] = bank.encoded[2].token;
    record[2] = bank.encoded[3].token;
    if constexpr (clipped)
        record[4] = decision.common;
    run.advance();
}
#endif
void emit_clipped_polygon(Access &bank, WorldPolygonFrame &frame, const std::shared_ptr<RaceSessionPlatform> &platform,
                          SpatialEmissionCursors &cursors, const CapturedFields &fields,
                          SourcePmdLocation headers, std::uint16_t polygon)
{
    const auto header = offset(headers, std::uint32_t(polygon) * 8u, 0x429f23);
    const auto first = read<std::uint16_t>(bank, offset(header, 6, 0x429f2b), 0x429f2b);
    const auto indices = offset(fields.indices, std::uint32_t(first) * 2u, 0x429f2f);
    const auto count = read<std::uint32_t>(bank, header, 0x429f32) & 0xffu;
    if (count == 0)
        return; // no corner, transformed-mask, authored-vertex or normal reads
    std::uint32_t common = 0x3f, any = 0;
    // The three arrays keep their owners throughout this polygon. Resolve
    // each at its first source read, then walk byte offsets in the same order.
    struct WordArray
    {
        Access &access;
        const SourceAllocationRef &allocation;
        std::span<const std::uint8_t> bytes{};
        std::uint16_t read_at(std::uint32_t at, std::uint32_t site)
        {
            if (!bytes.data())
                bytes = access.payload(allocation);
            if (at > bytes.size() || sizeof(std::uint16_t) > bytes.size() - at)
                throw SourceAllocationError(site, "reached source spatial emission field outside allocation");
            std::uint16_t value;
            std::memcpy(&value, bytes.data() + at, sizeof(value));
            return value;
        }
    };
    const auto add = [](std::uint32_t base, std::uint32_t delta, std::uint32_t site) {
        if (delta > std::numeric_limits<std::uint32_t>::max() - base)
            throw SourceAllocationError(site, "source spatial emission offset leaves host address domain");
        return base + delta;
    };
    WordArray coordinates{bank, indices.allocation}, attributes{bank, fields.attributes.allocation};
    auto corner = indices.offset;
    auto index = coordinates.read_at(corner, 0x429f55);
    const auto transformed = transformed_pointer(bank, frame, 0x429f58);
    WordArray masks{bank, transformed.allocation};
    std::uint32_t last_vertex_offset;
    for (std::uint32_t i = 0;;)
    {
        const auto attribute = add(fields.attributes.offset, std::uint32_t(index) * 16u, 0x429f61);
        corner = add(corner, 2, 0x429f65);
        last_vertex_offset = add(attribute, 8, 0x429f68);
        const auto vertex = attributes.read_at(last_vertex_offset, 0x429f68);
        const auto mask = masks.read_at(add(transformed.offset, std::uint32_t(vertex) * 32u + 16u, 0x429f6f), 0x429f73);
        any |= mask;
        common &= mask;
        if (++i == count)
            break;
        index = coordinates.read_at(corner, 0x429f55);
    }
    if (any != 0x3f)
        return;
    const auto vertex = attributes.read_at(last_vertex_offset, 0x429f96);
    const auto flags = read<std::uint32_t>(bank, header, 0x429fa2);
    if (!facing(bank, frame, fields.vertices, fields.normals, header, vertex, flags, true))
        return;
    emit_record(bank, frame, platform, cursors, header, indices, fields.attributes, flags, common, true);
}
void emit_inside_polygon(Access &bank, WorldPolygonFrame &frame, const std::shared_ptr<RaceSessionPlatform> &platform,
                         SpatialEmissionCursors &cursors, const CapturedFields &fields,
                         SourcePmdLocation headers, std::uint16_t polygon)
{
    const auto header = offset(headers, std::uint32_t(polygon) * 8u, 0x42a110);
    const auto first = read<std::uint16_t>(bank, offset(header, 6, 0x42a115), 0x42a115);
    const auto indices = offset(fields.indices, std::uint32_t(first) * 2u, 0x42a119);
    // Inside unconditionally follows the first corner, even if header byte0==0.
    const auto coordinate = read<std::uint16_t>(bank, indices, 0x42a11e);
    const auto attribute = offset(fields.attributes, std::uint32_t(coordinate) * 16u, 0x42a124);
    const auto vertex = read<std::uint16_t>(bank, offset(attribute, 8, 0x42a126), 0x42a126);
    const auto flags = read<std::uint32_t>(bank, header, 0x42a132);
    if (!facing(bank, frame, fields.vertices, fields.normals, header, vertex, flags, false))
        return;
    emit_record(bank, frame, platform, cursors, header, indices, fields.attributes, flags, 0, false);
}
template <bool clipped>
void emit_batches(SourceAllocationBank &source_bank, WorldPolygonFrame &frame, const WorldSpatialRecords &records,
                  std::uint32_t count, WorldPacketEmissionObserver *observer)
{
    SGN_PROFILE_SCOPE(clipped ? "emit.clipped_429ea0" : "emit.inside_42a090"); // NEW HOST (R30) marker
    const auto platform = admit_records(source_bank, frame, records, clipped ? 0x429ea0u : 0x42a090u);
    Access bank(source_bank); // NEW HOST (R30): after the unchanged admission, before the first bank read
    if (!observer && count)
        bank.track_tokens = &recent_track_tokens;
    constexpr unsigned pair = clipped ? 0u : 2u;
    // Read-only capture of the existing cursors. Their shared helper publishes
    // alpha then opaque for429EA0, opaque then alpha for42A090 (also count0).
    SpatialEmissionCursors cursors(frame.packets[pair], frame.packets[pair + 1], observer);
    CapturedFields fields;
    std::uint32_t old_count;
    if constexpr (clipped)
    {
        fields = capture_clipped(bank, frame);
        old_count = frame.spatial_batch_count; // 429ED3
    }
    else
    {
        old_count = frame.spatial_batch_count;
        fields = capture_inside(bank, frame); // 42A09A, before PMD reads
    }
    frame.spatial_batch_count = old_count + count; // 429EEA /42A0D9, wrapping; also count0
#if !SGN_SOURCE_PROVENANCE
    std::optional<detail::PmdPolygonArrays> arrays;
    std::optional<detail::PmdPolygonRows<32>> mask_rows;
    const auto masks = [&]() -> const detail::PmdPolygonRows<32> & {
        if (!mask_rows)
        {
            const auto transformed = transformed_pointer(bank, frame, 0x429f58);
            mask_rows.emplace(bank.payload(transformed.allocation), transformed.offset);
        }
        return *mask_rows;
    };
#endif
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
    // Both captures already checked the immutable PMD relocation history
    // and the live generation of 61C530. Only an observer can switch that
    // register or invalidate a binding before this synchronous pass ends.
    std::optional<detail::VitaTrackRows> spatial;
    if (!observer && count)
        spatial.emplace(records);
    std::optional<SourcePmdLocation> previous_headers;
#endif
    for (std::uint32_t row = 0; row < count; ++row)
    {
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
        auto list = [&] {
            if (!spatial)
                return polygon_list(bank, records, row);
            const auto location = source_bank.decode_address(spatial->word<0>(row));
            return SourcePmdLocation{location.allocation, location.offset};
        }();
#else
        auto list = polygon_list(bank, records, row); // one raw lane0 and one decode per batch
#endif
        auto polygon = read<std::uint16_t>(bank, list, clipped ? 0x429f01u : 0x42a0f0u);
        if (polygon == 0xffffu)
            continue; // no header+34 read and no61C530 reload
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
        // The first WORD admitted this allocation and establishes size >= 2.
        // Borrow its span, never a copy of the sequence: an aliased packet
        // store must still be visible on the next iteration.
        const auto list_bytes = observer ? std::span<const std::uint8_t>{} : bank.payload(list.allocation);
#endif
        const auto part =
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
            spatial ? fields.part_location :
#endif
            fields.part.source_part().location();
        const auto headers = pointed_word(bank, part, 0x34, clipped ? 0x429f0eu : 0x42a0fdu);
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
        // The header pointer is live, even when it overlaps a packet store.
        // Only rebuild the five row views when its value actually changed.
        if (!previous_headers || *previous_headers != headers)
        {
            if (spatial)
                previous_headers = headers;
#endif
            if (bank.track_tokens)
                bank.track_tokens->bind(headers.allocation, fields.indices.allocation);
#if !SGN_SOURCE_PROVENANCE
            arrays.reset();
            if (!observer && headers.allocation && fields.indices.allocation == headers.allocation &&
                fields.attributes.allocation == headers.allocation && fields.vertices.allocation == headers.allocation &&
                fields.normals.allocation == headers.allocation)
            {
                const auto file = bank.payload(headers.allocation);
                arrays.emplace(detail::PmdPolygonArrays{{file, headers.offset}, {file, fields.indices.offset},
                    {file, fields.attributes.offset}, {file, fields.vertices.offset}, {file, fields.normals.offset}});
            }
#endif
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
        }
#endif
        do
        {
#if !SGN_SOURCE_PROVENANCE
            const auto decision = arrays ? arrays->classify<clipped>(polygon, frame.model_view.local_camera, masks)
                                         : detail::PmdPolygonVisibility{};
            if (decision.status == detail::PmdPolygonVisibility::visible)
            {
#if defined(__VITA__)
                // classify admitted complete rows in one PMD allocation. Its
                // byte extent bounds both offsets, also on the 32-bit target.
                if (bank.track_tokens && bank.encoded[2].valid && bank.encoded[3].valid)
                    emit_admitted_record<clipped>(bank, platform, cursors, headers.allocation,
                                                 headers.offset + std::uint32_t(polygon) * 8u,
                                                 fields.indices.offset + std::uint32_t(decision.first_corner) * 2u,
                                                 decision);
                else
#endif
                {
                    const auto header = offset(headers, std::uint32_t(polygon) * 8u, clipped ? 0x429f23u : 0x42a110u);
                    const auto indices = offset(fields.indices, std::uint32_t(decision.first_corner) * 2u,
                                                clipped ? 0x429f2fu : 0x42a119u);
                    emit_record(bank, frame, platform, cursors, header, indices, fields.attributes, decision.flags,
                                decision.common, clipped);
                }
            }
            if (decision.status == detail::PmdPolygonVisibility::incomplete)
#endif
            {
                if constexpr (clipped)
                    emit_clipped_polygon(bank, frame, platform, cursors, fields, headers, polygon);
                else
                    emit_inside_polygon(bank, frame, platform, cursors, fields, headers, polygon);
            }
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
            if (!list_bytes.empty() && list_bytes.size() - list.offset >= 4u)
            {
                list.offset += 2;
                std::memcpy(&polygon, list_bytes.data() + list.offset, sizeof(polygon));
            }
            else
#endif
            {
                list = offset(list, 2, clipped ? 0x42a048u : 0x42a1cau);
                polygon = read<std::uint16_t>(bank, list, clipped ? 0x42a04eu : 0x42a1d0u);
            }
        } while (polygon != 0xffffu);
        // Only the held part register is refreshed. Initial normals/indices,
        // authored vertices and coordinates stay captured across all batches.
#if defined(__VITA__) && !SGN_SOURCE_PROVENANCE
        if (!spatial)
#endif
            fields.part = frame.active_track_base_part; // 42A05B /42A1DD
    }
    cursors.publish(clipped ? detail::PacketEmissionPath::spatial_clipped : detail::PacketEmissionPath::spatial_inside,
                    count == 0);
}
} // namespace
void emit_source_world_spatial_clipped_429ea0(SourceAllocationBank &bank, WorldPolygonFrame &frame,
                                              const WorldSpatialRecords &records, std::uint32_t count,
                                              WorldPacketEmissionObserver *observer)
{
    emit_batches<true>(bank, frame, records, count, observer);
}
void emit_source_world_spatial_inside_42a090(SourceAllocationBank &bank, WorldPolygonFrame &frame,
                                             const WorldSpatialRecords &records, std::uint32_t count,
                                             WorldPacketEmissionObserver *observer)
{
    emit_batches<false>(bank, frame, records, count, observer);
}
void emit_source_world_spatial_polygons_42a220(SourceAllocationBank &bank, WorldPolygonFrame &frame,
                                               WorldPacketEmissionObserver *observer)
{
    frame.indexed.require_owner_thread();
    const auto clipped_count = frame.spatial[0].count;
    const auto clipped_base = frame.spatial[0].records; // metadata-only capture of61C518
    emit_source_world_spatial_clipped_429ea0(bank, frame, clipped_base, clipped_count, observer);
    const auto inside_count = frame.spatial[1].count; // fresh42A23B after first complete call
    const auto inside_base = frame.spatial[1].records;
    emit_source_world_spatial_inside_42a090(bank, frame, inside_base, inside_count, observer);
}
} // namespace sgn::retail
