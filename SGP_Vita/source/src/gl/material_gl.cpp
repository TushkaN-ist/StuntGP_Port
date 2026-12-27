#include "sgn/gl/material_gl.hpp"
#include "sgn/format_require.hpp"
#include <algorithm>
#include <limits>
#include <stdexcept>

namespace sgn::gl
{
namespace
{
using format_check::require;

// Reserve before allocating GL names, so publishing the completed upload
// cannot allocate. The bank holds at most 255 primary/alternate pairs.
void reserve_upload(std::vector<GpuTexture> &entries, unsigned count)
{
    const auto needed = entries.size() + count;
    if (needed <= entries.capacity())
        return;
    const auto target = std::clamp<std::size_t>(entries.size() * 2, 16, 2 * 255);
    try
    {
        entries.reserve(std::max(needed, target));
    }
    catch (const std::bad_alloc &)
    {
        // A tight Vita heap may still have space for exactly this upload.
        entries.reserve(needed);
    }
}
} // namespace

MaterialGL::MaterialGL(RendererGL &renderer, MaterialTransparencyStorageGL &transparency,
                       bool separate_stage_surfaces, std::uint64_t first_resource_epoch)
    : renderer_(&renderer), transparency_(transparency), separate_stage_surfaces_(separate_stage_surfaces)
{
    live_ = std::make_shared<GpuTextureBindings>();
    live_->epoch = first_resource_epoch;
}

bool MaterialGL::texture_consistent(const GpuTexture &texture, std::uint32_t width, std::uint32_t height) const noexcept
{
    if (!texture.name || !texture.recovery || texture.format != polygon_profile_texture_format(texture.profile))
        return false;
    const std::uint64_t scale = texture.scale;
    if (!(scale == 1 || ((scale == 2 || scale == 4) && scale <= texture.profile.upscale)))
        return false;
    return texture.width == texture.recovery->width * scale && texture.height == texture.recovery->height * scale &&
           texture.recovery->width == width && texture.recovery->height == height;
}

void MaterialGL::release_all()
{
    require(live_->epoch < std::numeric_limits<std::uint64_t>::max(), "material resource epoch exhausted");
    auto replacement = std::make_shared<GpuTextureBindings>();
    replacement->epoch = live_->epoch + 1;
    live_ = std::move(replacement);
    resource_entries_ = 0;
    primary_tokens_.fill(0);
    pending_ = false;
    failed_ = false;
    // 431790 resets the resource bank only. GL texture objects of the old bank
    // stay alive until their last borrowing presentation returns (the GL
    // presentation is synchronous; the snapshot owners release them).
}

std::uint8_t &MaterialGL::current_transparency()
{
    require(transparency_.cursor.has_value(), "material transparency cursor is unset (430690 pending)");
    return transparency_.bytes[*transparency_.cursor];
}

void MaterialGL::begin_pending_record(std::uint32_t motion_index)
{
    require(renderer_ && !failed_, "failed material backend cannot upload");
    (void)motion_index;
    pending_ = true;
}

MaterialGL::PendingUpload MaterialGL::prepare_upload()
{
    require(renderer_ && pending_ && !failed_, "material upload lacks a renderer or valid pending preparation");
    const auto transparency = current_transparency();
    require(resource_entries_ < 255, "material GPU bank exceeds source successful-upload domain");
    const unsigned count = separate_stage_surfaces_ ? 2 : 1;
    require(next_token_ <= std::numeric_limits<std::uint32_t>::max() - count + 1ull,
            "material GPU token space exhausted");
    reserve_upload(live_->entries, count);
    const auto first = static_cast<std::uint32_t>(next_token_);
    next_token_ += count;
    return {{first, separate_stage_surfaces_ ? first + 1 : first}, transparency};
}

retail::CompletedMaterialUpload MaterialGL::complete(std::vector<GpuTexture> textures, std::uint32_t width,
                                                     std::uint32_t height, PendingUpload pending)
{
    require(textures.size() == (separate_stage_surfaces_ ? 2u : 1u),
            "GPU material allocation returned wrong destination count");
    for (std::size_t index = 0; index < textures.size(); ++index)
    {
        auto &texture = textures[index];
        require(texture.name != 0 && texture.token == pending.tokens[index] &&
                    texture.format == polygon_profile_texture_format(texture.profile) &&
                    texture.profile == textures.front().profile,
                "GPU material allocation returned wrong identity/format");
        require(texture_consistent(texture, width, height), "GPU material allocation returned wrong dimensions");
        texture.source_creation = PolygonTextureCreationEvidence{0x101007u | (pending.transparency ? 0x10000u : 0u),
                                                                 static_cast<std::uint32_t>(index),
                                                                 pending.transparency};
    }
    require(!separate_stage_surfaces_ || textures[0].name != textures[1].name,
            "separate material destinations alias one GPU resource");
    const auto first = pending.tokens[0], second = pending.tokens[1];
    for (auto &texture : textures)
        live_->entries.push_back(std::move(texture));
    primary_tokens_[resource_entries_] = first;
    ++resource_entries_;
    ++*transparency_.cursor;
    pending_ = false;
    return {first, second, static_cast<std::uint16_t>(width)};
}

retail::CompletedMaterialUpload MaterialGL::upload(retail::PreparedMaterialPixels pixels)
{
    const auto pending = prepare_upload();
    try
    {
        std::vector<GpuTexture> textures;
        textures.reserve(separate_stage_surfaces_ ? 2 : 1);
        const auto profile = renderer_->polygon_texture_profile();
        textures.push_back(renderer_->upload_polygon_texture(pending.tokens[0], pixels.width, pixels.height,
                                                             pixels.words, profile));
        if (separate_stage_surfaces_)
        {
            textures.push_back(renderer_->upload_polygon_texture(pending.tokens[1], pixels.width, pixels.height,
                                                                 pixels.words, profile));
            textures.back().recovery = textures.front().recovery; // same source words, distinct GL destinations
        }
        return complete(std::move(textures), pixels.width, pixels.height, pending);
    }
    catch (...)
    {
        failed_ = true;
        throw;
    }
}

retail::CompletedMaterialUpload MaterialGL::generate(std::uint32_t dimension)
{
    const auto pending = prepare_upload();
    try
    {
        return complete(renderer_->generate_polygon_textures(pending.tokens[0], pending.tokens[1], dimension),
                        dimension, dimension, pending);
    }
    catch (...)
    {
        failed_ = true;
        throw;
    }
}

std::uint32_t MaterialGL::upload_font_primary(retail::PreparedMaterialPixels pixels)
{
    require_font_upload_ready();
    require(pixels.width == 256 && pixels.height == 256 && pixels.words.size() == 256 * 256,
            "font upload requires original256x256 packed atlas");
    require(resource_entries_ < 255, "font upload exceeds source GPU resource bank");
    require(next_token_ <= std::numeric_limits<std::uint32_t>::max(), "font GPU token space exhausted");
    reserve_upload(live_->entries, 1);
    const auto token = static_cast<std::uint32_t>(next_token_++);
    const auto profile = renderer_->polygon_texture_profile();
    auto texture = renderer_->upload_polygon_texture(token, pixels.width, pixels.height, pixels.words, profile);
    require(texture_consistent(texture, pixels.width, pixels.height), "font GPU completion dimensions differ");
    texture.source_creation.reset();
    live_->entries.push_back(std::move(texture));
    primary_tokens_[resource_entries_] = token;
    ++resource_entries_;
    return token;
}

void MaterialGL::require_font_upload_ready() const
{
    require(renderer_ && !pending_ && !failed_, "font upload requires a bound completed material backend");
}

void MaterialGL::reset_transparency_430690()
{
    check_thread();
    // Mirror of the D3D12 430691..4306A2 dispatch: only the 255 bytes and the
    // transparency cursor are reset, never the material/GPU-bank cursors. The
    // GL runtime target runs the shared application glue, whose race
    // application calls this event right after construction and uploads next.
    transparency_.bytes.fill(0);
    transparency_.cursor = 0;
}

void MaterialGL::check_thread() const
{
    if (std::this_thread::get_id() != owner_)
    {
        std::ostringstream text;
        text << "material backend used outside its owner thread (current "
             << std::this_thread::get_id() << ", owner " << owner_ << ")";
        throw std::logic_error(text.str());
    }
}

void MaterialGL::dump_bank(const char *tag) const
{
    std::fprintf(stderr, "GXM bank dump [%s]: epoch=%llu entries=%zu\n", tag,
                static_cast<unsigned long long>(live_->epoch), live_->entries.size());
    for (std::size_t i = 0; i < live_->entries.size() && i < 40; ++i)
    {
        const auto &e = live_->entries[i];
        std::fprintf(stderr, "  [%zu] tok%u %ux%u texture %u\n",
                     i, e.token, e.width, e.height, e.name);
    }
}
std::shared_ptr<const GpuTextureBindings> MaterialGL::bindings_snapshot() const
{
    return live_;
}

// ---- FontMaterialGLTarget ----

FontMaterialGLTarget::FontMaterialGLTarget(MaterialGL &backend, std::span<const FontMaterialPrimarySlot> slots,
                                           std::uint32_t &cursor)
    : backend_(backend), material_cursor_(cursor), expected_resources_(backend.resource_entries()),
      epoch_(backend.resource_epoch())
{
    backend_.require_font_upload_ready();
    require(!slots.empty() && slots.size() <= 255, "font physical primary binding extent outside source bank");
    require(cursor <= slots.size(), "font physical material cursor outside bound bank");
    expected_cursor_ = cursor;
    primary_words_.reserve(slots.size());
    for (const auto &slot : slots)
    {
        const auto *pointer = &slot.primary_texture;
        require(pointer != &cursor &&
                    std::find(primary_words_.begin(), primary_words_.end(), pointer) == primary_words_.end(),
                "font physical primary bindings alias another owner");
        primary_words_.push_back(const_cast<std::uint32_t *>(pointer));
    }
    require_binding();
}

FontMaterialGLTarget::FontMaterialGLTarget(MaterialGL &backend, retail::PhysicalMaterialStorage &owner)
    : backend_(backend), material_cursor_(owner.active_cursor()), expected_cursor_(owner.active_cursor()),
      expected_resources_(backend.resource_entries()), epoch_(backend.resource_epoch()), material_owner_(&owner),
      material_generation_(owner.generation())
{
    backend_.require_font_upload_ready();
    primary_words_.reserve(retail::PhysicalMaterialStorage::capacity);
    for (std::uint32_t slot = 0; slot < retail::PhysicalMaterialStorage::capacity; ++slot)
        primary_words_.push_back(&owner.record(slot).primary_texture);
    require_binding();
}

void FontMaterialGLTarget::require_binding() const
{
    backend_.require_font_upload_ready();
    const auto resources = backend_.resource_entries();
    require(resources == expected_resources_ && backend_.resource_epoch() == epoch_,
            "font target resource generation or allocation cursor changed");
    if (material_owner_)
        require(material_owner_->active() && material_owner_->generation() == material_generation_,
                "font target physical material lifetime changed");
    require(material_cursor_ == expected_cursor_ && material_cursor_ <= primary_words_.size(),
            "font target physical material cursor changed");
}

std::uint8_t &FontMaterialGLTarget::current_transparency()
{
    require_binding();
    return backend_.current_transparency();
}

std::uint32_t FontMaterialGLTarget::upload_font_atlas(retail::PreparedMaterialPixels pixels)
{
    require_binding();
    require(material_cursor_ < primary_words_.size(), "font target has no bound next-free material slot");
    const auto index = material_cursor_;
    const auto token = backend_.upload_font_primary(pixels);
    // The only material write in432785; all other physical words remain in
    // their original owners.
    *primary_words_[index] = token;
    ++material_cursor_;
    ++expected_cursor_;
    ++expected_resources_;
    return index;
}
} // namespace sgn::gl
