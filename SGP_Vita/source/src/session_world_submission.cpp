#if defined(__VITA__)
#include "sgn/vita_race_view.hpp"
#endif
#include "sgn/session_world_submission.hpp"
#include "sgn/session_world_join.hpp"
#if defined(__VITA__) && defined(SGN_VITA_PHASE_PROFILE)
#include <chrono>
extern "C" void sgn_vita_log(const char *fmt, ...);
#define VITA_SUB_LOG(...) do { if (&sgn_vita_log) sgn_vita_log(__VA_ARGS__); } while (0)
namespace {
double vita_prep_ms = 0.0, vita_worker_ms = 0.0;
unsigned vita_sub_frames = 0;
} // namespace
#endif
#include "sgn/race_session.hpp"

namespace sgn::retail
{
void submit_session_world_polygons(RaceSession &session, const SessionWorldMaterials &owner,
                                   SessionPolygonCapabilities capabilities, PolygonSubmissionState &scratch,
                                   PolygonSubmissionSink &sink, PolygonSubmissionBudget budget,
                                   diagnostics::SessionWorldJoin *world_join)
{
    session.shared_platform()->require_owner_thread();
    const auto &materials = owner.validate_for(session);
    auto &state = session.state();
    auto &frame = state.polygon_frame;
    const auto ticket = capture_world_polygon_level(frame);
    validate_world_polygon_level(frame, ticket);
    if (!state.texture_animations)
        throw FormatError("Session polygon submission has no loaded texture animation owner");
    const auto views = world_polygon_submission_lists(frame);
#if defined(__VITA__)
    if (vita::RaceViewWindow::capturing)
    {
        // The first list is sky. The remaining eight are disjoint world
        // lists; clipping marks rejected faces by clearing the header.
        unsigned visible = 0;
        for (std::size_t i = 1; i < views.size(); ++i)
            for (const auto &packet : views[i])
                visible += bool(packet.header);
        auto &sample = vita::RaceViewWindow::current;
        if (!sample.valid || visible > sample.polygons)
        {
            const auto &axis = state.camera_presentation.at(state.controls.current).forward_axis;
            sample.forward = {axis.x, axis.y, axis.z};
            sample.polygons = visible;
            sample.detail = state.impact_particles.rate_selector;
            sample.valid = true;
        }
    }
#endif
    const PolygonSubmissionLists lists{{views[0], views[1], views[2], views[3], views[4], views[5], views[6]},
                                       {views[7], views[8]}};
    const PolygonSubmissionInputs inputs{materials.names.materials.active_materials(),
                                         state.texture_animations->records(),
                                         state.texture_animation.sky,
                                         materials.names.sky_material_base,
                                         capabilities.depth,
                                         state.view_quality.second,
                                         state.view_quality.legacy_driver_restriction,
                                         capabilities.multitexture,
                                         state.viewport};
#if defined(__VITA__) && defined(SGN_VITA_PHASE_PROFILE)
        const auto vita_prep_t0 = std::chrono::steady_clock::now();
#endif
    try
    {
        (void)prepare_polygon_submission_capacity(lists, inputs, scratch, budget);
#if defined(__VITA__) && defined(SGN_VITA_PHASE_PROFILE)
        vita_prep_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - vita_prep_t0).count();
        const auto vita_worker_t0 = std::chrono::steady_clock::now();
#endif
        if (world_join)
            world_join->before_submission(session, lists, inputs, sink);
        submit_world_polygons(lists, inputs, scratch, sink);
        if (world_join)
            world_join->after_submission(sink);
#if defined(__VITA__) && defined(SGN_VITA_PHASE_PROFILE)
        vita_worker_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - vita_worker_t0).count();
        if (++vita_sub_frames % 30 == 0)
        {
            VITA_SUB_LOG("vita-sub: prep=%.1f worker=%.1f ms (n=%u)",
                            vita_prep_ms / vita_sub_frames, vita_worker_ms / vita_sub_frames, vita_sub_frames);
            vita_prep_ms = vita_worker_ms = 0.0;
            vita_sub_frames = 0;
        }
#endif
    }
    catch (...)
    {
        // Host failure is terminal for this level. Keep completed source
        // writes; a caller cannot repeat an already advanced geometry frame.
        detach_world_polygon_level(frame);
        throw;
    }
}
} // namespace sgn::retail
