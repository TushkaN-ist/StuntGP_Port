#pragma once
// NEW HOST (GL preparation): a CPU software rasterizer of the same D3D7
// fixed-function semantics the GL/D3D12 polygon pipelines implement. It uses
// the same FfpPlan (plan_polygon_ffp) and the same stage operations, so tests
// can compare a live GL frame against this reference without trusting either
// GPU. Coverage uses integer-coordinate pixel centers (the D3D7 convention);
// edge pixels may differ by the hardware top-left rule, so the tests compare
// confident interiors, not boundaries.
#include "sgn/gl/polygon_gl.hpp"
#include <cstdint>
#include <vector>

namespace sgn::gl
{
struct ReferenceSurface
{
    unsigned width{}, height{};
    std::vector<std::uint8_t> rgba;  // bottom-up rows (GL order)
    std::vector<float> depth;        // 1 = far, cleared to 1
};
// Renders one captured frame with the current quality into `out`. `out` must
// already carry the target extent; its pixels are cleared first.
void reference_render_frame(const CapturedPolygonFrame &, const PolygonDeviceState &initial,
                            const GpuTextureBindings &, const PolygonRasterQuality &, unsigned canvas_width,
                            unsigned canvas_height, ReferenceSurface &out);
} // namespace sgn::gl
