#pragma once

#if defined(__VITA__)
#include <atomic>
#include <psp2/kernel/threadmgr.h>
#else
#include <mutex>
#endif

namespace sgn
{
#if defined(__VITA__)
// Vita's pthread shim does not serialize native kernel threads.
class PlatformMutex
{
    std::atomic_flag held_ = ATOMIC_FLAG_INIT;

  public:
    void lock() noexcept
    {
        while (held_.test_and_set(std::memory_order_acquire))
            sceKernelDelayThread(1);
    }
    void unlock() noexcept { held_.clear(std::memory_order_release); }
};
#else
using PlatformMutex = std::mutex;
#endif
}
