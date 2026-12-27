#pragma once
#include <atomic>
#include <cstdint>
#include <psp2/kernel/processmgr.h>

namespace sgn::vita {
// The game thread reads these accumulators at scene boundaries. A renderer
// may submit on another core. No file IO or per-polygon clocks are needed.
struct RenderStatistics {
    std::atomic<unsigned> scene{0}, frames{0}, draws{0}, atlas_draws{0};
    std::atomic<std::uint64_t> world_us{0}, raster_us{0}, swap_us{0};
    // Components of swap_us. The queue can block on work from an older
    // frame even when submitting the current scene was inexpensive.
    std::atomic<std::uint64_t> heartbeat_us{0}, queue_us{0}, retire_us{0};

    std::atomic<std::uint64_t> tick_us{0}, produce_us{0}, clip_us{0}, projection_us{0}, entities_us{0};
    std::atomic<std::uint64_t> base_us{0}, parts_us{0}, models_us{0}, background_us{0}, vehicles_us{0};
    std::atomic<std::uint64_t> plan_us{0}, upload_us{0}, issue_us{0}, post_us{0}, worker_us{0};
    std::atomic<std::uint64_t> contact_us{0}, step_us{0};
    // Only the simulation thread produces and reports vertex counts.
    std::uint64_t gpu_projected{}, gpu_track{}, gpu_models{}, gpu_lit{};
    void clear() noexcept {
        gpu_projected = gpu_track = gpu_models = gpu_lit = 0;
        plan_us = upload_us = issue_us = post_us = worker_us = 0;
        contact_us = step_us = 0;
        base_us = parts_us = models_us = background_us = vehicles_us = 0;
        frames = draws = atlas_draws = 0;
        world_us = raster_us = swap_us = 0;
        heartbeat_us = queue_us = retire_us = 0;
        tick_us = produce_us = clip_us = projection_us = entities_us = 0;
    }
};
inline RenderStatistics render_statistics;

class RenderTimer {
    std::atomic<std::uint64_t>& sum_;
    std::uint64_t begin_ = sceKernelGetProcessTimeWide();
public:
    explicit RenderTimer(std::atomic<std::uint64_t>& sum) : sum_(sum) {}
    ~RenderTimer() {
        sum_.fetch_add(sceKernelGetProcessTimeWide() - begin_, std::memory_order_relaxed);
    }
};
} // namespace sgn::vita
