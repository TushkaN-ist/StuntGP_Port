#pragma once
#include <psp2/types.h>
#include <atomic>
#include <cstdint>

namespace sgn::vita
{
// One worker for independent vertex ranges. The game thread retains all
// allocation, stamp, packet and GL state until both halves have finished.
class VertexWorker
{
    using Body = void (*)(const void *, std::uint32_t, std::uint32_t) noexcept;
    struct Job;
    static VertexWorker *active_;
    SceUID start_{-1}, done_{-1}, thread_{-1}, owner_{-1};
    std::atomic<Job *> pending_{nullptr};
    unsigned batches_{}, vertices_{};
    static int entry(SceSize, void *);

  public:
    VertexWorker() noexcept;
    VertexWorker(const VertexWorker &) = delete;
    ~VertexWorker();
    static bool split(std::uint32_t count, const void *context, Body body) noexcept;
};
}
