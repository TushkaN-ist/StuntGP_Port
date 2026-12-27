#pragma once
#include "sgn/gl/polygon_gl.hpp"
#include "sgn/polygon_reprojection.hpp"

namespace sgn::gl
{
// CPU form of the R33 re-projection vertex shader (polygon_d3d12.cpp
// reprojection_shader): one captured frame with per-vertex slot assignments and
// per-present slot motions in, the re-projected frame out. Vertices whose slot
// is the passthrough index, whose mapping is invalid, or whose slot does not
// move this present pass through unchanged; identity-affine motions marked as
// moving (flag 1 with zero columns) reproduce the captured XYZRHW exactly.
// Near-plane clipping (w2 < base.w_near) is applied by the consumer.
CapturedPolygonFrame reproject_polygon_frame(const CapturedPolygonFrame &frame, const PolygonReprojection &present,
                                             std::uint32_t canvas_width, std::uint32_t canvas_height);
} // namespace sgn::gl
