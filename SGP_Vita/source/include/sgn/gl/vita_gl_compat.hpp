#pragma once
// PS Vita compatibility seam for the GL backend (renderer_gl / polygon_gl).
// The Vita host has no Win32: the handful of host queries the GL backend
// performs collapse to fixed vitaGL surface facts. Only what the backend
// actually calls is defined here — no generic windows.h emulation. The GL
// runtime's include-gl shim and the desktop WGL path are untouched.
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <psp2/kernel/threadmgr.h> // sceKernelGetThreadId
#include <psp2/kernel/processmgr.h> // sceKernelGetProcessTimeWide

using HWND = void *;
using HINSTANCE = void *;
using WNDPROC = std::intptr_t (*)(HWND, unsigned, std::uintptr_t, std::intptr_t);
using HANDLE = void *;
struct RECT
{
    long left{}, top{}, right{}, bottom{};
};

// The vitaGL presentation surface is the full screen; the explicit
// RendererGL::resize() from the Vita host is the single source of truth, so
// the client-rect probes answer with the device's native resolution.
inline bool GetClientRect(HWND, RECT *rect) noexcept
{
    if (!rect)
        return false;
    rect->left = 0;
    rect->top = 0;
    rect->right = 960;
    rect->bottom = 544;
    return true;
}

// DWORD semantics: byte count excluding NUL on success, 0 when absent —
// exactly what the backend's `> 0` probes and SGN_* diag flags expect.
inline unsigned long GetEnvironmentVariableA(const char *name, char *buffer, unsigned long size) noexcept
{
    const char *value = std::getenv(name);
    if (!value)
        return 0;
    const std::size_t n = std::strlen(value);
    if (buffer && size > 0)
    {
        const std::size_t copy = n < size ? n : size - 1;
        std::memcpy(buffer, value, copy);
        buffer[copy] = '\0';
    }
    return static_cast<unsigned long>(n);
}

// ---- host_frame_trace.cpp diagnostics surface ----
// The frame tracer's Win32 consumption is thread identity, a microsecond
// performance counter and the (optional) swapchain statistics probe. The
// Vita presents through vglSwapBuffers without per-frame statistics: the
// stub swapchain keeps the "no DXGI statistics" trace mode, which the
// tracer already treats as its non-DXGI baseline.
using DWORD = unsigned long;
using HRESULT = long;
union LARGE_INTEGER
{
    long long QuadPart;
};
union ULARGE_INTEGER
{
    unsigned long long QuadPart;
};
inline unsigned long GetCurrentThreadId() noexcept
{
    return static_cast<unsigned long>(sceKernelGetThreadId());
}
// Microsecond resolution matches sceKernelGetProcessTimeWide exactly.
inline int QueryPerformanceCounter(LARGE_INTEGER *out) noexcept
{
    if (!out)
        return 0;
    out->QuadPart = sceKernelGetProcessTimeWide();
    return 1;
}
inline int QueryPerformanceFrequency(LARGE_INTEGER *out) noexcept
{
    if (!out)
        return 0;
    out->QuadPart = 1000000;
    return 1;
}
#define SUCCEEDED(hr) ((HRESULT)(hr) >= 0)
#define FAILED(hr) ((HRESULT)(hr) < 0)
constexpr HRESULT SGN_E_POINTER = static_cast<HRESULT>(0x80004003l);
#ifndef E_POINTER
#define E_POINTER SGN_E_POINTER
#endif
struct DXGI_FRAME_STATISTICS
{
    unsigned long long SyncCount{}, PresentCount{}, RefreshCount{};
    long long SyncQPCTime{}, SyncGPUTime{};
};
constexpr HRESULT DXGI_ERROR_FRAME_STATISTICS_DISJOINT = static_cast<HRESULT>(0x887A00Fl);
// The GL/Vita host never owns a swapchain: every present passes nullptr and
// the tracer records the disjoint (statistics unavailable) outcome.
struct IDXGISwapChain
{
    virtual ~IDXGISwapChain() = default;
    virtual HRESULT GetLastPresentCount(unsigned long long *) { return E_POINTER; }
    virtual HRESULT GetFrameStatistics(DXGI_FRAME_STATISTICS *) { return DXGI_ERROR_FRAME_STATISTICS_DISJOINT; }
};

// ---- input words and string-compare helpers the shared glue names ----
// RaceApplication reads the host key array through the Win32 virtual-key
// spellings; the Vita host main fills the same array positions.
constexpr unsigned char VK_TAB = 0x09, VK_RETURN = 0x0D, VK_SHIFT = 0x10, VK_ESCAPE = 0x1B, VK_SPACE = 0x20,
                        VK_LEFT = 0x25, VK_UP = 0x26, VK_RIGHT = 0x27, VK_DOWN = 0x28;
#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif
// front_recipe_bundle.hpp contains path components with the Win32 ordinal
// compare. On the Vita host path::value_type is char; invariant case folding
// is ASCII-only, which is exactly the ordinal contract for this use.
constexpr long CSTR_LESS_THAN = 1, CSTR_EQUAL = 2, CSTR_GREATER_THAN = 3;
inline int CompareStringOrdinal(const char *a, int, const char *b, int, int ignore_case) noexcept
{
    const auto fold = [ignore_case](char c) {
        return ignore_case && c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    };
    while (*a && *b)
    {
        const char ca = fold(*a);
        const char cb = fold(*b);
        if (ca != cb)
            return ca < cb ? CSTR_LESS_THAN : CSTR_GREATER_THAN;
        ++a;
        ++b;
    }
    if (*a)
        return CSTR_GREATER_THAN;
    if (*b)
        return CSTR_LESS_THAN;
    return CSTR_EQUAL;
}

// ---- recovered source error contract (renderer_loading_surfaces.cpp) ----
// The loading-surface glue returns the DirectDraw error spellings the
// recovered 1.82/1.83 hosts observe; on the GL runtime they only cross the
// adapter boundary as numbers, no DDRAW object is ever created.
constexpr std::uint32_t DDERR_INVALIDPARAMS = 0x80070057u; // E_INVALIDARG
constexpr std::uint32_t DDERR_SURFACELOST = 0x887601C2u;
constexpr std::uint32_t DDERR_NOTLOCKED = 0x887601CCu;
