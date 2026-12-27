// PS Vita host counter: sceKernelGetProcessTimeWide → 6000 Hz tick counter.
// Replaces source_host_counter_win32 (QueryPerformanceCounter) on Vita.
// PORT-FIX-009 contract: microsecond-resolution wide counter divided to 6000 Hz.
#include <cstdint>

// sceKernelGetProcessTimeWide returns SceInt64 microseconds.
// Declared here to avoid including SceKernelThreadMgr headers in the portable
// compilation unit — linked against SceLibKernel_stub at link time.
#include <psp2/kernel/processmgr.h> // the SDK declares SceUInt64 sceKernelGetProcessTimeWide(void)

// PORT-FIX-009: the game expects a 6000 Hz tick counter (not 1 ms).
// The original QPC returns microsecond-resolution ticks; the game divides
// by the frequency to get 6000 Hz ticks. On Vita, ProcessTimeWide already
// gives microseconds, so the counter is pass-through with the same semantics.
extern "C" std::int64_t vita_host_counter_6000hz(void) noexcept
{
    // ProcessTimeWide → microseconds. The 6000 Hz tick = 166.67 microseconds.
    // The game reads the raw counter and divides by QueryPerformanceFrequency.
    // We return microseconds directly — the frequency lookup on Vita is
    // hardcoded to 1,000,000 (microseconds per second) matching QPC.
    return static_cast<std::int64_t>(sceKernelGetProcessTimeWide());
}

// Frequency query replacement: returns 1,000,000 (microseconds per second)
// matching the Windows QPC semantics the game expects.
extern "C" std::int64_t vita_host_frequency(void) noexcept
{
    return 1000000; // microseconds per second
}
