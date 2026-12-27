#pragma once
#include "sgn/gl/renderer_gl.hpp"
#include "vita_render_statistics.hpp"
#include "vita_draw_list.hpp"
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <exception>
#include <optional>
#include <utility>

namespace sgn::gl
{
// The game thread owns the immutable submission until completion. Only this
// worker touches the GL context while the game prepares the next race tick.
class VitaRacePresenter
{
  public:
    struct DrivingIntervals
    {
        unsigned count{}, within_60hz{}, over_two_refreshes{};
        std::uint64_t longest_us{}, total_us{}, worker_us{}, wait_us{};
        unsigned over_20ms{}, over_25ms{}, queue_full{};
        unsigned native{}, legacy{}, batches{}, pipelines{}, world{}, peak_vertices{};
        std::uint64_t peak_tick{}, peak_worker{};
        // Upper bounds in tenths of a millisecond. No file I/O in a frame.
        std::array<unsigned,1001> buckets{};
        unsigned percentile_us(unsigned rank) const noexcept
        {
            unsigned left = (count * rank + 99) / 100;
            for (unsigned i=0; i<buckets.size(); ++i)
            {
                if (buckets[i] >= left) return i * 100;
                left -= buckets[i];
            }
            return 0;
        }
    };

  private:
    inline static VitaRacePresenter *active_{};
    SceUID start_{-1}, done_{-1}, thread_{-1};
    RendererGL &renderer_;
    inline static std::atomic<unsigned> presents_{};
    struct Job
    {
        std::optional<CapturedSubmissionGL> frame;
        bool fitted_source_front{};
        unsigned driving_epoch{};
        SdrGammaRamp ramp;
        std::exception_ptr failure;
        std::uint64_t begin{}, end{};
    };
    // One frame may wait behind the frame being drawn. start_ hands each
    // immutable slot to the worker, done_ returns it to the game thread.
    static constexpr unsigned capacity = 2;
    std::array<Job, capacity> jobs_{};
    unsigned submitted_{}, reclaimed_{};
    bool driving_{};
    unsigned driving_epoch_{}, last_driving_epoch_{};
    DrivingIntervals driving_intervals_{};
    std::atomic<bool> stopping_{};
    std::exception_ptr error_;
    std::uint64_t accumulated_us_{}, last_finish_{};
    unsigned completed_{}, intervals_{}, over_34ms_{}, max_gap_us_{};

    static int run(SceSize, void *argument)
    {
        auto &self = **static_cast<VitaRacePresenter **>(argument);
        unsigned next = 0;
        for (;;)
        {
            sceKernelWaitSema(self.start_, 1, nullptr);
            if (self.stopping_.load())
                return 0;
            auto &job = self.jobs_[next++ % capacity];
            job.begin = sceKernelGetProcessTimeWide();
            try
            {
                if (job.fitted_source_front)
                    self.renderer_.present_polygon_submission_transient(*job.frame, job.ramp, true);
                else
                    self.renderer_.draw_polygon_submission(*job.frame, job.ramp);
            }
            catch (...)
            {
                job.failure = std::current_exception();
            }
            job.end = sceKernelGetProcessTimeWide();
            vita::render_statistics.worker_us.fetch_add(job.end - job.begin, std::memory_order_relaxed);
            sceKernelSignalSema(self.done_, 1);
        }
    }

    void collect(bool block, unsigned keep = 0) noexcept
    {
        while (submitted_ - reclaimed_ > keep)
        {
            if (block)
            {
                while (sceKernelWaitSema(done_, 1, nullptr) < 0) {}
            }
            else if (sceKernelPollSema(done_, 1) < 0)
                return;
            auto &job = jobs_[reclaimed_++ % capacity];
            // Timestamps are produced after the swap returns. Count consecutive
            // completed gameplay frames, excluding loads, pause and race transitions.
            if (!job.failure && job.driving_epoch && job.driving_epoch == last_driving_epoch_)
            {
                const auto gap = job.end - last_finish_;
                ++driving_intervals_.count;
                driving_intervals_.total_us += gap;
                driving_intervals_.worker_us += job.end - job.begin;
                ++driving_intervals_.buckets[std::min<std::uint64_t>((gap + 99) / 100, 1000)];
                driving_intervals_.over_20ms += gap > 20000;
                driving_intervals_.over_25ms += gap > 25000;
                driving_intervals_.within_60hz += gap <= 16667;
                driving_intervals_.over_two_refreshes += gap > 33334;
                auto &stats = driving_intervals_;
                if (gap > stats.longest_us)
                {
                    stats.longest_us = gap;
                    stats.peak_tick = job.frame->source_tick;
                    stats.peak_worker = job.end - job.begin;
                }
                for (const auto &segment : job.frame->segments)
                    if (const auto &list = segment.frame->native)
                    {
                        ++stats.native;
                        stats.batches += list->ranges.size();
                        stats.pipelines += list->pipelines.size();
                        stats.world += list->world_batches;
                        stats.peak_vertices = std::max(stats.peak_vertices, unsigned(list->vertex_count));
                    }
                    else
                        ++stats.legacy;
            }
            last_driving_epoch_ = job.failure ? 0u : job.driving_epoch;
            if (job.failure)
                error_ = std::exchange(job.failure, {});
            accumulated_us_ += job.end - job.begin;
            ++completed_;
            if (last_finish_)
            {
                const auto gap = job.end - last_finish_;
                if (gap < 5000000)
                {
                    ++intervals_;
                    over_34ms_ += gap > 34000;
                    max_gap_us_ = std::max(max_gap_us_, static_cast<unsigned>(gap));
                }
            }
            last_finish_ = job.end;
            job.frame.reset();
        }
    }
public:
    explicit VitaRacePresenter(RendererGL &renderer) : renderer_(renderer)
    {
        start_ = sceKernelCreateSema("race_render_start", 0, 0, capacity, nullptr);
        done_ = sceKernelCreateSema("race_render_done", 0, 0, capacity, nullptr);
        if (start_ < 0 || done_ < 0)
            return;
        thread_ = sceKernelCreateThread("race_render", run, 0x40, 1024 * 1024, 0, SCE_KERNEL_CPU_MASK_USER_1, nullptr);
        if (thread_ < 0)
            return;
        auto *self = this;
        if (sceKernelStartThread(thread_, sizeof(self), &self) < 0)
        {
            sceKernelDeleteThread(thread_);
            thread_ = -1;
            return;
        }
        active_ = this;
    }
    VitaRacePresenter(const VitaRacePresenter &) = delete;
    ~VitaRacePresenter()
    {
        wait();
        active_ = nullptr;
        if (thread_ >= 0)
        {
            stopping_.store(true);
            sceKernelSignalSema(start_, 1);
            sceKernelWaitThreadEnd(thread_, nullptr, nullptr);
            sceKernelDeleteThread(thread_);
        }
        if (done_ >= 0) sceKernelDeleteSema(done_);
        if (start_ >= 0) sceKernelDeleteSema(start_);
    }
    static void on_present() { presents_.fetch_add(1, std::memory_order_relaxed); }
    static unsigned present_count() { return presents_.load(std::memory_order_relaxed); }
    static bool enabled() { return active_ != nullptr; }
    // Called only by the game thread, before another GL operation or a stats read.
    static void wait() noexcept
    {
        if (active_)
            active_->collect(true);
    }
    // Check before building the visual portion of a tick. When both slots
    // are occupied the simulation still runs and the next free slot gets
    // fresh geometry instead of an old frame.
    bool can_submit()
    {
        if (!enabled())
            return true;
        collect(false);
        if (error_) std::rethrow_exception(error_);
        return submitted_ - reclaimed_ < capacity;
    }
    static bool on_worker_thread() noexcept
    {
        return active_ && sceKernelGetThreadId() == active_->thread_;
    }

    static bool submit(CapturedSubmissionGL &&frame, const SdrGammaRamp &ramp, bool fitted_source_front = false)
    {
        auto *p = active_;
        if (!p) return false;
        // The menu race submits without a capacity check. Reuse the oldest
        // completed slot while the worker is still drawing the next one.
        if (!p->can_submit())
        {
            const auto begin = sceKernelGetProcessTimeWide();
            p->collect(true, capacity - 1);
            if (p->driving_)
            {
                ++p->driving_intervals_.queue_full;
                p->driving_intervals_.wait_us += sceKernelGetProcessTimeWide() - begin;
            }
        }
        if (p->error_) std::rethrow_exception(p->error_);
        auto &job = p->jobs_[p->submitted_ % capacity];
        job.driving_epoch = p->driving_ ? p->driving_epoch_ : 0u;
        job.frame.emplace(std::move(frame));
        job.fitted_source_front = fitted_source_front;
        job.ramp = ramp;
        ++p->submitted_;
        sceKernelSignalSema(p->start_, 1);
        return true;
    }
    void set_driving(bool active) noexcept
    {
        if (active && !driving_) ++driving_epoch_;
        driving_ = active;
    }
    const DrivingIntervals &driving_intervals() const noexcept { return driving_intervals_; }
    struct WorkerSample
    {
        double average_ms;
        unsigned intervals, over_34ms, max_gap_us;
    };
    WorkerSample sample_worker()
    {
        collect(false);
        const auto average = completed_ ? accumulated_us_ / (1000.0 * completed_) : 0.0;
        const WorkerSample result{average, intervals_, over_34ms_, max_gap_us_};
        accumulated_us_ = completed_ = intervals_ = over_34ms_ = max_gap_us_ = 0;
        return result;
    }
};
}
