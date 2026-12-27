#include "sgn/retail_loading_presentation.hpp"
#include "sgn/retail_loading_tables.hpp"
#include "sgn/session_outer_frame_services.hpp"
#include <bit>

#if defined(__VITA__)
extern "C" void sgn_vita_boot_stage(const char *);
#endif

namespace sgn::retail
{
namespace
{
std::uint32_t load_slides(LoadingPrelude which, WorldMaterialLoadingState &state,
                          WorldMaterialLoadingContext &context, MaterialFileSource &files,
                          MaterialTextureBackend &backend)
{
    // Both retail tables start with Fade, followed by four distinct tiles per
    // slide. Only publish the table after all of its uploads have succeeded.
    reset_world_material_loading(state, backend); // 445A53 / 4459E0
    const auto table = source_loading_prelude(which);
    load_world_material_prelude(table, state, context, files, backend); // 445A5D / 4459EA
    // 445A62..445A92 /4459EF..445A1F: signed source pointer difference /28.
    const auto difference = std::bit_cast<std::int32_t>(state.names.materials.source_cursor() - 0x6227d4u);
    const auto count = std::bit_cast<std::uint32_t>(difference / std::int32_t{28});
    if (count != table.size() || state.names.materials.active_materials().size() != count)
        throw FormatError(which == LoadingPrelude::boot ? "incomplete Boot texture table"
                                                       : "incomplete Loading texture table");
    return count;
}
} // namespace
RetailLoadingPresentation::RetailLoadingPresentation(LoadingPresentationWorld world,
                                                     FrontendPerformanceCounter &counter, PolygonSubmissionSink &sink,
                                                     LoadingFrameDevice &device)
    : world_(world), counter_(counter), sink_(sink), device_(device)
{
}
RetailLoadingPresentation::RetailLoadingPresentation(SessionOuterFrameServices &frames,
                                                     FrontendPerformanceCounter &counter, PolygonSubmissionSink &sink,
                                                     LoadingFrameDevice &device)
    : frames_(&frames), counter_(counter), sink_(sink), device_(device)
{
}
void RetailLoadingPresentation::validate() const
{
    if (world_ && &world_->tile_material_base != &world_->sequence.frame.quads.tile_material_base)
        throw FormatError("loading presentation must borrow the same tile material base owner");
}
std::uint32_t &RetailLoadingPresentation::tile_base(WorldMaterialLoadingState &materials,
                                                    MaterialTextureBackend &backend)
{
    return frames_ ? frames_->source_loading_tile_base(materials, backend) : world_->tile_material_base;
}
void RetailLoadingPresentation::play(WorldMaterialLoadingState &materials, MaterialTextureBackend &backend,
                                     std::uint32_t frames, std::uint32_t hold, std::uint32_t fade_out)
{
    // Fresh synchronous view after reset/upload. No span survives a reset call.
    auto world = frames_ ? frames_->borrow_source_loading_presentation(materials, backend) : *world_;
    world.sequence.frame.quads.materials = materials.names.materials.active_materials();
    run_loading_sequence_445940(world.sequence, frames, hold, fade_out, counter_, sink_, device_);
}
void RetailLoadingPresentation::finish_4459e0(WorldMaterialLoadingState &materials,
                                              WorldMaterialLoadingContext &context, MaterialFileSource &files,
                                              MaterialTextureBackend &backend)
{
    validate();
    const auto count = load_slides(LoadingPrelude::loading, materials, context, files, backend);
    tile_base(materials, backend) = 1;          // 445A10
    materials.published_material_count = count; // 445A1F
#if defined(__VITA__)
    sgn_vita_boot_stage("vita: Loading/Load1");
#endif
    play(materials, backend, 30, 15, 0);
    backend.release_all(); // 445A2A,445A2F ->431810
}
void RetailLoadingPresentation::run(WorldMaterialLoadingState &materials, WorldMaterialLoadingContext &context,
                                    MaterialFileSource &files, MaterialTextureBackend &backend)
{
    auto &shown = frames_ ? frames_->source_loading_shown_word(materials, backend) : context.loading_already_shown;
    if (shown == 1)
    {
        context.loading_already_shown = shown;
        return;
    } // 445A40..445A47
    shown = 1; // 445A49, persistent canonical60F34C BEFORE reset/upload; never undone on failure
    context.loading_already_shown = shown; // synchronous caller snapshot, not another retained owner
    validate();
    const auto count = load_slides(LoadingPrelude::boot, materials, context, files, backend);
    tile_base(materials, backend) = 1;                 // 445A83
    materials.published_material_count = count;        // 445A92
#if defined(__VITA__)
    sgn_vita_boot_stage("vita: Boot/Boot1");
#endif
    play(materials, backend, 300, 60, 120);            // 445A9D
    tile_base(materials, backend) = 5;                 // 445AAE
#if defined(__VITA__)
    sgn_vita_boot_stage("vita: Boot/Boot2");
#endif
    play(materials, backend, 300, 60, 120);            // 445AB8
    finish_4459e0(materials, context, files, backend); // 445ABD tail
}
} // namespace sgn::retail
