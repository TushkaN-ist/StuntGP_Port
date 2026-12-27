#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <span>

namespace sgn::retail::detail
{
// A row can be unaligned. Incomplete rows fall back to the original field
// reader, which knows exactly which fields each branch reaches.
template <unsigned Stride> class PmdPolygonRows
{
    const std::uint8_t *data_{};
    std::size_t count_{};

  public:
    PmdPolygonRows() = default;
    PmdPolygonRows(std::span<const std::uint8_t> bytes, std::uint32_t offset)
    {
        if (offset < bytes.size())
        {
            data_ = bytes.data() + offset;
            count_ = (bytes.size() - offset) / Stride;
        }
    }
    const std::uint8_t *row(std::uint32_t index) const
    {
        return index < count_ ? data_ + std::size_t(index) * Stride : nullptr;
    }
};

struct PmdPolygonVisibility
{
    enum Status { incomplete, culled, visible } status{incomplete};
    std::uint16_t first_corner{};
    std::uint32_t flags{}, common{};
};

// Views borrow live storage only for one synchronous part or spatial batch.
// The transformed mask is requested only when the clipped path reaches it.
struct PmdPolygonArrays
{
    PmdPolygonRows<8> headers;
    PmdPolygonRows<2> indices;
    PmdPolygonRows<16> attributes, vertices, normals;

    template <bool Clipped, class Camera, class Masks>
    PmdPolygonVisibility classify(std::uint32_t polygon, const Camera &camera, Masks &&masks) const
    {
        const auto *header = headers.row(polygon);
        if (!header)
            return {};
        std::uint32_t flags;
        std::uint16_t first;
        std::memcpy(&flags, header, 4);
        std::memcpy(&first, header + 6, 2);
        const unsigned corners = Clipped ? flags & 255u : 1u;
        const auto *corner = indices.row(first);
        // The spatial emitter forms the first corner address even on an empty
        // face. A missing row leaves its checked address arithmetic to that path.
        if (!corners)
            return {corner ? PmdPolygonVisibility::culled : PmdPolygonVisibility::incomplete};
        if (!corner || !indices.row(first + corners - 1))
            return {};
        std::uint16_t vertex = 0;
        std::uint32_t common = 63, any = 0;
        for (unsigned i = 0; i < corners; ++i)
        {
            std::uint16_t index;
            std::memcpy(&index, corner + 2 * i, 2);
            const auto *attribute = attributes.row(index);
            if (!attribute)
                return {};
            std::memcpy(&vertex, attribute + 8, 2);
            if constexpr (Clipped)
            {
                const auto *transformed = masks().row(vertex);
                if (!transformed)
                    return {};
                std::uint16_t mask;
                std::memcpy(&mask, transformed + 16, 2);
                common &= mask;
                any |= mask;
            }
        }
        if constexpr (Clipped)
            if (any != 63)
                return {PmdPolygonVisibility::culled};

        const auto *position = vertices.row(vertex);
        if (!position)
            return {};
        if (!(flags & 0x80000000u))
        {
            std::uint16_t index;
            std::memcpy(&index, header + 4, 2);
            const auto *normal = normals.row(index);
            if (!normal)
                return {};
            std::array<float, 3> xyz, direction;
            std::memcpy(xyz.data(), position, sizeof(xyz));
            std::memcpy(direction.data(), normal, sizeof(direction));
            const double z = (double(xyz[2]) - camera.z) * direction[2];
            const double y = (double(xyz[1]) - camera.y) * direction[1];
            const double x = (double(xyz[0]) - camera.x) * direction[0];
            if ((z + y) + x >= 0.0)
                return {PmdPolygonVisibility::culled};
        }
        return {PmdPolygonVisibility::visible, first, flags, common};
    }
};
} // namespace sgn::retail::detail
