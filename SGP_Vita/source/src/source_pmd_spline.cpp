#include "sgn/source_pmd_spline.hpp"
#include <bit>
#include <cstring>
#include <limits>
#include <utility>

namespace sgn::retail
{
SplineView SourcePmdSpline::borrow(const SourcePmdLocation *expected, std::uint32_t site) const
{
    const auto check_identity = [&](SourcePmdLocation actual) {
        if (expected && actual != *expected)
            throw SourceAllocationError(site, "624474 descriptor identity disagrees with the [636448] PMD spline section");
    };
#if SGN_SOURCE_PROVENANCE
    const auto track = model_.track();
    const auto record = track.spline_descriptor(index_);
    check_identity(record.location());
    const auto points = track.spline_point_storage();
    const auto current = track.spline_points(index_);
    SplineDescriptor d;
    d.id = record.field<std::uint32_t>(0).value();
    d.point_count = current.size();
    for (unsigned i = 0; i < d.opaque.size(); ++i)
        d.opaque[i] = record.field<std::uint32_t>(12 + i * 4).value();
    d.length = record.field<float>(24).value();
    d.point_offset = current.location().offset - points.location().offset;
    d.point_index = static_cast<std::uint32_t>(d.point_offset / 16);
    return {d, detail::checked_pmd_bytes(points.owner_, points.offset_, points.length_), 0};
#else
    // The descriptor and its point section share a live PMD. Read both from a
    // single checked allocation during this call. Only the point span escapes.
    const auto file = model_.bytes();
    const auto location = file.location();
    const auto bytes = detail::checked_pmd_bytes(file.owner_, file.offset_, file.length_);
    const auto word = [&](std::uint32_t offset) {
        std::uint32_t value;
        detail::pmd_extent(bytes.size(), offset, sizeof(value));
        std::memcpy(&value, bytes.data() + offset, sizeof(value));
        return value;
    };
    const auto section = [&](std::uint32_t header) {
        const auto start = detail::pmd_add(0x148, word(header));
        const auto length = word(header + 0x94);
        detail::pmd_extent(bytes.size(), start, length);
        return std::pair{start, length};
    };

    if (word(0x18) != 1)
        throw FormatError("PMD track projection requires kind1");
    const auto [table, table_length] = section(0x78);
    constexpr std::uint32_t descriptor_size = 28;
    if (index_ >= table_length / descriptor_size)
        throw FormatError("PMD checked spline descriptor index");
    const auto row = table + index_ * descriptor_size;
    check_identity({location.allocation, detail::pmd_add(location.offset, row)});

    const auto [points, points_length] = section(0x74);
    constexpr std::uint32_t stride = 16;
    if (points_length % stride)
        throw FormatError("PMD checked track section stride");
    std::array<std::uint32_t, 7> words;
    std::memcpy(words.data(), bytes.data() + row, sizeof(words));
    const auto first = detail::pmd_add(location.offset, points);
    const auto offset = words[1] - first;
    if (words[1] < first || offset % stride)
        throw FormatError("PMD relocated pointer has wrong section/alignment");
    const auto length = std::uint64_t{words[2]} * stride;
    if (length > std::numeric_limits<std::uint32_t>::max())
        throw FormatError("PMD projected span overflow");
    detail::pmd_extent(points_length, offset, length);

    const SplineDescriptor descriptor{words[0], offset / stride, words[2], {words[3], words[4], words[5]},
                                      std::bit_cast<float>(words[6]), offset};
    return {descriptor, bytes.subspan(points, points_length), 0};
#endif
}
std::optional<SplineView> SourcePmdSplineSet::view(std::uint32_t index) const
{
    if (index >= size())
        return std::nullopt;
    return SourcePmdSpline(model_, index).borrow();
}
SplineView SourcePmdSplineSet::bound_view(std::uint32_t index, SourcePmdLocation expected, std::uint32_t site) const
{
    return SourcePmdSpline(model_, index).borrow(&expected, site);
}
SplineDescriptor SourcePmdSpline::descriptor() const
{
    return borrow().descriptor;
}
SourcePmdLocation SourcePmdSpline::location() const
{
    return model_.track().spline_descriptor(index_).location();
}
SplinePoint SourcePmdSpline::point(std::uint32_t index) const
{
    return spline_point(borrow(), index);
}
SplineSample SourcePmdSpline::sample(float distance) const
{
    return sample_spline(borrow(), distance);
}
IndexedSplineSample SourcePmdSpline::indexed(float distance) const
{
    return sample_spline_indexed(borrow(), distance);
}
SplineProjection SourcePmdSpline::project(Vec3 position, std::int32_t segment) const
{
    return project_spline(borrow(), position, segment);
}
StartingGrid SourcePmdSpline::grid(const std::array<std::int32_t, 6> &active, std::int32_t global_mode) const
{
    return starting_grid(borrow(), active, global_mode);
}
DistanceStartPlacement SourcePmdSpline::distance_start(float distance) const
{
    return prepare_distance_start(borrow(), distance);
}
RespawnPlacement SourcePmdSpline::respawn(std::int32_t requested_segment, std::span<const float, 128> mask) const
{
    return select_respawn(borrow(), requested_segment, mask);
}
std::optional<SourcePmdSpline> SourcePmdSplineSet::find(std::uint32_t id) const
{
    const auto track = model_.track();
    const auto count = track.spline_count();
    for (std::uint32_t i = 0; i < count; ++i)
        if (track.spline_descriptor(i).field<std::uint32_t>(0).value() == id)
            return SourcePmdSpline(model_, i);
    return std::nullopt;
}
std::array<SourcePmdSpline, 3> SourcePmdSplineSet::ai_routes() const
{
    auto route = [&](std::uint32_t id) {
        auto found = find(id);
        if (!found)
            found = find(1);
        if (!found)
            throw FormatError("source PMD AI route and fallback1 are both absent");
        return *found;
    };
    return {route(3), route(4), route(5)};
}
} // namespace sgn::retail
