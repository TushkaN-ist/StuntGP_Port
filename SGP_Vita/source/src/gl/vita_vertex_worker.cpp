#include "sgn/vita_vertex_worker.hpp"
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/threadmgr.h>

extern "C" void sgn_vita_log(const char *, ...);

namespace sgn::vita
{
struct VertexWorker::Job
{
    const void *context;
    Body body;
    std::uint32_t middle, end, fpscr, raised;
};
VertexWorker *VertexWorker::active_{};

namespace
{
unsigned fpscr() noexcept
{
    unsigned value;
    asm volatile("vmrs %0, fpscr" : "=r"(value) :: "memory");
    return value;
}
void set_fpscr(unsigned value) noexcept
{
    asm volatile("vmsr fpscr, %0" :: "r"(value) : "memory");
}
constexpr unsigned sticky_flags = 0x9fu;
}

int VertexWorker::entry(SceSize, void *argument)
{
    auto &worker = **static_cast<VertexWorker **>(argument);
    for (;;)
    {
        if (sceKernelWaitSema(worker.start_, 1, nullptr) < 0)
            continue;
        auto *job = worker.pending_.load(std::memory_order_acquire);
        if (!job)
            return 0;
        set_fpscr(job->fpscr & ~sticky_flags);
        job->body(job->context, job->middle, job->end);
        job->raised = fpscr() & sticky_flags;
        worker.pending_.store(nullptr, std::memory_order_release);
        sceKernelSignalSema(worker.done_, 1);
    }
}

VertexWorker::VertexWorker() noexcept
{
    owner_ = sceKernelGetThreadId();
    start_ = sceKernelCreateSema("vertices_start", 0, 0, 1, nullptr);
    done_ = sceKernelCreateSema("vertices_done", 0, 0, 1, nullptr);
    if (start_ < 0 || done_ < 0)
        return;
    // The music reader and both audio outputs have higher priority on core 2.
    thread_ = sceKernelCreateThread("race_vertices", entry, 0x70, 64 * 1024, 0, SCE_KERNEL_CPU_MASK_USER_2, nullptr);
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

VertexWorker::~VertexWorker()
{
    if (thread_ >= 0)
    {
        active_ = nullptr;
        sceKernelSignalSema(start_, 1);
        sceKernelWaitThreadEnd(thread_, nullptr, nullptr);
        sceKernelDeleteThread(thread_);
        sgn_vita_log("vita-vertices: parallel_batches=%u parallel_vertices=%u\n", batches_, vertices_);
    }
    if (done_ >= 0) sceKernelDeleteSema(done_);
    if (start_ >= 0) sceKernelDeleteSema(start_);
}

bool VertexWorker::split(std::uint32_t count, const void *context, Body body) noexcept
{
    auto *worker = active_;
    if (!worker || sceKernelGetThreadId() != worker->owner_)
        return false;
    Job job{context, body, count / 2, count, fpscr(), 0};
    worker->pending_.store(&job, std::memory_order_release);
    if (sceKernelSignalSema(worker->start_, 1) < 0)
    {
        worker->pending_.store(nullptr, std::memory_order_release);
        return false;
    }
    // A kernel semaphore crosses a floating-point context boundary on Vita.
    // Restore the caller's controls for its own half, and retain its sticky
    // flags before blocking for the worker.
    set_fpscr(job.fpscr);
    body(context, 0, job.middle);
    const unsigned caller_result = fpscr();
    do
    {
        while (sceKernelWaitSema(worker->done_, 1, nullptr) < 0) {}
    } while (worker->pending_.load(std::memory_order_acquire));
    set_fpscr(caller_result | job.raised);
    ++worker->batches_;
    worker->vertices_ += count;
    return true;
}
}
