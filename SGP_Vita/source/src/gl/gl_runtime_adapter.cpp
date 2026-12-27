// NEW HOST (GL runtime adapter): the pieces of the checked application glue
// that the D3D12 world implements inside its own backend, carried over the
// include-gl shim overlay for the sgn_gl_runtime target. Only this
// translation unit sees the neutral captured-submission types (sgn/
// polygon_submission.hpp), so the pristine GL sources stay shim-free.
// Semantics mirror src/renderer.cpp (image roles), src/material_d3d12.cpp
// (430D40 replacement) and src/material_d3d12_rebind.cpp (the CPU-only
// renderer recreation handoff); source-validation errors stay FormatError,
// renderer infrastructure failures are sgn::GraphicsError. Captures stay
// 6-vertex GL_TRIANGLES (no strips: the NVIDIA 576.02 4-vertex-strip quirk).
#include "sgn/gl/material_gl.hpp"
#include <thread>
#if defined(__VITA__)
#include "vita_race_presenter.hpp"
#endif
#include "sgn/gl/renderer_gl.hpp"
#include "sgn/gl/polygon_reproject.hpp"
#include "sgn/polygon_submission.hpp"
#include "sgn/format_require.hpp"
#include <algorithm>
#include <limits>
#include <unordered_map>

namespace sgn::gl
{
namespace
{
using sgn::format_check::require;

// 1:1 conversion of one neutral captured submission to the GL one: same
// source tick/counters and segment list; each segment keeps its captured
// device frame (commands + initial state) and its immutable GL texture bank.
CapturedSubmissionGL to_gl_submission(const sgn::CapturedPolygonSubmission &submission)
{
    require(submission.segments.size() <= (std::numeric_limits<std::size_t>::max)() / sizeof(SubmissionSegmentGL) &&
                submission.segments.size() <= polygon_gpu_srv_draw_limit,
            "submission segment extent");
    CapturedSubmissionGL out;
    out.source_tick = submission.source_tick;
    out.initial = submission.initial.polygon;
    out.final = submission.final.polygon;
    out.commands = submission.commands;
    out.payload_bytes = submission.payload_bytes;
    out.events = submission.events;
    out.segments.reserve(submission.segments.size());
    for (const auto &segment : submission.segments)
    {
        require(segment.device_frame && segment.textures && segment.device_frame->polygon_commands,
                "null submission segment");
        SubmissionSegmentGL converted;
        converted.frame = segment.device_frame->polygon_commands;
        converted.initial = segment.device_frame->initial.polygon;
        converted.textures = segment.textures;
        out.segments.push_back(std::move(converted));
    }
    return out;
}

// The rebind parity check of material_d3d12_rebind.cpp, on the GL identity.
bool same_creation_for_rebind(const std::optional<PolygonTextureCreationEvidence> &a,
                              const std::optional<PolygonTextureCreationEvidence> &b)
{
    return a.has_value() == b.has_value() &&
           (!a || (a->descriptor_flags == b->descriptor_flags && a->texture_stage == b->texture_stage &&
                   a->transparency_byte == b->transparency_byte));
}
void require_recovery_pixels(const GpuTexture &texture)
{
    require(texture.name != 0 && texture.recovery && texture.format == polygon_profile_format(texture.profile),
            "material recovery requires retained actual packed pixels");
    const auto &pixels = *texture.recovery;
    require(pixels.width > 0 && pixels.height > 0 && pixels.width <= 16384 && pixels.height <= 16384 &&
                pixels.words.size() == std::uint64_t(pixels.width) * pixels.height && polygon_texture_consistent(texture),
            "material recovery image identity/extent differs");
}
} // namespace

bool polygon_texture_consistent(const PolygonGpuTexture &texture) noexcept
{
    if (!texture.name || !texture.recovery || texture.format != polygon_profile_format(texture.profile))
        return false;
    const std::uint64_t scale = texture.scale;
    if (!(scale == 1 || ((scale == 2 || scale == 4) && scale <= texture.profile.upscale)))
        return false;
    return texture.width == texture.recovery->width * scale && texture.height == texture.recovery->height * scale;
}

// ---- neutral submission overloads (the D3D12 renderer's parameter type) ----

std::uint64_t RendererGL::stage_polygon_back(const sgn::CapturedPolygonSubmission &submission, const SdrGammaRamp &ramp)
{
    return stage_polygon_back(to_gl_submission(submission), ramp);
}
std::uint64_t RendererGL::stage_polygon_back_fitted(const sgn::CapturedPolygonSubmission &submission,
                                                    const SdrGammaRamp &ramp)
{
    return stage_polygon_back_fitted(to_gl_submission(submission), ramp);
}
std::uint64_t RendererGL::restage_polygon_front(const sgn::CapturedPolygonSubmission &submission,
                                                const SdrGammaRamp &ramp, bool fit_canvas)
{
    return restage_polygon_front(to_gl_submission(submission), ramp, fit_canvas);
}
void RendererGL::draw_polygon_submission(const sgn::CapturedPolygonSubmission &submission)
{
    draw_polygon_submission(submission, identity_sdr_gamma());
}
void RendererGL::draw_polygon_submission(const sgn::CapturedPolygonSubmission &submission, const SdrGammaRamp &ramp)
{
    auto frame = to_gl_submission(submission);
#if defined(__VITA__)
    if (VitaRacePresenter::submit(std::move(frame), ramp))
        return;
#endif
    draw_polygon_submission(frame, ramp);
}
void RendererGL::present_polygon_submission_transient(const sgn::CapturedPolygonSubmission &submission,
                                                     const SdrGammaRamp &ramp, bool fit_canvas)
{
    present_polygon_submission_transient(to_gl_submission(submission), ramp, fit_canvas);
}
void RendererGL::present_polygon_submission_transient(
    const std::shared_ptr<const sgn::CapturedPolygonSubmission> &submission, const SdrGammaRamp &ramp,
    bool fit_canvas)
{
    require(submission != nullptr, "transient present requires its canonical capture");
    auto frame = to_gl_submission(*submission);
#if defined(__VITA__)
    if (fit_canvas && VitaRacePresenter::submit(std::move(frame), ramp, true))
        return;
#endif
    present_polygon_submission_transient(frame, ramp, fit_canvas);
}
bool RendererGL::present_polygon_reprojected(const std::shared_ptr<const sgn::CapturedPolygonSubmission> &submission,
                                             const sgn::PolygonReprojection &reprojection, const SdrGammaRamp &ramp,
                                             bool /*fit_canvas*/)
{
    require(submission != nullptr, "re-projected present requires its canonical capture");
    // Re-project every segment's captured frame (the CPU form of the D3D12
    // re-projection vertex shader, near-plane clip included) and keep the rest
    // of the submission identical, then present it DIRECTLY: raster + blit +
    // swap. The interpolated frame is ephemeral — staging it into the source's
    // back role (the old stage/flip form here) overwrote the capture cadence's
    // back recipe mid-pass (loading-surfaces "GPU image roles changed outside
    // their actual CPU recipe owner"; the D3D12 transient ring never touches
    // the source's roles either).
    auto moved = std::make_shared<sgn::CapturedPolygonSubmission>(*submission);
    for (auto &segment : moved->segments)
    {
        auto frame = std::make_shared<sgn::CapturedPolygonDeviceFrame>(*segment.device_frame);
        frame->polygon_commands = std::make_shared<const sgn::CapturedPolygonFrame>(
            reproject_polygon_frame(*frame->polygon_commands, reprojection, 0, 0));
        segment.device_frame = std::move(frame);
    }
    draw_polygon_submission(*moved, ramp);
    return true;
}
PolygonSurfaceRoles RendererGL::restore_polygon_surfaces(const sgn::CapturedPolygonSubmission *front,
                                                         const SdrGammaRamp &front_ramp,
                                                         const sgn::CapturedPolygonSubmission *back,
                                                         const SdrGammaRamp &back_ramp)
{
    const auto front_gl = front ? to_gl_submission(*front) : std::optional<CapturedSubmissionGL>{};
    const auto back_gl = back ? to_gl_submission(*back) : std::optional<CapturedSubmissionGL>{};
    return restore_polygon_surfaces(front_gl ? &*front_gl : nullptr, front_ramp, back_gl ? &*back_gl : nullptr,
                                    back_ramp);
}

// ---- MaterialGL: the 430D40 replacement and the renderer recreation handoff ----

// One CPU-only handoff over live bank and one/two retained command recipes
// (the GL counterpart of the D3D12 MaterialDeviceRecovery). GL texture names
// are never retained across the suspension: recovery keeps the literal source
// words and the recorded profile, and the rebind re-uploads each identity.
struct MaterialGL::MaterialRecoveryGL
{
    struct Texture
    {
        std::uint32_t token;
        PolygonTextureFormat format;
        std::optional<PolygonTextureCreationEvidence> creation;
        std::shared_ptr<const PolygonTexturePixels> pixels;
        PolygonTextureProfile profile; // the recorded conversion chain, reused on rebind
    };
    struct Bank
    {
        std::uint64_t epoch;
        std::vector<std::size_t> resources;
    };
    struct Frame
    {
        std::shared_ptr<const sgn::CapturedPolygonSubmission> commands;
        std::vector<std::size_t> segment_banks;
    };
    std::vector<Texture> textures;
    std::vector<Bank> banks;
    std::size_t live_bank{};
    std::vector<Frame> frames;
};

bool MaterialGL::bound_to_renderer(const RendererGL &renderer) const
{
    check_thread();
    return renderer_ == &renderer && !failed_ && !recovery_;
}

void MaterialGL::suspend_renderer_for_recreation(ImmutablePolygonSubmissionRef &displayed)
{
    suspend_renderer_for_recreation(std::span{&displayed, std::size_t(1)});
}
void MaterialGL::suspend_renderer_for_recreation(std::span<ImmutablePolygonSubmissionRef> retained)
{
    suspend_renderer_impl(retained, false);
}
void MaterialGL::suspend_renderer_for_recreation(sgn::SourceMenuMaterialRecovery,
                                                 std::span<ImmutablePolygonSubmissionRef> retained)
{
    suspend_renderer_impl(retained, true);
}

void MaterialGL::suspend_renderer_impl(std::span<ImmutablePolygonSubmissionRef> retained, bool source_menu_history)
{
    check_thread();
    require(renderer_ && !recovery_ && !pending_ && !failed_,
            "unfinished source upload cannot be recovered as a completed frame");
    require(retained.size() == 1 || retained.size() == 2, "material recovery requires one recipe or two surface roles");
    if (!source_menu_history)
        require(resource_entries_ > 0 && !live_->entries.empty(), "material recovery requires a completed bank");
    else
        require((resource_entries_ == 0) == live_->entries.empty(), "source menu recovery has an incomplete empty bank");
    for (const auto &frame : retained)
        if (frame)
        {
            long internal = 0;
            for (const auto &other : retained)
                if (other == frame)
                    ++internal;
            require(frame.use_count() == internal, "release external retained-frame copies before device recreation");
            (void)validate_polygon_submission(*frame);
        }
    validate_polygon_bank(*live_);
    auto next = std::make_shared<MaterialRecoveryGL>();
    next->frames.resize(retained.size());
    std::unordered_map<GLuint, std::size_t> resources; // Temporary nonowning GL-object keys.
    std::unordered_map<const GpuTextureBindings *, std::size_t> banks;
    const auto stage = [&](const std::shared_ptr<const GpuTextureBindings> &old) {
        require(bool(old), "missing retained material bank");
        if (const auto found = banks.find(old.get()); found != banks.end())
            return found->second;
        require(old->epoch <= live_->epoch, "retained frame has a future material epoch");
        if (!source_menu_history)
            require(old->entries.size() == live_->entries.size(),
                    "retained frame has another material extent/lifetime");
        validate_polygon_bank(*old);
        MaterialRecoveryGL::Bank bank{old->epoch, {}};
        bank.resources.reserve(old->entries.size());
        for (std::size_t i = 0; i < old->entries.size(); ++i)
        {
            const auto &entry = old->entries[i];
            if (source_menu_history)
            {
                // SourceMenu's surface adapter owns both recipe cells. Real
                // boot/loading resets change count/tokens without clearing the
                // already displayed image. Validate this backend's issued-token
                // domain and the live GL object, then stage each bank
                // independently in the EXISTING recovery graph.
                require(entry.name != 0 && entry.token != 0 && entry.token < next_token_,
                        "menu recovery token was not issued in this backend lifetime");
            }
            else
            {
                const auto &current = live_->entries[i];
                require(entry.token == current.token && entry.format == current.format &&
                            entry.profile == current.profile &&
                            same_creation_for_rebind(entry.source_creation, current.source_creation),
                        "retained frame belongs to another token/creation layout");
            }
            require_recovery_pixels(entry);
            auto found = resources.find(entry.name);
            if (found == resources.end())
            {
                const auto index = next->textures.size();
                next->textures.push_back({entry.token, entry.format, entry.source_creation, entry.recovery,
                                          entry.profile});
                found = resources.emplace(entry.name, index).first;
            }
            else
            {
                const auto &prior = next->textures[found->second];
                require(prior.token == entry.token && prior.format == entry.format && prior.profile == entry.profile &&
                            prior.pixels == entry.recovery &&
                            same_creation_for_rebind(prior.creation, entry.source_creation),
                        "one GPU resource has conflicting recovery identity");
            }
            bank.resources.push_back(found->second);
        }
        const auto index = next->banks.size();
        next->banks.push_back(std::move(bank));
        banks.emplace(old.get(), index);
        return index;
    };
    next->live_bank = stage(live_);
    for (std::size_t i = 0; i < retained.size(); ++i)
        if (retained[i])
        {
            auto commands = std::make_shared<sgn::CapturedPolygonSubmission>(*retained[i]);
            auto &saved = next->frames[i];
            saved.segment_banks.reserve(commands->segments.size());
            for (auto &segment : commands->segments)
            {
                saved.segment_banks.push_back(stage(segment.textures));
                segment.textures.reset();
            }
            saved.commands = std::move(commands);
        }
    auto unbound = std::make_shared<GpuTextureBindings>();
    unbound->epoch = live_->epoch;
    // Nonthrowing commit only after all recipes/current texture versions are
    // CPU-owned. GL objects of the old bank stay alive through the immutable
    // snapshots; null output cells and live_ release the owners together.
    recovery_ = std::move(next);
    for (auto &frame : retained)
        frame.reset();
    live_ = std::move(unbound);
    renderer_ = nullptr;
}

void MaterialGL::rebind_renderer(RendererGL &next, ImmutablePolygonSubmissionRef &displayed)
{
    (void)rebind_renderer_impl(next, std::span{&displayed, std::size_t(1)}, {});
}
PolygonSurfaceRoles MaterialGL::rebind_renderer(RendererGL &next, std::array<ImmutablePolygonSubmissionRef, 2> &retained,
                                                const std::array<sgn::SdrGammaRamp, 2> &ramps)
{
    return rebind_renderer_impl(next, retained, ramps);
}

PolygonSurfaceRoles MaterialGL::rebind_renderer_impl(RendererGL &next, std::span<ImmutablePolygonSubmissionRef> retained,
                                                     std::span<const sgn::SdrGammaRamp> ramps)
{
    check_thread();
    // TEMP (crash2 diag): the rebind dies with std::out_of_range BEFORE its
    // texture loop (the "rebind tex" trace never prints). Name the stage.
    const char *rebind_stage = "enter";
    struct StageLog
    {
        const char *&stage;
        ~StageLog()
        {
            std::fprintf(stderr, "rebind died at stage: %s\n", stage);
        }
    } stage_log{rebind_stage};
    try
    {
    require(!renderer_ && recovery_ && !pending_ && !failed_, "material rebind requires CPU-only suspension");
    const auto &saved = *recovery_;
    require(retained.size() == saved.frames.size() && (retained.size() == 1 || retained.size() == 2),
            "recovery recipe extent differs");
    require((retained.size() == 1 && ramps.empty()) || (retained.size() == 2 && ramps.size() == 2),
            "recovery surface ramp extent differs");
    for (const auto &frame : retained)
        require(!frame, "recovery destination must not retain old GPU recipes");
    rebind_stage = "pre-loop surface check";
    if (!ramps.empty())
    {
        const auto images = next.polygon_surface_roles();
        require(!images.front_image && !images.back_image, "candidate renderer must have empty surface image roles");
    }
    rebind_stage = "alloc banks";
    std::vector<GpuTexture> resources(saved.textures.size());
    std::vector<std::shared_ptr<GpuTextureBindings>> banks;
    banks.reserve(saved.banks.size());
    for (const auto &bank : saved.banks)
    {
        auto staged = std::make_shared<GpuTextureBindings>();
        staged->epoch = bank.epoch;
        staged->entries.resize(bank.resources.size());
        banks.push_back(std::move(staged));
    }
    rebind_stage = "copy frames";
    std::vector<std::shared_ptr<sgn::CapturedPolygonSubmission>> frames(saved.frames.size());
    for (std::size_t i = 0; i < frames.size(); ++i)
        if (saved.frames[i].commands)
        {
            frames[i] = std::make_shared<sgn::CapturedPolygonSubmission>(*saved.frames[i].commands);
            require(frames[i]->segments.size() == saved.frames[i].segment_banks.size(),
                    "recovery segment extent differs");
        }
    rebind_stage = "upload loop";
    // One existing resource-version graph across CURRENT bank and BOTH roles.
    // Rebuilt with the RECORDED profile, never the current settings: same
    // format, same conversion chain, same literal words.
    for (std::size_t i = 0; i < saved.textures.size(); ++i)
    {
        const auto &old = saved.textures[i];
        const auto &pixels = *old.pixels;
        std::fprintf(stderr, "rebind tex %zu/%zu token=%u %ux%u\n", i, saved.textures.size(), old.token, pixels.width,
                     pixels.height);
        auto texture = next.upload_polygon_texture(old.token, pixels.width, pixels.height, pixels.words, old.profile);
        require(texture.token == old.token && texture.name != 0 && texture.format == old.format &&
                    texture.profile == old.profile,
                "recreated material identity differs");
        texture.source_creation = old.creation;
        texture.recovery = old.pixels;
        resources[i] = std::move(texture);
    }
    rebind_stage = "bank entries";
    for (std::size_t i = 0; i < banks.size(); ++i)
        for (std::size_t j = 0; j < saved.banks[i].resources.size(); ++j)
            banks[i]->entries[j] = resources.at(saved.banks[i].resources[j]);
    rebind_stage = "live bank";
    auto new_live = banks.at(saved.live_bank);
    validate_polygon_bank(*new_live);
    rebind_stage = "frame banks";
    for (std::size_t i = 0; i < frames.size(); ++i)
        if (frames[i])
        {
            for (std::size_t j = 0; j < frames[i]->segments.size(); ++j)
                frames[i]->segments[j].textures = banks.at(saved.frames[i].segment_banks[j]);
            (void)validate_polygon_submission(*frames[i]);
        }
    rebind_stage = "restore surfaces";
    PolygonSurfaceRoles images{};
    if (!ramps.empty())
        images = next.restore_polygon_surfaces(frames[0].get(), ramps[0], frames[1].get(), ramps[1]);
    // GL images have BOTH published or restore threw. Nothing can throw from
    // here: the CPU handoff and every caller recipe cell stay unchanged.
    for (std::size_t i = 0; i < frames.size(); ++i)
        retained[i] = std::move(frames[i]);
    live_ = std::move(new_live);
    renderer_ = &next;
    recovery_.reset();
    return images;
    }
    catch (const std::exception &rebind_error)
    {
        // TEMP (crash2 diag): the rebind must never die silently.
        std::fprintf(stderr, "rebind THREW at stage %s: %s\n", rebind_stage, rebind_error.what());
        throw;
    }
}

void MaterialGL::replace_primary(std::uint32_t slot, retail::PreparedMaterialPixels pixels)
{
    static unsigned logged = 0;
    if (logged < 12)
    {
        ++logged;
        std::fprintf(stderr, "gl replace_primary: slot=%u size=%ux%u words=%zu tid=%llu\n", slot, pixels.width, pixels.height, pixels.words.size(),
                     static_cast<unsigned long long>(std::hash<std::thread::id>{}(std::this_thread::get_id())));
    }

    check_thread();
    require(renderer_ != nullptr, "source replacement cannot run while renderer is suspended");
    require(slot < resource_entries_, "material replacement resource slot is outside its bank");
    const auto token = primary_tokens_[slot];
    const auto found = std::find_if(live_->entries.begin(), live_->entries.end(),
                                    [&](const auto &texture) { return texture.token == token; });
    require(found != live_->entries.end() && found->name != 0, "material replacement primary resource is absent");
    const auto index = static_cast<std::size_t>(found - live_->entries.begin());
    // The destination's SOURCE extent (its retained literal extent), which
    // equals the old GL extent unless its profile scales.
    require(polygon_texture_consistent(*found), "material replacement destination identity is inconsistent");
    require(pixels.width == found->recovery->width && pixels.height == found->recovery->height,
            "material replacement requires matching qualified dimensions");
    require(pixels.words.size() == std::uint64_t(pixels.width) * pixels.height,
            "material replacement pixel count differs from dimensions");
    require(live_->epoch < std::numeric_limits<std::uint64_t>::max(), "material resource epoch exhausted");
    (void)current_transparency(); // 430ED0..430ED8 reads it, but never creates a second destination.
    // Allocate/copy the new bank before touching the GL. Publication below
    // cannot allocate; a failed upload leaves the old epoch and objects intact.
    auto replacement = std::make_shared<GpuTextureBindings>(*live_);
    replacement->epoch = live_->epoch + 1;
    renderer_->note_replacement_profile(found->profile);
    try
    {
        // 430D40 keeps the destination identity: the new version is converted
        // with the destination's RECORDED profile (never the current settings).
        auto texture = renderer_->upload_polygon_texture(token, pixels.width, pixels.height, pixels.words,
                                                         found->profile);
        require(texture.token == token && texture.name != 0 && texture.format == found->format &&
                    texture.profile == found->profile && polygon_texture_consistent(texture),
                "replacement GPU identity/format differs");
        texture.source_creation = found->source_creation;
        replacement->entries[index] = std::move(texture);
        live_ = std::move(replacement);
        // The superseded GL object dies with its last immutable snapshot owner
        // (the synchronous GL presentation keeps no queue-side copies).
    }
    catch (...)
    {
        failed_ = true;
        throw;
    }
}
} // namespace sgn::gl
