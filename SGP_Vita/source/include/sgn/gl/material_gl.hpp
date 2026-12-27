#pragma once
// NEW HOST (GL preparation): the GL material/font backends, the counterparts
// of sgn::MaterialD3D12 / sgn::FontMaterialD3D12Target behind the same neutral
// interfaces (retail::MaterialTextureBackend, retail::FontAtlasUploadTarget).
// Token policy, transparency cursor bookkeeping, resource-entry limits and the
// creation-evidence bytes mirror the D3D12 adapter.
#include "sgn/gl/renderer_gl.hpp"
#include "sgn/retail_font_resources.hpp"
#include "sgn/retail_world_material_loading.hpp"
#include <array>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <thread>
#include <vector>

namespace sgn
{
struct CapturedPolygonSubmission; // neutral captured submission (polygon_submission.hpp)
// NEW explicit recovery of cold-menu front/back across real loader resets.
// (The D3D12 material header defines the same tag; the GL runtime target sees
// it from here, so both worlds share one spelling for the shared glue.)
struct SourceMenuMaterialRecovery
{
};
} // namespace sgn

namespace sgn::gl
{
// Sole transparency-byte owner (same contract as MaterialTransparencyStorage).
struct MaterialTransparencyStorageGL
{
    std::array<std::uint8_t, 255> bytes{};
    std::optional<std::uint32_t> cursor;
};
// NEW HOST (GL runtime): the neutral captured submission as seen from the GL
// adapter. The glue's sgn::ImmutablePolygonSubmission is the SAME type; the
// distinct alias name only keeps this header free of the submission include.
using ImmutablePolygonSubmissionRef = std::shared_ptr<const sgn::CapturedPolygonSubmission>;

// NEW HOST (GL runtime): not `final` — the shim overlay defines the glue's
// sgn::MaterialD3D12 name as a derived type with inherited constructors (the
// shared headers forward-declare `class MaterialD3D12;`, which forbids a plain
// alias). No member or override changes.
class MaterialGL : public retail::MaterialTextureBackend
{
  public:
    MaterialGL(RendererGL &, MaterialTransparencyStorageGL &, bool separate_stage_surfaces,
               std::uint64_t first_resource_epoch = 1);
    MaterialGL(const MaterialGL &) = delete;
    MaterialGL &operator=(const MaterialGL &) = delete;
    void release_all() override;
    std::uint8_t &current_transparency() override;
    void begin_pending_record(std::uint32_t motion_index) override;
    retail::CompletedMaterialUpload upload(retail::PreparedMaterialPixels) override;
    retail::CompletedMaterialUpload generate(std::uint32_t dimension) override;
    // 4325E0 font domain: one 256x256 primary destination; returns the token.
    std::uint32_t upload_font_primary(retail::PreparedMaterialPixels);
    void require_font_upload_ready() const;
    void reset_transparency_430690();
    const MaterialTransparencyStorageGL &source_transparency_storage() const & { return transparency_; }
    std::shared_ptr<const GpuTextureBindings> bindings_snapshot() const;
    void dump_bank(const char *tag) const;
    std::uint64_t resource_epoch() const { return live_ ? live_->epoch : 0; }
    std::uint32_t resource_entries() const { return resource_entries_; }
    std::uint32_t resource_primary_token(std::uint32_t slot) const
    {
        return slot < 255 ? primary_tokens_[slot] : 0;
    }
    // ---- NEW HOST (GL runtime) application glue (src/gl/gl_runtime_adapter.cpp);
    // the semantics mirror material_d3d12.cpp / material_d3d12_rebind.cpp. ----
    // 430D40 slot replacement: re-uploads the recorded identity (same token and
    // recorded profile) into a bumped-epoch copy of the live bank; recovery
    // words stay literal, earlier snapshots keep their objects.
    void replace_primary(std::uint32_t slot, retail::PreparedMaterialPixels);
    // Host lifetime operations, not source reset/reload/replacement.
    bool bound_to_renderer(const RendererGL &) const;
    void suspend_renderer_for_recreation(ImmutablePolygonSubmissionRef &displayed);
    void rebind_renderer(RendererGL &, ImmutablePolygonSubmissionRef &displayed);
    void suspend_renderer_for_recreation(std::span<ImmutablePolygonSubmissionRef>);
    void suspend_renderer_for_recreation(sgn::SourceMenuMaterialRecovery, std::span<ImmutablePolygonSubmissionRef>);
    PolygonSurfaceRoles rebind_renderer(RendererGL &, std::array<ImmutablePolygonSubmissionRef, 2> &,
                                        const std::array<sgn::SdrGammaRamp, 2> &);

  private:
    RendererGL *renderer_;
    MaterialTransparencyStorageGL &transparency_;
    const bool separate_stage_surfaces_;
    std::shared_ptr<GpuTextureBindings> live_;
    std::uint64_t next_token_ = 1;
    std::uint32_t resource_entries_ = 0;
    std::array<std::uint32_t, 255> primary_tokens_{};
    bool pending_ = false, failed_ = false;
    // NEW HOST (GL runtime) glue state: owner-thread admission and the CPU-only
    // handoff across renderer recreation (definition in gl_runtime_adapter.cpp).
    const std::thread::id owner_ = std::this_thread::get_id();
    struct MaterialRecoveryGL;
    std::shared_ptr<MaterialRecoveryGL> recovery_;
    void check_thread() const;
    void suspend_renderer_impl(std::span<ImmutablePolygonSubmissionRef>, bool source_menu_history);
    PolygonSurfaceRoles rebind_renderer_impl(RendererGL &, std::span<ImmutablePolygonSubmissionRef>,
                                             std::span<const sgn::SdrGammaRamp>);
    struct PendingUpload
    {
        std::array<std::uint32_t, 2> tokens;
        std::uint8_t transparency;
    };
    PendingUpload prepare_upload();
    retail::CompletedMaterialUpload complete(std::vector<GpuTexture>, std::uint32_t width, std::uint32_t height,
                                             PendingUpload);
    bool texture_consistent(const GpuTexture &, std::uint32_t width, std::uint32_t height) const noexcept;
};

// NEW HOST (GL runtime): the D3D12 font slot borrow shape (font_material_
// d3d12.hpp). Each reference borrows the sole primary word of one physical
// material slot; the rest of the record stays in the caller's owner.
struct FontMaterialPrimarySlot
{
    std::uint32_t &primary_texture;
};

class FontMaterialGLTarget final : public retail::FontAtlasUploadTarget
{
  public:
    // Raw-word binding (fixtures): borrowed primary words + cursor. The slots
    // carry the D3D12 target's shape (one reference per physical primary).
    FontMaterialGLTarget(MaterialGL &, std::span<const FontMaterialPrimarySlot>, std::uint32_t &material_cursor);
    // Production binding: the sole physical material owner.
    FontMaterialGLTarget(MaterialGL &, retail::PhysicalMaterialStorage &);
    FontMaterialGLTarget(const FontMaterialGLTarget &) = delete;
    FontMaterialGLTarget &operator=(const FontMaterialGLTarget &) = delete;
    std::uint8_t &current_transparency() override;
    std::uint32_t upload_font_atlas(retail::PreparedMaterialPixels) override;

  private:
    void require_binding() const;
    MaterialGL &backend_;
    std::vector<std::uint32_t *> primary_words_;
    std::uint32_t &material_cursor_;
    std::uint32_t expected_cursor_ = 0, expected_resources_ = 0;
    const std::uint64_t epoch_;
    retail::PhysicalMaterialStorage *material_owner_ = nullptr;
    std::uint64_t material_generation_ = 0;
};
} // namespace sgn::gl
