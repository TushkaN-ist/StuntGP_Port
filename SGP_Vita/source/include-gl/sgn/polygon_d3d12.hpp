#pragma once
// NEW HOST (GL runtime shim) for sgn/polygon_d3d12.hpp. The GL runtime target
// compiles the shared application glue (polygon_submission*.cpp, capture and
// application sources) against THIS overlay instead of the D3D12 header: the
// neutral types (PolygonDeviceState, PolygonTextureProfile, ... moved to
// sgn/polygon_gpu_types.hpp for the GL preparation) stay byte-identical, and
// only the GPU identity layer is replaced. The GL bank type is
// sgn::gl::GpuTextureBindings: the GL texture NAME is the stable host identity
// (0 = released) and `recovery` keeps the literal A1R5G5B5 source words, the
// same contract as the D3D12 PolygonGpuTexture kept for its COM resource.
#include "sgn/gl/polygon_gl.hpp"
#include "sgn/polygon_command_capture.hpp"
#include "sgn/polygon_gpu_types.hpp"
#include <cstddef>

namespace sgn
{
// NEW HOST descriptor budgets. The D3D12 header derives these from the shader-
// visible heap constants (TIER_1/2, sampler heap/2); the GL runtime fixes the
// same meaning with literal values. polygon_submission_draw_limit
// (polygon_submission.hpp) reads the first constant.
inline constexpr std::size_t polygon_gpu_srv_draw_limit = 100000;
inline constexpr std::size_t polygon_gpu_sampler_pair_limit = 1024;

// The neutral profile format mapping: GL uploads expand/select the storage by
// the same polygon_profile_texture_format decision (renderer_gl.cpp).
constexpr PolygonTextureFormat polygon_profile_format(const PolygonTextureProfile &profile) noexcept
{
    return polygon_profile_texture_format(profile);
}

using PolygonGpuTexture = sgn::gl::GpuTexture;
using PolygonGpuTextures = sgn::gl::GpuTextureBindings;
// A texture whose recorded format, profile, scale and GL object agree (the GL
// analogue of the D3D12 check; definition in src/gl/gl_runtime_adapter.cpp).
bool polygon_texture_consistent(const PolygonGpuTexture &) noexcept;

// NEW R19 host GPU insertion payload. The application glue never inserts one
// on the GL runtime path; the complete type only keeps the shared_ptr members
// of PolygonGpuInsertion well-formed (the D3D12 class lives in the real
// polygon_d3d12.hpp / polygon_d3d12.cpp world).
class PolygonGpuCommand
{
  public:
    virtual ~PolygonGpuCommand() = default;
};
} // namespace sgn
