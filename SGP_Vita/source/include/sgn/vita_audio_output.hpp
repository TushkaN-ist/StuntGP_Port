#pragma once
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/threadmgr.h>
#include <atomic>
#include <cstdint>

namespace sgn::vita
{
// The game and rendering threads run on user cores 0 and 1.
template <class Owner>
int start_audio_thread(const char *name, SceKernelThreadEntry entry, Owner *owner, int priority)
{
    int thread = sceKernelCreateThread(name, entry, priority, 64 * 1024, 0, SCE_KERNEL_CPU_MASK_USER_2, nullptr);
    if (thread < 0)
        thread = sceKernelCreateThread(name, entry, 0x40, 64 * 1024, 0, 0, nullptr);
    if (thread < 0)
        return thread;
    const int rc = sceKernelStartThread(thread, sizeof(owner), &owner);
    if (rc < 0)
    {
        sceKernelDeleteThread(thread);
        return rc;
    }
    return thread;
}

struct OutputCadence
{
    std::atomic<unsigned> blocks{}, late{}, errors{};
    void reset()
    {
        blocks = 0;
        late = 0;
        errors = 0;
    }
    // Compare successive submissions at the port. This measures scheduling,
    // including preparation, rather than inferring playback gaps from game FPS.
    void submitted(std::uint64_t now, std::uint64_t &previous, unsigned period_us)
    {
        if (previous && now - previous > period_us + period_us / 2)
            late.fetch_add(1, std::memory_order_relaxed);
        previous = now;
        blocks.fetch_add(1, std::memory_order_relaxed);
    }
};
inline OutputCadence effects_output, music_output;
inline std::atomic<unsigned> music_queue_waits{};
}
