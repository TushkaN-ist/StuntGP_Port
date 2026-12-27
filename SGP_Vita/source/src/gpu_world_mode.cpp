// NEW HOST rendering (gpu_world R19): runtime switch between the CPU reference
// world path (mode 0, default) and the hybrid GPU path (mode 1). Not game state.
#include "sgn/detail/gpu_world_ticket.hpp"
#include <atomic>
#include <cstdlib>
#include <cstring>
namespace {
// MSVC's getenv trips C4996 under /WX, so it uses the native _dupenv_s;
// MinGW lacks _dupenv_s and gets a getenv stand-in with the same contract:
// a malloc-backed buffer the caller releases with free().
#if defined(_MSC_VER)
template <class SizeOut> int sgn_dupenv_s(char **out, SizeOut *len, const char *name)
{
    return _dupenv_s(out, len, name);
}
#else
template <class SizeOut> int sgn_dupenv_s(char **out, SizeOut *len, const char *name)
{
    const char *found = std::getenv(name);
    if (!found)
    {
        if (len) *len = 0;
        return 0;
    }
    const std::size_t n = std::strlen(found) + 1;
    *out = static_cast<char *>(std::malloc(n));
    if (!*out) return 1;
    std::memcpy(*out, found, n);
    if (len) *len = static_cast<SizeOut>(n);
    return 0;
}
#endif
} // namespace

namespace sgn::gpu_world
{
namespace
{
Mode initial_mode() noexcept
{
    // _dupenv_s keeps /W4 /WX clean (getenv is deprecated under MSVC).
    char *value = nullptr;
    std::size_t length = 0;
    Mode mode = Mode::cpu_reference;
    if (_dupenv_s(&value, &length, "SGN_GPU_WORLD") == 0 && value)
    {
        if (std::strcmp(value, "1") == 0)
            mode = Mode::hybrid_exact;
        std::free(value);
    }
    return mode;
}
std::atomic<std::uint32_t> &mode_word() noexcept
{
    static std::atomic<std::uint32_t> word{static_cast<std::uint32_t>(initial_mode())};
    return word;
}
std::atomic<bool> &available_word() noexcept
{
    static std::atomic<bool> word{false};
    return word;
}
std::atomic<void (*)(Mode)> &listener() noexcept
{
    static std::atomic<void (*)(Mode)> value{nullptr};
    return value;
}
} // namespace
Mode requested_mode() noexcept
{
    return static_cast<Mode>(mode_word().load(std::memory_order_relaxed));
}
void set_requested_mode(Mode mode)
{
    mode_word().store(static_cast<std::uint32_t>(mode), std::memory_order_relaxed);
    if (const auto notify = listener().load(std::memory_order_relaxed))
        notify(mode);
}
bool backend_available() noexcept
{
    return available_word().load(std::memory_order_relaxed);
}
namespace detail
{
void set_backend_available(bool available) noexcept
{
    available_word().store(available, std::memory_order_relaxed);
}
void set_mode_listener(void (*notify)(Mode)) noexcept
{
    listener().store(notify, std::memory_order_relaxed);
}
} // namespace detail
} // namespace sgn::gpu_world
