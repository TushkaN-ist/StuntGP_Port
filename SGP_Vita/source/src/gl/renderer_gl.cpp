// Native SceGxm presenter. The shared renderer interface retains its historic C++ names.
#include "sgn/host_graphics_settings.hpp"
#include "vita_race_presenter.hpp"
#include "vita_render_statistics.hpp"
#include "vita_draw_list.hpp"
#define WAIT_RACE_RENDER() VitaRacePresenter::wait()
#include "sgn/gl/renderer_gl.hpp"
#include "sgn/gl/vita_gl_compat.hpp"
#include <chrono>
#include "sgn/gl/polygon_reference.hpp"
#include "sgn/capture_io.hpp"
#include "sgn/format_require.hpp"
#include "sgn/host_texture_processing.hpp"
#include "sgn/host_texture_upscale.hpp"
#include "sgn/host_wide_layout.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <utility>
#include <unordered_map>
#include <vector>
#include <psp2/kernel/sysmem.h>
#include "gxm/textures.inl"

namespace sgn::gl
{
namespace
{
using format_check::require;

// The renderer-side mirror of host_texture_upscale::prepare_polygon_upload
// (its D3D12 home only needed PolygonTexturePixels from polygon_d3d12.hpp; the
// arithmetic is platform independent and reproduced here for the GL backend).
struct UploadImageGL
{
    std::uint32_t width{}, height{};
    std::uint32_t factor{1};
    std::span<const std::uint16_t> words;
    std::shared_ptr<const std::vector<std::uint16_t>> storage;
    std::shared_ptr<const PolygonTexturePixels> source;
};
UploadImageGL prepare_upload_image(std::uint32_t token, std::uint32_t width, std::uint32_t height,
                                   std::span<const std::uint16_t> words, std::uint32_t factor_limit) noexcept
{
    UploadImageGL literal{width, height, 1, words, {}, {}};
    const auto decision = host_texture_upscale::decide(token, width, height, words, factor_limit);
    if (!decision)
        return literal;
    try
    {
        auto source = std::make_shared<PolygonTexturePixels>();
        source->width = width;
        source->height = height;
        source->words.assign(words.begin(), words.end());
        auto storage = host_texture_upscale::upscaled_words(words, width, height, *decision);
        const std::span<const std::uint16_t> upscaled(*storage);
        return {width * decision->factor, height * decision->factor, decision->factor, upscaled, std::move(storage),
                std::move(source)};
    }
    catch (...)
    {
        return literal; // cosmetic feature: never fail an upload over it
    }
}
std::vector<std::uint16_t> rgba_to_a1r5g5b5(const Image &image)
{
    const std::size_t texels = std::size_t(image.width) * image.height;
    require(image.rgba.size() == texels * 4, "scene texture image extent");
    std::vector<std::uint16_t> words(texels);
    for (std::size_t i = 0; i < texels; ++i)
    {
        const auto r = (std::uint32_t(image.rgba[i * 4 + 0]) * 31 + 127) / 255;
        const auto g = (std::uint32_t(image.rgba[i * 4 + 1]) * 31 + 127) / 255;
        const auto b = (std::uint32_t(image.rgba[i * 4 + 2]) * 31 + 127) / 255;
        words[i] = static_cast<std::uint16_t>((image.rgba[i * 4 + 3] ? 0x8000u : 0u) | (r << 10) | (g << 5) | b);
    }
    return words;
}
constexpr auto neutral_race_ramp = [] {
    SdrGammaRamp result{};
    for (unsigned i = 0; i < result.size(); ++i)
        result[i] = static_cast<std::uint16_t>((i % 256) * 255);
    return result;
}();
void write_tga(const std::filesystem::path &path, unsigned width, unsigned height,
               const std::vector<std::uint8_t> &rgba)
{
    // Type 2, 24 bits per pixel, bottom-up BGR (the retail diagnostics format).
    std::vector<std::uint8_t> bgr(rgba.size() / 4 * 3);
    for (std::size_t i = 0, j = 0; i < rgba.size(); i += 4, j += 3)
    {
        bgr[j + 0] = rgba[i + 2];
        bgr[j + 1] = rgba[i + 1];
        bgr[j + 2] = rgba[i + 0];
    }
    std::uint8_t header[18] = {};
    header[2] = 2; // uncompressed true-color
    header[12] = static_cast<std::uint8_t>(width & 0xFF);
    header[13] = static_cast<std::uint8_t>(width >> 8);
    header[14] = static_cast<std::uint8_t>(height & 0xFF);
    header[15] = static_cast<std::uint8_t>(height >> 8);
    header[16] = 24;
    header[17] = 0x20; // GXM reads top row first
    std::ofstream file(path, std::ios::binary);
    require(static_cast<bool>(file), "renderer GXM capture path");
    file.write(reinterpret_cast<const char *>(header), sizeof header);
    file.write(reinterpret_cast<const char *>(bgr.data()),
               static_cast<std::streamsize>(bgr.size()));
    require(static_cast<bool>(file), "renderer GXM capture write");
}
} // namespace

// Once begun, always close the scene, including on shader or stream failure.
template<class Work>
static void scene(gxm::Surface *target, Work work)
{
    gxm::begin_scene(target);
    try { work(); }
    catch (...) { gxm::end_scene(); throw; }
    gxm::end_scene();
}

struct RendererGL::Impl
{
    gxm::Surface *scratch{};
    unsigned target_width = 960, target_height = 544;
    std::uint32_t next_image_id = 1;
    std::unordered_map<std::uint64_t, gxm::Surface *> images;
    std::uint64_t front_image{}, back_image{};
    PolygonRasterQuality quality;
    std::unique_ptr<PolygonGL> polygons;
    std::vector<std::uint8_t> capture_pixels;
    bool capture_enabled = false;
    Stats stats;
    // NEW HOST (GXM runtime) mesh-scene texture slots (RendererTextureBindings).
    // Tokens live in their own domain, disjoint from the material bank tokens
    // (which start at 1 and increment).
    std::unordered_map<unsigned, GpuTexture> scene_textures;
    struct UploadedTexture
    {
        GLuint name;
        std::weak_ptr<const GLuint> owner;
    };
    std::vector<UploadedTexture> uploaded_textures;
    unsigned next_scene_slot = 0;
    std::uint32_t next_scene_token = 0x53474C52u; // 'SGLR'

    NativeWindow native_window_{}; // retained-host identity (read-only)
    RenderOptions creation_options_{};
    mutable HANDLE frame_event_handle{};

    explicit Impl(NativeWindow window, bool vsync, std::string *error, const RenderOptions &options = {})
        : native_window_(window), creation_options_(options)
    {
        if (error) error->clear();
        stats.width = target_width;
        stats.height = target_height;
        stats.vsync = vsync;
        stats.adapter = "PowerVR SGX543MP4+ (SceGxm)";
        host_wide::set_output_size(target_width, target_height);
        polygons = std::make_unique<PolygonGL>(quality);
    }
    ~Impl()
    {
        WAIT_RACE_RENDER();
        polygons.reset();
        reset_roles();
        for (auto &t : uploaded_textures) gxm::retire_texture(t.name);
        gxm::collect_textures(true);
    }
    void reset_roles()
    {
        front_image = back_image = 0;
        if (images.empty() && !scratch) return;
        gxm::finish();
        for (auto &[id, surface] : images) gxm::destroy_surface(surface);
        images.clear();
        if (scratch) gxm::destroy_surface(scratch);
        scratch = nullptr;
    }
    static std::optional<PolygonLogicalRasterExtent> logical_canvas(const CapturedSubmissionGL &submission)
    {
        std::optional<PolygonLogicalRasterExtent> logical;
        for (const auto &segment : submission.segments)
        {
            require(segment.frame != nullptr, "polygon submission segment has no captured frame");
#if defined(__VITA__)
            if (const auto &list = segment.frame->native) {
                if (list->width) return PolygonLogicalRasterExtent{list->width,list->height};
                continue;
            }
#endif
            for (const auto &command : segment.frame->commands)
                if (const auto *draw = std::get_if<CapturedPolygonDraw>(&command))
                {
                    const auto w = draw->viewport.full_width, h = draw->viewport.full_height;
                    require(w > 0 && h > 0 && w <= 16384 && h <= 16384, "submission has invalid logical canvas");
                    const PolygonLogicalRasterExtent next{static_cast<std::uint32_t>(w),
                                                          static_cast<std::uint32_t>(h)};
#if defined(__VITA__)
                    // The Vita polygon planner checks every draw against this
                    // retained canvas during the command walk, before issue.
                    // Avoid a second pass over all of the captured commands.
                    return next;
#else
                    require(!logical || *logical == next, "submission mixes logical canvas extents");
                    logical = next;
#endif
                }
        }
        return logical;
    }

    // Rasterizes every segment (own initial state and bank, like the D3D12
    // segment list) into the CURRENTLY BOUND framebuffer.
    void render_segments(const CapturedSubmissionGL &submission, std::uint32_t canvas_width,
                         std::uint32_t canvas_height, const PolygonLogicalRasterExtent *retained)
    {
        for (const auto &segment : submission.segments)
            polygons->render(*segment.frame, segment.initial, *segment.textures, canvas_width, canvas_height,
                             retained);
        stats.draws += static_cast<unsigned>(submission.segments.size());
    }

    void raster(const CapturedSubmissionGL &submission, bool fit)
    {
        vita::RenderTimer time(vita::render_statistics.raster_us);
        gxm::clear();
        const auto logical = logical_canvas(submission);
        require(!fit || logical.has_value(), "fitted polygon presentation has no logical canvas");
        const bool original = sgn::host_wide::original_4x3();
        const bool original_viewport = creation_options_.host_graphics && original;
        if (logical && (fit || original_viewport || logical->width != target_width || logical->height != target_height))
        {
            // The source can project the original 4:3 image in native framebuffer
            // coordinates. Its recorded dimensions then describe the vertices,
            // while the physical viewport must still follow the authored aspect.
            const auto layout = sgn::host_wide::compute_layout(target_width, target_height, original);
            if (layout.wide() || original_viewport)
            {
                gxm::viewport(static_cast<GLint>(std::lround(layout.output_origin_x)),
                              static_cast<GLint>(std::lround(layout.output_origin_y)),
                              static_cast<GLsizei>(std::lround(layout.canvas_width * layout.pixels_per_unit)),
                              static_cast<GLsizei>(std::lround(layout.canvas_height * layout.pixels_per_unit)));
                render_segments(submission, target_width, target_height, &*logical);
            }
            else
            {
                const float scale = std::min(static_cast<float>(target_width) / logical->width,
                                             static_cast<float>(target_height) / logical->height);
                // D3D12 frame_view parity: the same min-scale fit, no additional
                // quantization (glViewport rounds to integers internally).
                const float fitted_width = static_cast<float>(logical->width) * scale;
                const float fitted_height = static_cast<float>(logical->height) * scale;
                const float x = (static_cast<float>(target_width) - fitted_width) * 0.5f;
                const float y = (static_cast<float>(target_height) - fitted_height) * 0.5f;
                gxm::viewport(static_cast<GLint>(std::lround(x)), static_cast<GLint>(std::lround(y)),
                              static_cast<GLsizei>(std::lround(fitted_width)),
                              static_cast<GLsizei>(std::lround(fitted_height)));
                render_segments(submission, logical->width, logical->height, &*logical);
            }
        }

        else
        {
            gxm::viewport(0, 0, static_cast<GLsizei>(target_width), static_cast<GLsizei>(target_height));
            render_segments(submission, target_width, target_height, nullptr);
        }
        gxm::viewport(0, 0, static_cast<GLsizei>(target_width), static_cast<GLsizei>(target_height));
    }
    void render_frame(const CapturedSubmissionGL &submission, const SdrGammaRamp &ramp,
                      bool fit, gxm::Surface *target)
    {
        static constexpr auto identity = identity_sdr_gamma();
        const bool neutral = ramp == neutral_race_ramp;
        if (neutral || ramp == identity)
        {
            scene(target, [&] {
                raster(submission, fit);
                if (neutral)
                {
                    vita::RenderTimer time(vita::render_statistics.post_us);
                    gxm::neutral();
                }
            });
            return;
        }
        if (!scratch) scratch = gxm::create_surface();
        scene(scratch, [&]{ raster(submission, fit); });
        vita::RenderTimer time(vita::render_statistics.post_us);
        scene(target, [&]{ gxm::blit(scratch, &ramp); });
    }
    void plain_blit_to_default(gxm::Surface *src)
    {
        scene(nullptr, [&]{ gxm::blit(src, nullptr); });
    }
    void present_default()
    {
        if (creation_options_.host_graphics) stats.vsync = host_graphics::current().vsync;
        {
            vita::RenderTimer time(vita::render_statistics.swap_us);
            gxm::present(stats.vsync);
        }
        ++vita::render_statistics.frames;
        VitaRacePresenter::on_present();
        ++stats.presents;
        if (capture_enabled)
        {
            gxm::finish();
            const auto *pixels = gxm::display_pixels();
            capture_pixels.resize(target_width * target_height * 4);
            for (unsigned y = 0; y < target_height; ++y)
                std::memcpy(capture_pixels.data() + y * target_width * 4,
                            pixels + y * gxm::display_pitch(), target_width * 4);
        }
        gxm::collect_textures();
    }
    std::uint64_t produce_image(const CapturedSubmissionGL &submission, const SdrGammaRamp &ramp, bool fit,
                                             std::uint64_t reuse_id = 0)
    {
        WAIT_RACE_RENDER();
        const auto id = reuse_id ? reuse_id : next_image_id++;
        auto &target = images[id];
        if (!target) target = gxm::create_surface();
        render_frame(submission, ramp, fit, target);
        return id;
    }
    GpuTexture upload_texture(std::uint32_t token, std::uint32_t width, std::uint32_t height,
                              std::span<const std::uint16_t> pixels, const PolygonTextureProfile &profile)
    {
        WAIT_RACE_RENDER();
        // Snapshots retain each GL upload independently of the source pixels,
        // which the primary and secondary stages can share.
        std::erase_if(uploaded_textures, [&](const UploadedTexture &texture) {
            if (!texture.owner.expired())
                return false;
            gxm::retire_texture(texture.name);
            return true;
        });
        gxm::collect_textures();
        require(pixels.size() == std::size_t(width) * height && width > 0 && height > 0 && width <= 16384 &&
                    height <= 16384,
                "polygon texture upload extent");
        require(profile.upscale == 1 || profile.upscale == 2 || profile.upscale == 4,
                "polygon texture upscale limit");
        const auto image = prepare_upload_image(token, width, height, pixels, profile.upscale);
        GLuint name = 0;
        try
        {
            const host_texture_processing::Shape shape{profile.edge_fix, false, profile.mipmaps};
            const auto request = host_texture_processing::request_for(shape, image.width, image.height);
            const auto levels = host_texture_processing::prepare(image.width, image.height, image.words, request);
            const auto level_words = [&](std::uint32_t level) -> std::span<const std::uint16_t> {
                if (!levels)
                    return level == 0 ? image.words : std::span<const std::uint16_t>{};
                if (level == 0)
                    return profile.edge_fix && !levels->edge_fixed.empty() ? std::span<const std::uint16_t>(
                                                                                 levels->edge_fixed)
                                                                           : image.words;
                const auto &mips = levels->mips;
                const auto index = level - 1;
                require(index < mips.size(), "polygon texture mip level");
                return mips[index];
            };
            const auto level_count = levels ? static_cast<std::uint32_t>(1 + levels->mips.size()) : 1u;
            name = gxm::upload_words(image.width, image.height, level_count, level_words);
            stats.uploaded_texture_bytes += pixels.size_bytes();
            GpuTexture texture;
            texture.token = token;
            texture.name = name;
            texture.resource.identity = std::make_shared<const GLuint>(name);
            texture.width = image.width;
            texture.height = image.height;
            texture.level_count = level_count;
            texture.format = PolygonTextureFormat::b5g5r5a1;
            texture.profile = profile;
            texture.profile.high_precision = false;
            texture.scale = static_cast<std::uint8_t>(image.factor);
            if (image.source)
                texture.recovery = image.source;
            else
            {
                auto recovery = std::make_shared<PolygonTexturePixels>();
                recovery->width = width;
                recovery->height = height;
                recovery->words.assign(pixels.begin(), pixels.end());
                texture.recovery = std::move(recovery);
            }
            uploaded_textures.push_back({name, texture.resource.identity});
            return texture;
        }
        catch (...)
        {
            if (name)
                gxm::retire_texture(name);
            throw;
        }
    }
};

RendererGL::RendererGL(NativeWindow window, bool vsync, std::string *error)
    : impl_(std::make_unique<Impl>(window, vsync, error))
{
}
RendererGL::RendererGL(NativeWindow window, const RenderOptions &options, std::string *error)
    : impl_(std::make_unique<Impl>(window, options.vsync, error, options))
{
    if (impl_ && options.capture_frames)
        impl_->capture_enabled = true;
}
NativeWindow RendererGL::native_window() const noexcept
{
    return impl_ ? impl_->native_window_ : NativeWindow{};
}
RendererGL::RenderOptions RendererGL::creation_options() const
{
    return impl_ ? impl_->creation_options_ : RenderOptions{};
}
RendererGL::RendererHostState RendererGL::host_state() const
{
    // GL has no lost-device path (context death rebuilds through recreation),
    // so the host state is healthy whenever the renderer object exists.
    return RendererHostState{0u, true, false};
}
void RendererGL::check_health() const
{
    require(bool(impl_), "GXM renderer health check reached a destroyed renderer");
}

static constexpr const char *mesh_unavailable =
    "mesh-scene rendering is not part of the GXM runtime (races render through the polygon capture backend)";
std::vector<RendererAdapterInfo> RendererGL::enumerate_gl_adapters()
{
    RendererAdapterInfo info;
    info.description = "PowerVR SGX543MP4+ (SceGxm)";
    // The original material loader selects its asset roots from this budget.
    // Query once. The native display chain is already resident at this point.
    static const auto budget = [] {
        SceKernelFreeMemorySizeInfo mem{};
        mem.size = sizeof mem;
        if (sceKernelGetFreeMemorySize(&mem) < 0) mem = {};
        return mem;
    }();
    info.dedicated_video_bytes = 3u * gxm::display_pitch() * 544u * 4u + std::max(0, budget.size_cdram);
    info.shared_system_bytes = std::max(0, budget.size_user);
    return {std::move(info)};
}
RendererDeviceInfo RendererGL::device_info() const
{
    RendererDeviceInfo info;
    const auto adapters = enumerate_gl_adapters();
    if (!adapters.empty())
        info.adapter = adapters.front();
    if (impl_ && !impl_->stats.adapter.empty())
        info.adapter.description = impl_->stats.adapter;
    info.color_target_present = bool(impl_);
    info.depth_target_present = bool(impl_);
    return info;
}
void RendererGL::load(const Model &, const AssetStore &)
{
    throw GraphicsError(0x8000FFFFu, mesh_unavailable);
}
void RendererGL::load_scene(std::span<const Model>, const AssetStore &)
{
    throw GraphicsError(0x8000FFFFu, mesh_unavailable);
}
unsigned RendererGL::texture_index(unsigned, unsigned) const
{
    throw GraphicsError(0x8000FFFFu, mesh_unavailable);
}
Image RendererGL::read_texture(unsigned)
{
    throw GraphicsError(0x8000FFFFu, mesh_unavailable);
}
void RendererGL::stage_mesh(std::size_t, const LiveGeometry &)
{
    throw GraphicsError(0x8000FFFFu, mesh_unavailable);
}
void RendererGL::draw(const View &, const std::string &, const std::string &, float)
{
    throw GraphicsError(0x8000FFFFu, mesh_unavailable);
}
void RendererGL::draw_scene(const View &, std::span<const SceneInstance>, std::string_view, std::string_view, float,
                            std::span<const LiveInstanceView>)
{
    throw GraphicsError(0x8000FFFFu, mesh_unavailable);
}
std::uint64_t RendererGL::completed_gpu_fence() const
{
    return 0; // GL presents synchronously with the swap; no fence domain
}
std::uint64_t RendererGL::last_submitted_gpu_fence() const noexcept
{
    return 0;
}
void RendererGL::note_polygon_replacement_profile(const PolygonTextureProfile &) noexcept {}
bool RendererGL::exclusive_fullscreen_supported() const noexcept
{
    return false;
}
bool RendererGL::enter_exclusive_fullscreen()
{
    return false;
}
bool RendererGL::leave_exclusive_fullscreen()
{
    return false;
}
bool RendererGL::exclusive_fullscreen() const noexcept
{
    return false;
}
bool RendererGL::occluded() const noexcept
{
    return false;
}
bool RendererGL::transient_present_ready() noexcept
{
    return true;
}
void RendererGL::require_polygon_texture_owner(const GpuTexture &) const {}
RendererGL::DisplayStatistics RendererGL::display_statistics() noexcept
{
    WAIT_RACE_RENDER();
    DisplayStatistics stats;
    stats.present_ok = true;
    stats.ok = bool(impl_);
    stats.present_count = static_cast<std::uint32_t>(impl_ ? impl_->stats.presents : 0u);
    return stats;
}
void RendererGL::collect_diagnostics() {}
const std::vector<GpuDiagnostic> &RendererGL::diagnostics() const
{
    static const std::vector<GpuDiagnostic> empty;
    return empty;
}
HANDLE RendererGL::frame_event() const
{
    require(bool(impl_), "GXM renderer frame event reached a destroyed renderer");
#if defined(_WIN32)
    if (!impl_->frame_event_handle)
        impl_->frame_event_handle = CreateEventW(nullptr, TRUE, TRUE, nullptr); // manual, always signaled
    return impl_->frame_event_handle;
#else
    return nullptr; // Vita presents synchronously; the host loop needs no waitable
#endif
}
void RendererGL::remove_device_for_test(bool)
{
    throw GraphicsError(0x8000FFFFu, "device removal is a D3D12-only test hook (GL has no lost-device path)");
}
void RendererGL::inject_debug_error_for_test()
{
    throw GraphicsError(0x8000FFFFu, "debug-layer injection is a D3D12-only test hook");
}
RendererGL::~RendererGL() = default;

void RendererGL::resize(unsigned width, unsigned height)
{
    WAIT_RACE_RENDER();
    auto &impl = *impl_;
    require(width > 0 && height > 0 && width <= 16384 && height <= 16384, "renderer GXM resize extent");
    if (impl.target_width == width && impl.target_height == height)
        return;
    impl.target_width = width;
    impl.target_height = height;
    impl.stats.width = width;
    impl.stats.height = height;
    sgn::host_wide::set_output_size(width, height); // wide layout: canvas follows the target aspect
    impl.reset_roles();
}
void RendererGL::vsync(bool enabled)
{
    WAIT_RACE_RENDER();
    impl_->stats.vsync = enabled;
}
unsigned RendererGL::width() const noexcept
{
    return impl_->target_width;
}
unsigned RendererGL::height() const noexcept
{
    return impl_->target_height;
}
std::string RendererGL::version_string() const
{
    WAIT_RACE_RENDER();
    return impl_->stats.adapter;
}

PolygonTextureProfile RendererGL::polygon_texture_profile() const
{
    auto &impl = *impl_;
    PolygonTextureProfile profile;
    profile.edge_fix = impl.quality.texture_edge_fix;
    profile.mipmaps = impl.quality.generate_mipmaps;
    // Desktop GL samples B8G8R8A8 everywhere; ES targets keep the 16-bit path
    // (the upload expands it to RGBA8 with exact bit replication).
#ifndef SGN_GL_ES
    profile.high_precision = impl.quality.high_precision_textures;
#endif
    return profile;
}
GpuTexture RendererGL::upload_polygon_texture(std::uint32_t token, std::uint32_t width, std::uint32_t height,
                                              std::span<const std::uint16_t> a1r5g5b5)
{
    return upload_polygon_texture(token, width, height, a1r5g5b5, polygon_texture_profile());
}
GpuTexture RendererGL::upload_polygon_texture(std::uint32_t token, std::uint32_t width, std::uint32_t height,
                                              std::span<const std::uint16_t> a1r5g5b5,
                                              const PolygonTextureProfile &profile)
{
    return impl_->upload_texture(token, width, height, a1r5g5b5, profile);
}
std::vector<GpuTexture> RendererGL::generate_polygon_textures(std::uint32_t primary_token, std::uint32_t alternate_token,
                                                              std::uint32_t dimension)
{
    require(dimension > 0 && dimension <= 1024, "polygon generated texture dimension");
    auto profile = polygon_texture_profile();
    profile.high_precision = false; // 430730 replacements keep B5G5R5A1 (R28b)
    const auto words = std::vector<std::uint16_t>(std::size_t(dimension) * dimension, 0);
    std::vector<GpuTexture> textures;
    textures.push_back(impl_->upload_texture(primary_token, dimension, dimension, words, profile));
    // D3D12 parity (polygon_d3d12.cpp generate_a1r5g5b5): one resource when the
    // primary and alternate tokens coincide (single-stage material backend).
    if (alternate_token != primary_token)
        textures.push_back(impl_->upload_texture(alternate_token, dimension, dimension, words, profile));
    return textures;
}
void RendererGL::note_replacement_profile(const PolygonTextureProfile &) noexcept {}

void RendererGL::draw_polygon_submission(const CapturedSubmissionGL &submission)
{
    draw_polygon_submission(submission, identity_sdr_gamma());
}
void RendererGL::draw_polygon_submission(const CapturedSubmissionGL &submission, const SdrGammaRamp &ramp)
{
    present_polygon_submission_transient(submission, ramp, false);
}
std::uint64_t RendererGL::stage_polygon_back(const CapturedSubmissionGL &submission, const SdrGammaRamp &ramp)
{
    const auto id = impl_->produce_image(submission, ramp, false, impl_->back_image);
    impl_->back_image = id;
    return id;
}
std::uint64_t RendererGL::stage_polygon_back_fitted(const CapturedSubmissionGL &submission, const SdrGammaRamp &ramp)
{
    const auto id = impl_->produce_image(submission, ramp, true, impl_->back_image);
    impl_->back_image = id;
    return id;
}
std::uint64_t RendererGL::restage_polygon_front(const CapturedSubmissionGL &submission, const SdrGammaRamp &ramp,
                                                bool fit_canvas)
{
    // D3D12 parity (Renderer::restage_polygon_front): the rasterized image
    // REPLACES the front role; the returned identity is the new front image.
    // VITA STUNTGP PORT: re-raster in place. The old path created a fresh
    // full-size image (texture + depth + rendertarget) per presented frame
    // and purged the previous one a loop later - a ~4 MiB CDRAM churn and
    // queue stall per frame. The reuse path repaints the kept surface.
    const auto id = impl_->produce_image(submission, ramp, fit_canvas, impl_->front_image);
    impl_->front_image = id;
    return id;
}
PolygonSurfaceFlip RendererGL::flip_polygon_surfaces()
{
    auto &impl = *impl_;
    if (!impl.back_image)
        return PolygonSurfaceFlip::empty_front;
    // D3D12 parity: an owner EXCHANGE. The staged back becomes the front and
    // the previous front becomes the back target of the next stage (the two
    // role surfaces ping-pong; no owner is discarded).
    std::swap(impl.front_image, impl.back_image);
    return PolygonSurfaceFlip::completed_front;
}
bool RendererGL::present_polygon_front()
{
    WAIT_RACE_RENDER();
    auto &impl = *impl_;
    if (!impl.front_image)
        return false;
    const auto &surface = impl.images.at(impl.front_image);
    impl.plain_blit_to_default(surface);
    impl.present_default();
    return true;
}
#if defined(__VITA__)
bool RendererGL::present_polygon_back()
{
    WAIT_RACE_RENDER();
    auto &impl = *impl_;
    if (!impl.back_image)
        return false;
    impl.plain_blit_to_default(impl.images.at(impl.back_image));
    impl.present_default();
    return true;
}
#endif
PolygonSurfaceRoles RendererGL::polygon_surface_roles() const
{
    auto &impl = *impl_;
    PolygonSurfaceRoles roles;
    roles.active = impl.front_image != 0 || impl.back_image != 0;
    roles.front_image = impl.front_image;
    roles.back_image = impl.back_image;
    roles.width = impl.target_width;
    roles.height = impl.target_height;
    return roles;
}
PolygonSurfaceRoles RendererGL::restore_polygon_surfaces(const CapturedSubmissionGL *front, const SdrGammaRamp &front_ramp,
                                                         const CapturedSubmissionGL *back,
                                                         const SdrGammaRamp &back_ramp)
{
    auto &impl = *impl_;
    require(!impl.front_image && !impl.back_image, "renderer GXM restore requires empty image roles");
    PolygonSurfaceRoles roles;
    roles.active = true;
    roles.front_image = front ? impl_->produce_image(*front, front_ramp, false) : 0;
    roles.back_image = back ? impl_->produce_image(*back, back_ramp, false) : 0;
    roles.width = impl.target_width;
    roles.height = impl.target_height;
    impl.front_image = roles.front_image;
    impl.back_image = roles.back_image;
    return roles;
}
void RendererGL::wait_transient_present_buffer() {}
void RendererGL::present_polygon_submission_transient(const CapturedSubmissionGL &submission,
                                                      const SdrGammaRamp &ramp, bool fit_canvas)
{
    if (!VitaRacePresenter::on_worker_thread()) VitaRacePresenter::wait();
    impl_->render_frame(submission, ramp, fit_canvas, nullptr);
    impl_->present_default();
}
void RendererGL::enable_capture(bool enabled)
{
    WAIT_RACE_RENDER();
    impl_->capture_enabled = enabled;
}
void RendererGL::capture(const std::filesystem::path &path)
{
    WAIT_RACE_RENDER();
    auto &impl = *impl_;
    require(impl.capture_enabled, "renderer GXM capture requires enable_capture");
    require(!impl.capture_pixels.empty(), "renderer GXM capture requires a presented frame");
    write_tga(path, impl.target_width, impl.target_height, impl.capture_pixels);
}

void RendererGL::finish()
{
    WAIT_RACE_RENDER();
    gxm::finish();
}
const RendererGL::Stats &RendererGL::stats() const noexcept
{
    WAIT_RACE_RENDER();
    return impl_->stats;
}

unsigned RendererGL::append_texture(const Image &image)
{
    auto &impl = *impl_;
    require(image.width > 0 && image.height > 0, "scene texture image extent");
    const auto words = rgba_to_a1r5g5b5(image);
    // A NEW identity takes the renderer profile at this safe point (the R28b
    // new-identity rule, the same as a material bank upload).
    auto texture = impl_->upload_texture(impl.next_scene_token++, image.width, image.height, words,
                                         polygon_texture_profile());
    const auto slot = impl.next_scene_slot++;
    impl.scene_textures.emplace(slot, std::move(texture));
    return slot;
}

void RendererGL::replace_texture(unsigned native_slot, const Image &image)
{
    auto &impl = *impl_;
    const auto found = impl.scene_textures.find(native_slot);
    require(found != impl.scene_textures.end() && found->second.recovery && image.width > 0 && image.height > 0,
            "scene texture replacement slot/extent");
    // The recovered replacement guard is width-exact; an unequal height is a
    // separate driver-evidence boundary (same admission as the material path).
    require(image.width == found->second.recovery->width && image.height == found->second.recovery->height,
            "scene texture replacement requires matching qualified dimensions");
    const auto words = rgba_to_a1r5g5b5(image);
    // A replacement of an existing identity keeps its recorded profile (R28b).
    auto texture = impl_->upload_texture(found->second.token, image.width, image.height, words, found->second.profile);
    impl.scene_textures.at(native_slot) = std::move(texture);
}

std::array<unsigned, 2> RendererGL::texture_dimensions(unsigned native_slot) const
{
    auto &impl = *impl_;
    const auto found = impl.scene_textures.find(native_slot);
    require(found != impl.scene_textures.end(), "scene texture slot is not allocated");
    return {found->second.width, found->second.height};
}
} // namespace sgn::gl
