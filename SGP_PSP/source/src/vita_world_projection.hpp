#pragma once
#include "sgn/retail_world_polygons.hpp"
#include <bit>
#include <cmath>

namespace sgn::retail::detail
{
// 429A40 regular Vita path, shared by indexed vertices and both linear
// spans. Preserve each scalar binary32 operation, including the division.
inline bool project_vita_regular(WorldPolygonVertex &point, const ViewportState &view) noexcept
{
    auto &v = point.words;
    const float x = std::bit_cast<float>(v[0]), y = std::bit_cast<float>(v[1]), depth = std::bit_cast<float>(v[7]);
    if (!(depth >= 0.f && std::isfinite(depth) && std::isfinite(x) && std::isfinite(y)))
        return false;
    const float inv = 1.f / (depth + 1.f);
    v[0] = std::bit_cast<std::uint32_t>(x * inv * view.scale_x + view.center_x);
    v[1] = std::bit_cast<std::uint32_t>(y * inv * view.scale_y + view.center_y);
    v[7] = std::bit_cast<std::uint32_t>(inv * 32.f);
    return true;
}
} // namespace sgn::retail::detail
