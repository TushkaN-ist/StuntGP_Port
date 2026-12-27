#pragma once
// NEW HOST (GL preparation): the OpenGL/GLES2 presentation surface, the GL
// counterpart of the D3D12 sgn::Renderer polygon paths (mesh workbench paths
// are not part of this surface; the game presentation never uses them). The
// image-role model matches the D3D12 one: stage_polygon_back rasterizes one
// immutable submission into a BACK image with the gamma baked in, flip
// exchanges the owners, present_polygon_front copies the FRONT to the window.
// draw_polygon_submission renders and presents in one call (race frames).
//
// One instance per native window; single-threaded (all calls on the creating
// thread, like the D3D12 backend). A PS Vita build supplies an EGL/vitaGL
// context implementation (sgn/gl/gl_context.hpp); this class is windowing
// agnostic.
#if defined(__VITA__)
#include "sgn/gl/vita_gl_compat.hpp" // HANDLE on the Vita host
#endif
#include "sgn/assets.hpp"
#include "sgn/live_scene_geometry.hpp"
#include "sgn/retail_projection.hpp"
#include "sgn/scene.hpp"
#include "sgn/gl/gl_context.hpp"
#include "sgn/gl/polygon_gl.hpp"
#include "sgn/polygon_gpu_types.hpp"
#include "sgn/sdr_gamma.hpp"
#ifdef _WIN32
#include <windows.h>
#endif
#include <array>
#include <filesystem>
#include <memory>
#include <span>
#include <optional>
#include <stdexcept>
#include <string>

namespace sgn
{
struct CapturedPolygonSubmission; // neutral captured submission (polygon_submission.hpp)
struct PolygonReprojection;       // NEW HOST (R33) re-projection present (polygon_reprojection.hpp)
// NEW HOST (GL runtime): the GL shape of the D3D12 renderer's GraphicsError
// (renderer.hpp). `result` keeps the plain uint32 HRESULT spelling; the GL
// backend raises it with 0x8000FFFF for its infrastructure failures and has no
// lost-device code path (context death rebuilds through recreation).
struct GpuDiagnostic
{
    unsigned id{}, severity{};
    std::string message;
};
// Mesh-scene host view shapes (renderer.hpp under the D3D12 build). The GL
// runtime only needs them so the shared entry's signatures compile; the mesh
// methods themselves raise (no GL mesh path in this port).
struct LiveInstanceView
{
    std::span<const std::array<float, 16>> model_to_view;
};
struct View
{
    Vec3 eye, target;
    float near_plane{0.01f}, far_plane{10000};
    Vec3 up{0, 1, 0};
    std::optional<std::array<float, 16>> world_to_view{}, source_projection{};
    struct RetailViewport
    {
        retail::ProjectionParameters projection;
        float clip_far{};
        bool widen_horizontal{true};
    };
    std::optional<RetailViewport> retail_viewport{};
};
class GraphicsError : public std::runtime_error
{
  public:
    std::uint32_t result;
    GraphicsError(std::uint32_t code, const std::string &message) : std::runtime_error(message), result(code) {}
    [[nodiscard]] bool device_lost() const noexcept
    {
        return false;
    }
};
} // namespace sgn

namespace sgn::gl
{
// Same shape as the D3D12 renderer's roles: image ids are stable host handles
// (never GL object names); back may be submitted but not yet presented.
struct PolygonSurfaceRoles
{
    bool active{};
    std::uint64_t front_image{}, back_image{};
    unsigned width{}, height{};
};
enum class PolygonSurfaceFlip
{
    empty_front,
    completed_front
};

struct RendererAdapterInfo
{
    std::uint64_t luid{}, dedicated_video_bytes{}, shared_system_bytes{};
    std::uint32_t vendor_id{}, device_id{};
    bool software{};
    std::string description;
};
struct RendererDeviceInfo
{
    RendererAdapterInfo adapter;
    std::uint32_t rgba8_support{}, a1rgb5_support{}, depth32_support{};
    std::uint32_t feature_level{};
    bool color_target_present{}, depth_target_present{};
};
class RendererGL
{
  public:
    // Host adapter enumeration: GL exposes one software-independent entry via
    // the WGL driver string, so the race-launch adapter report stays shapeful.
    static std::vector<RendererAdapterInfo> enumerate_gl_adapters();
    RendererDeviceInfo device_info() const;
    // Host-glue creation options: the same field shapes the D3D12 renderer's
    // RenderOptions carries; only vsync (and capture_frames by the caller)
    // change GL behaviour, the rest are stored for creation_options().
    struct RenderOptions
    {
        bool debug{}, warp{}, vsync{true};
        bool race_interface{};     // new native controls overlay
        bool capture_frames{};     // GL capture reads the presented frame instead
        unsigned requested_samples{4};
        std::optional<std::uint64_t> adapter_luid;
        bool host_graphics{};      // quality follows host_graphics::Settings at prewarm points
        std::filesystem::path pipeline_state_file;
    };
    // Host snapshot of the presentation state (device_status uses the plain
    // uint32 HRESULT spelling; GL has no lost-device code path).
    struct RendererHostState
    {
        std::uint32_t device_status{};
        bool targets_ready{};
        bool unfenced_submission{};
    };
    // vsync=false requests immediate swaps. On failure constructs nothing and
    // fills `error` (missing GL 2.1+/framebuffer objects, context failure).
    RendererGL(NativeWindow window, bool vsync, std::string *error = nullptr);
    // Host-glue construction (the D3D12 renderer's (HWND, RenderOptions) shape).
    RendererGL(NativeWindow window, const RenderOptions &options, std::string *error = nullptr);
    ~RendererGL();
    RendererGL(const RendererGL &) = delete;
    RendererGL &operator=(const RendererGL &) = delete;
    // False when the platform context factory failed (construction rolled back).
    explicit operator bool() const noexcept { return impl_ != nullptr; }
    // NEW read-only native identity for retained-host startup; no ownership transfer.
    NativeWindow native_window() const noexcept;
    RenderOptions creation_options() const;
    RendererHostState host_state() const;
    // Device-alive probe (the D3D12 renderer's lost-device check); GL has no
    // lost-device path, so this only verifies the renderer object exists.
    void check_health() const;
    // Host diagnostics surface: GL raises infrastructure failures directly
    // (GraphicsError), so the collected list stays empty and collection is a
    // no-op kept for the shared reporting glue.
    void collect_diagnostics();
    const std::vector<GpuDiagnostic> &diagnostics() const;

    void resize(unsigned width, unsigned height); // discards both image roles
    void vsync(bool enabled);
    unsigned width() const noexcept;
    unsigned height() const noexcept;
    std::string version_string() const;

    // Texture identities. Same conversion contract as the D3D12 upload: the
    // profile is decided for a NEW identity (polygon_texture_profile()) and
    // recorded for every later literal-word upload of that identity; recovery
    // keeps the source words and extent; the applied 2D upscale (R28) is
    // recorded as scale.
    PolygonTextureProfile polygon_texture_profile() const;
    GpuTexture upload_polygon_texture(std::uint32_t token, std::uint32_t width, std::uint32_t height,
                                      std::span<const std::uint16_t> a1r5g5b5);
    GpuTexture upload_polygon_texture(std::uint32_t token, std::uint32_t width, std::uint32_t height,
                                      std::span<const std::uint16_t> a1r5g5b5, const PolygonTextureProfile &);
    // 430730 generation: two B5G5R5A1 identities of dimension x dimension with
    // unspecified pixels (zero words retained as the recovery payload).
    std::vector<GpuTexture> generate_polygon_textures(std::uint32_t primary_token, std::uint32_t alternate_token,
                                                      std::uint32_t dimension);
    // The GL record of a replacement identity's shape (prewarm parity hook).
    void note_replacement_profile(const PolygonTextureProfile &) noexcept;

    // Race presentation: rasterize every segment with its bank, apply the
    // exact supplied ramp after all source draws, present. Requires the frames
    // to be projected for the current target size.
    void draw_polygon_submission(const CapturedSubmissionGL &);
    void draw_polygon_submission(const CapturedSubmissionGL &, const SdrGammaRamp &);

    // Image-role model. A staged BACK carries the ramp baked in; the FRONT
    // presents as a plain copy. Empty roles are allowed (cold start).
    std::uint64_t stage_polygon_back(const CapturedSubmissionGL &, const SdrGammaRamp &);
    std::uint64_t stage_polygon_back_fitted(const CapturedSubmissionGL &, const SdrGammaRamp &);
    std::uint64_t restage_polygon_front(const CapturedSubmissionGL &, const SdrGammaRamp &, bool fit_canvas);
    PolygonSurfaceFlip flip_polygon_surfaces();
    bool present_polygon_front();
#if defined(__VITA__)
    bool present_polygon_back();
#endif
    PolygonSurfaceRoles polygon_surface_roles() const;
    // Transactional restoration: produces both candidates, then publishes both.
    // Failure leaves the roles empty.
    PolygonSurfaceRoles restore_polygon_surfaces(const CapturedSubmissionGL *front, const SdrGammaRamp &front_ramp,
                                                 const CapturedSubmissionGL *back, const SdrGammaRamp &back_ramp);
    // GL swaps synchronize; the transient presenter never queues ahead.
    void wait_transient_present_buffer();
    void present_polygon_submission_transient(const CapturedSubmissionGL &, const SdrGammaRamp &, bool fit_canvas);

    // Requires the last present to have been captured (capture option in the
    // constructor... reading is enabled unconditionally in this build) — writes
    // the presented pixels bottom-up BGR TGA, like the retail diagnostics.
    void enable_capture(bool enabled);
    // ---- mesh-scene API: D3D12-only in this port (the GL runtime races
    // through the polygon capture backend); the unified menu never calls
    // these, so they raise rather than silently no-op.
    void load(const Model &model, const AssetStore &assets);
    void load_scene(std::span<const Model> models, const AssetStore &assets);
    unsigned texture_index(unsigned mesh, unsigned local_texture) const;
    Image read_texture(unsigned native_slot);
    void stage_mesh(std::size_t mesh, const LiveGeometry &geometry);
    void draw(const View &view, const std::string &title, const std::string &detail, float dpi);
    void draw_scene(const View &view, std::span<const SceneInstance> instances, std::string_view title,
                    std::string_view detail, float dpi, std::span<const LiveInstanceView> live_views = {});
    // ---- presentation/fence/fullscreen host surface
    std::uint64_t completed_gpu_fence() const;
    std::uint64_t last_submitted_gpu_fence() const noexcept;
    void note_polygon_replacement_profile(const PolygonTextureProfile &) noexcept;
    bool exclusive_fullscreen_supported() const noexcept;
    bool enter_exclusive_fullscreen();
    bool leave_exclusive_fullscreen();
    bool exclusive_fullscreen() const noexcept;
    // Per-present report the host pacing reads (GL: the swap result is binary,
    // counts accumulate per present).
    struct DisplayStatistics
    {
        bool present_ok{}, ok{};
        std::uint32_t last_present{};
        std::uint32_t present_count{}, present_refresh{}, sync_refresh{};
        std::int64_t sync_qpc{};
    };
    DisplayStatistics display_statistics() noexcept;
    bool occluded() const noexcept;
    // Frame-completion waitable (D3D12 fence event). GL presents synchronously
    // inside draw/present calls, so a permanently-signaled manual-reset event
    // keeps the host wait loop's semantics (never blocks on frame completion).
    HANDLE frame_event() const;
    void remove_device_for_test(bool defer_failure = false);
    void inject_debug_error_for_test();
    bool transient_present_ready() noexcept;
    void require_polygon_texture_owner(const GpuTexture &) const;
    void capture(const std::filesystem::path &path);

    void finish();
    // Full host RenderStats shape (main.cpp's reporting reads these fields);
    // GL fills adapter/dimensions/presents/draws/texture bytes honestly and
    // leaves the D3D12-only counters zeroed.
    struct Stats
    {
        std::string adapter;
        unsigned width{}, height{}, samples{}, draws{}, meshes{}, instances{};
        std::uint64_t uploaded_vertex_bytes{}, uploaded_texture_bytes{};
        std::uint64_t live_vertex_bytes{}, live_updates{}, live_buffer_allocations{};
        bool tearing_supported{}, debug_active{};
        std::uint64_t presents{}, debug_errors{}, occluded_presents{};
        std::size_t pending_polygon_uploads{};
        std::uint64_t gamma_presentations{};
        double gpu_ms_last{};
        std::uint32_t supported_samples_mask{}, requested_samples{};
        std::uint64_t graphics_revision{};
        double fxaa_gpu_ms_last{};
        bool fxaa_active{}, alpha_to_coverage_active{}, mipmaps_active{};
        bool smooth_gradients_active{}, texture_edge_fix_active{}, linear_resolve_active{};
        std::uint32_t max_frame_latency{2};
        bool high_precision_textures_active{}, smooth_magnification_active{};
        bool mode_switch_enabled{}, exclusive_fullscreen{};
        unsigned exclusive_width{}, exclusive_height{};
        std::uint32_t exclusive_refresh_numerator{}, exclusive_refresh_denominator{};
        std::uint64_t fullscreen_transitions{}, fullscreen_transition_drops{};
        bool vsync{};
    };
    const Stats &stats() const noexcept;

    // ---- NEW HOST (GL runtime) application-glue surface ----
    // Overloads taking the neutral sgn::CapturedPolygonSubmission (the D3D12
    // renderer's parameter type on the shared capture path). Each converts the
    // segments 1:1 to the GL submission (same frames, GL texture banks) and
    // forwards; definitions live in src/gl/gl_runtime_adapter.cpp.
    std::uint64_t stage_polygon_back(const sgn::CapturedPolygonSubmission &, const SdrGammaRamp &);
    std::uint64_t stage_polygon_back_fitted(const sgn::CapturedPolygonSubmission &, const SdrGammaRamp &);
    std::uint64_t restage_polygon_front(const sgn::CapturedPolygonSubmission &, const SdrGammaRamp &, bool fit_canvas);
    void draw_polygon_submission(const sgn::CapturedPolygonSubmission &);
    void draw_polygon_submission(const sgn::CapturedPolygonSubmission &, const SdrGammaRamp &);
    void present_polygon_submission_transient(const sgn::CapturedPolygonSubmission &, const SdrGammaRamp &,
                                             bool fit_canvas);
    void present_polygon_submission_transient(const std::shared_ptr<const sgn::CapturedPolygonSubmission> &,
                                             const SdrGammaRamp &, bool fit_canvas);
    // NEW HOST (R33 parity) re-projected present: re-projects the canonical
    // capture's frames with the per-present slot motions (CPU form of the
    // polygon_d3d12 re-projection vertex shader), then runs the same stage ->
    // flip -> present surface path a canonical present uses.
    bool present_polygon_reprojected(const std::shared_ptr<const sgn::CapturedPolygonSubmission> &submission,
                                     const sgn::PolygonReprojection &reprojection, const SdrGammaRamp &ramp,
                                     bool fit_canvas);
    PolygonSurfaceRoles restore_polygon_surfaces(const sgn::CapturedPolygonSubmission *front,
                                                 const SdrGammaRamp &front_ramp,
                                                 const sgn::CapturedPolygonSubmission *back,
                                                 const SdrGammaRamp &back_ramp);
    // Mesh-scene texture slots (race overlay replacements through
    // retail::RendererTextureBindings): a separate slot map independent of the
    // polygon bank tokens. append_texture allocates the next slot from the
    // Image's RGBA bytes (the exact A1R5G5B5 inverse of the material
    // replacement path); replace_texture re-uploads the SAME identity with its
    // recorded profile (the R28b rule). Superseded GL objects stay alive until
    // the renderer is destroyed.
    unsigned append_texture(const Image &);
    void replace_texture(unsigned native_slot, const Image &);
    std::array<unsigned, 2> texture_dimensions(unsigned native_slot) const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace sgn::gl
