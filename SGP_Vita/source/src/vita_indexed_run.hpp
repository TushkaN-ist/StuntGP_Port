#pragma once
#include "gl/vita_fan_cache.hpp"
#include "source_pmd_polygon_visibility.hpp"
#include "vita_gpu_world.hpp"
#include <array>
#include <span>

namespace sgn::vita
{
// The source list has five 32-bit words. Tokens remain opaque until Reader
// checks their owners. No address or PMD view survives a synchronous call.
using IndexedPacket = std::array<std::uint32_t, 5>;

struct FanBatch
{
    std::size_t vertices{}, indices{};
    unsigned base{}; // PC advance for a short fan is still two
};

// 433290/4334C0/4336C0/433C50 share this loop. Binding a texture and changing
// transform are independent events. A transform boundary flushes the draw
// without re-reading the material or changing its UV origin.
template<auto route, class Reader, class Output>
unsigned submit_fans(std::span<const IndexedPacket> packets, Reader &reader, Output &out)
{
    using Route = decltype(route);
    constexpr bool dual = route == Route::multitexture;
    static_assert(dual || route == Route::opaque || route == Route::specular || route == Route::sky);

    FanCache cache;
    FanBatch batch;
    unsigned material = ~0u, visible = 0;
    unsigned attrs = 0, verts = 0;
    retail::detail::PmdPolygonRows<16> attributes;
    retail::detail::PmdPolygonRows<32> positions;
    GeometryInput geometry;
    const void *uv = nullptr;
    bool have_rows = false;

    for (const auto &packet : packets)
    {
        if (!packet[0]) continue;
        ++visible;
        const auto *header = reader.header(packet[0]);
        const unsigned id = header[1], count = header[0];
        const bool different = attrs != packet[2] || verts != packet[3];
        if (different || material == ~0u)
        {
            attrs = packet[2];
            verts = packet[3];
            geometry = reader.geometry(attrs,verts);
            have_rows = false;
        }
        if (material != id || geometry != out.selected())
        {
            if (batch.base) out.draw(batch, false);
            batch = {};
            cache.invalidate();
            out.select(geometry);
            if (material != id)
            {
                material = id;
                out.bind(id);
                uv = nullptr;
            }
        }
        // Generated clip intersections, short fans, and out-of-range data
        // use the original field reader, including its partial-write rules.
        const auto fallback = [&] {
            out.checked(packet, count, batch);
        };
        if (count < 3 || packet[1] == 0x6244a8u || batch.base != batch.vertices ||
            batch.vertices > 65536u - count)
        {
            fallback();
            continue;
        }
        const auto source = reader.corners(packet[1]);
        if (count > source.size()/2)
        {
            fallback();
            continue;
        }
        if (!have_rows)
        {
            attributes = reader.attribute_rows(attrs);
            positions = reader.vertex_rows(verts);
            have_rows = true;
        }
        const auto words = (count - 2) * 3;
        auto *v = out.vertices(batch.vertices, count);
        auto *indices = out.indices(batch.indices, words);
        const auto added = cache.encode(source.data(), count, unsigned(batch.vertices), indices, attrs, verts,
            [&](std::uint16_t attribute, unsigned dest) {
                const auto *a = attributes.row(attribute);
                if (!a) return false;
                std::uint16_t vertex;
                std::memcpy(&vertex, a + 8, 2);
                const auto *p = positions.row(vertex);
                if (!p) return false;
                if constexpr (!dual)
                    if (!uv) uv = out.motion();
                geometry.write<route>(v[dest].words.data(),a,p,vertex,uv);
                return true;
            });
        if (added == ~0u)
        {
            fallback();
            continue;
        }
        batch.vertices += added;
        batch.indices += words;
        batch.base = unsigned(batch.vertices);
    }
    if (batch.base) out.draw(batch, true);
    return visible;
}
}
