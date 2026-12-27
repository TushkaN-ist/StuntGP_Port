#pragma once
// NEW HOST (GL preparation): the OpenGL/GLES2 polygon rasterizer, the GL
// counterpart of sgn::PolygonD3D12. It consumes the same neutral captured
// command frames (sgn::CapturedPolygonFrame) and the same fixed-function
// validation as the D3D12 recorder: every require() check, its order and its
// message match polygon_d3d12.cpp, so a frame that renders on one backend
// renders (or is rejected) identically on the other. The GLSL port of the
// polygon shader reproduces the embedded HLSL text (same unpack, same texture
// stage operations, same alpha comparison, same pixel-center mapping).
//
// Deviations documented for the Vita port (docs/GL-VITA-PORT.md):
//  - alpha-to-coverage and GPU smooth magnification are not implemented; the
//    exact pre-R23 discard path renders (samples == 1 in this backend);
//  - GPU re-projection (R33) is not implemented.
#include "sgn/gl/gl_es2.hpp"
#include "sgn/polygon_command_capture.hpp"
#include "sgn/polygon_gpu_types.hpp"
#include <array>
#include <memory>
#include <optional>
#include <vector>

namespace sgn::gl
{
// GL-side record of one uploaded polygon texture identity. `recovery` keeps
// the literal source words (the same contract as the D3D12 PolygonGpuTexture).
// Compat identity probe: neutral glue (polygon_submission.cpp) compares GPU
// resources by pointer identity (D3D12 ComPtr::Get()). The GL identity is the
// shared owner of one upload, independent of its replaceable recovery pixels.
struct GpuResourceIdentity
{
    std::shared_ptr<const GLuint> identity;
    const void *Get() const noexcept { return identity.get(); }
    explicit operator bool() const noexcept { return static_cast<bool>(identity); }
    bool operator==(const GpuResourceIdentity &) const = default;
};
struct GpuTexture
{
    std::uint32_t token{};
    GLuint name{}; // GL texture object (owned by the creating renderer)
    GpuResourceIdentity resource{}; // retained until the last borrowing snapshot releases this upload
    std::uint32_t width{}, height{};
    std::uint32_t level_count{1};
    PolygonTextureFormat format{PolygonTextureFormat::b5g5r5a1};
    std::optional<PolygonTextureCreationEvidence> source_creation;
    std::shared_ptr<const PolygonTexturePixels> recovery;
    PolygonTextureProfile profile{};
    std::uint8_t scale{1};
};
// Immutable texture bank snapshot (the GL analogue of PolygonGpuTextures).
// Every frame/submission references one bank; the renderer keeps the GL
// objects of a bank alive until every submission using it has presented.
struct GpuTextureBindings
{
    std::uint64_t epoch{};
    std::vector<GpuTexture> entries;
};
using GpuTextureBindingsRef = std::shared_ptr<const GpuTextureBindings>;

// GL-side immutable multi-segment submission (the analogue of
// sgn::CapturedPolygonSubmission without D3D12 handles). Each segment carries
// the same pieces the D3D12 recorder consumes from its device frame: the
// captured commands, the segment's initial polygon device state and its
// texture bank.
struct SubmissionSegmentGL
{
    ImmutablePolygonFrame frame;
    PolygonDeviceState initial;
    GpuTextureBindingsRef textures;
};
struct CapturedSubmissionGL
{
    std::uint64_t source_tick{};
    PolygonDeviceState initial, final;
    std::vector<SubmissionSegmentGL> segments;
    std::size_t commands{}, payload_bytes{}, events{};
};
using ImmutableSubmissionGL = std::shared_ptr<const CapturedSubmissionGL>;

// Fixed-function plan of one device state: a pure function of the state, the
// texture bank, the quality and the canvas extent. Throws the same validation
// errors as the D3D12 recorder (host guards, not source behaviour).
struct FfpSampler
{
    std::uint32_t min_filter{}, mag_filter{}; // GL constants after mapping
    bool mipmaps{};                           // the plan wants the mip chain sampled
    std::uint32_t address_u{}, address_v{};   // GL wrap modes after mapping
    std::uint32_t mip_select{};               // captured D3D7 MIPFILTER word (0/1: level 0, 2: chain)
    bool operator==(const FfpSampler &) const = default;
};
struct FfpPlan
{
    bool z_enable{}, z_write{}, blend_enable{}, specular_enable{}, alpha_enable{};
    std::uint32_t z_func{}, blend_source{}, blend_destination{}, cull{};
    std::uint32_t alpha_ref{}, alpha_func{};
    std::array<std::uint32_t, 24> constants{}; // identical layout to the D3D12 root constants
    std::array<FfpSampler, 2> samplers{};
    std::array<const GpuTexture *, 2> textures{}; // borrow into the caller's bank argument
    bool operator==(const FfpPlan &) const = default;
};
FfpPlan plan_polygon_ffp(const PolygonDeviceState &, const GpuTextureBindings &, const PolygonRasterQuality &,
                         std::uint32_t canvas_width, std::uint32_t canvas_height);

// Executes captured frames. One object per context; all calls on the context
// thread. Renders into the CALLER's bound framebuffer with the viewport the
// caller set (the physical presentation viewport).
class PolygonGL
{
  public:
    explicit PolygonGL(const PolygonRasterQuality &);
    ~PolygonGL();
    PolygonGL(const PolygonGL &) = delete;
    PolygonGL &operator=(const PolygonGL &) = delete;
    void set_raster_quality(const PolygonRasterQuality &);
    const PolygonRasterQuality &raster_quality() const noexcept;
    // Renders one frame. `target_width/height` are the output target extent;
    // retained_canvas, when given, is the frame's captured projection extent
    // (same admission as the D3D12 recorder's retained-canvas mode). In the
    // wide layout (host_wide) a retained frame renders into the extended
    // canvas that fills the whole target, exactly like the D3D12 recorder.
    std::size_t last_draws() const noexcept;
    void render(const CapturedPolygonFrame &, const PolygonDeviceState &initial_state,
                const GpuTextureBindings &, std::uint32_t target_width, std::uint32_t target_height,
                const PolygonLogicalRasterExtent *retained_canvas = nullptr);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace sgn::gl
