// PS Vita startup and diagnostic display on the native GXM context.
#include "sgn/gl/vita_overlay.hpp"
#include "gxm/utilities.hpp"
#include "vita_game_menu.hpp"
#include "sgn/vita_vertex_worker.hpp"
#include "sgn/vita_version.h"
#include <psp2/ctrl.h>
#include <psp2/power.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <array>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <malloc.h>
#include <new>
#include <string>

extern "C"
{
unsigned int _newlib_heap_size_user = 160u * 1024u * 1024u;
}

namespace
{
// Race controls on the physical pad. The application reads a Win32 virtual
// key array. W/S are race-only bindings so shoulders never navigate menus.
enum : unsigned char
{
    vk_return = 0x0D,
    vk_escape = 0x1B,
    vk_space = 0x20,
    vk_left = 0x25,
    vk_up = 0x26,
    vk_right = 0x27,
    vk_down = 0x28,
    vk_shift = 0x10,
};

constexpr const char *boot_log_path = "ux0:/data/StuntGP/boot.log";
std::FILE *boot_log_file = nullptr;
sgn::vita::Overlay *overlay = nullptr;
char stage_text[64] = "BOOT";

void boot_log(const char *format, ...) noexcept
{
    va_list args;
    va_start(args, format);
    std::vprintf(format, args);
    va_end(args);
    if (boot_log_file)
    {
        va_start(args, format);
        std::vfprintf(boot_log_file, format, args);
        va_end(args);
        std::fflush(boot_log_file);
    }
}

// Vita3K can retain a partial host-side file block until the guest closes
// its handle. Only synchronize across scene boundaries during normal play.
extern "C" void sgn_vita_commit_scene_log()
{
    if (boot_log_file)
        boot_log_file = std::freopen(boot_log_path, "a", boot_log_file);
}

extern "C" void sgn_vita_log(const char *fmt, ...)
{
    char buffer[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buffer, sizeof buffer, fmt, ap);
    va_end(ap);
    boot_log("gxm: %s", buffer);
}

// ARM unwinder backtrace for boot failures: frame PCs land in boot.log and
// are mapped to symbols offline against the unstripped ELF.
#include <unwind.h>

struct BootTrace
{
    void *frames[24];
    unsigned count{};
};

static _Unwind_Reason_Code boot_trace_cb(_Unwind_Context *ctx, void *user)
{
    auto *trace = static_cast<BootTrace *>(user);
    if (trace->count < 24)
    {
        trace->frames[trace->count++] = reinterpret_cast<void *>(_Unwind_GetIP(ctx));
        return _URC_NO_REASON;
    }
    return _URC_END_OF_STACK;
}

// Breadcrumbs from the game constructor (race_application.cpp on Vita).
extern "C" void sgn_vita_boot_stage(const char *msg)
{
    boot_log("%s\n", msg);
}

static void boot_print_backtrace(const char *tag)
{
    BootTrace trace;
    _Unwind_Backtrace(&boot_trace_cb, &trace);
    for (unsigned i = 0; i < trace.count; ++i)
        boot_log("%s frame %u: %p\n", tag, i, trace.frames[i]);
}

void open_boot_log()
{
    // The app pre-creates the sideload root so the assets copy (USB/FTP)
    // has a destination; failures keep the log file-less but never block.
    std::error_code ec;
    std::filesystem::create_directories("ux0:/data/StuntGP/data/retail", ec);
    std::remove(boot_log_path);
    boot_log_file = std::fopen(boot_log_path, "w");
}

// The renderer's weak boot-stage hook: every constructor stage lands in the
// log and, when the overlay exists, stays on screen until the next stage.
extern "C" void sgn_vita_stage(const char *stage)
{
    std::strncpy(stage_text, stage, sizeof stage_text - 1);
    stage_text[sizeof stage_text - 1] = '\0';
    boot_log("vita: stage %s\n", stage);
}

// One text line on a cleared background; keeps the last stage visible.
void message_screen(float r, float g, float b, const char *const *lines, unsigned line_count,
                    const char *detail = nullptr)
{
    sgn::gxm::begin_scene(nullptr);
    sgn::gxm::clear(r,g,b);
    if (overlay)
    {
        overlay->add_text(8, 8, stage_text, 0.6f, 0.6f, 0.6f);
        unsigned y = 32;
        for (unsigned i = 0; i < line_count; ++i, y += 12)
            overlay->add_text(8, y, lines[i], 1.f, 1.f, 1.f);
        if (detail)
        {
            // ASCII-filter the exception text into bounded 52-char lines.
            char cleaned[53] = {};
            unsigned used = 0;
            for (const char *p = detail; *p && used + 1 < sizeof cleaned; ++p)
                if (static_cast<unsigned char>(*p) >= 32 && static_cast<unsigned char>(*p) < 127)
                    cleaned[used++] = *p;
            for (unsigned at = 0; at < used && y < 500; y += 12)
            {
                const unsigned chunk = used - at > 52 ? 52 : used - at;
                char line[53];
                std::memcpy(line, cleaned + at, chunk);
                line[chunk] = '\0';
                overlay->add_text(8, y, line, 1.f, 0.8f, 0.6f);
                at += chunk;
            }
        }
        overlay->flush();
    }
    sgn::gxm::end_scene();
    sgn::gxm::present(true);
}

void show_failure(const char *const *lines, unsigned line_count, const char *detail)
{
    for (int hold = 0; hold < 360; ++hold) // six seconds on screen
        message_screen(0.3f, 0.f, 0.f, lines, line_count, detail);
}

struct PadInput
{
    std::array<bool, 256> keys{};
    bool reset{};
};

void poll_pad(SceCtrlData &state, PadInput &input)
{
    // One sample per accepted frame; sceCtrlPeekBufferPositive returns the
    // newest sample and never blocks. Analog deadzone 32 of 128 (as the
    // platform input layer agreed for the Vita port).
    const unsigned analog_deadzone = 32;
    const bool reset_held = (state.buttons & SCE_CTRL_SELECT) != 0;
    input.reset = false;
    input.keys.fill(false);
    if (sceCtrlPeekBufferPositive(0, &state, 1) <= 0)
        return;
    if (state.lx < 128 - analog_deadzone)
        input.keys[vk_left] = true;
    if (state.lx > 128 + analog_deadzone)
        input.keys[vk_right] = true;
    input.reset = (state.buttons & SCE_CTRL_SELECT) && !reset_held;
    if (state.buttons & SCE_CTRL_RTRIGGER)
        input.keys['W'] = true;
    if (state.buttons & SCE_CTRL_LTRIGGER)
        input.keys['S'] = true;
    if (state.ly < 128 - analog_deadzone)
        input.keys[vk_up] = true;
    if (state.ly > 128 + analog_deadzone)
        input.keys[vk_down] = true;
    if (state.buttons & SCE_CTRL_CROSS)
    {
        input.keys[vk_return] = true;
        input.keys['E'] = true;
    }
    if (state.buttons & SCE_CTRL_TRIANGLE)
        input.keys[vk_shift] = true;
    if (state.buttons & SCE_CTRL_CIRCLE)
        input.keys[vk_escape] = true;
    if (state.buttons & SCE_CTRL_SQUARE)
        input.keys[vk_space] = true;
    if (state.buttons & SCE_CTRL_UP)
        input.keys[vk_up] = true;
    if (state.buttons & SCE_CTRL_DOWN)
        input.keys[vk_down] = true;
    if (state.buttons & SCE_CTRL_LEFT)
        input.keys[vk_left] = true;
    if (state.buttons & SCE_CTRL_RIGHT)
        input.keys[vk_right] = true;
    if (state.buttons & SCE_CTRL_START)
        input.keys[vk_escape] = true;
}

std::filesystem::path resolve_retail_root()
{
    // New full packages place assets directly under app0:. The USB data
    // layout lives beside user saves; older installations remain readable.
    for (const char *candidate : {"app0:/", "app0:/data/retail",
                                  "ux0:/data/StuntGP/retail", "ux0:/data/StuntGP/data/retail"})
    {
        std::error_code ec;
        const std::filesystem::path root(candidate);
        if (std::filesystem::is_regular_file(root / "wads/config.wad", ec) &&
            std::filesystem::is_regular_file(root / "wads/boot.wad", ec) &&
            std::filesystem::is_directory(root / "meshdata", ec))
            return candidate;
    }
    return {};
}

// Request game clocks for the race and restore the previous settings on exit.
struct RaceClock
{
    using Setter = int (*)(int);
    Setter set;
    int previous;
    bool changed;
    RaceClock(int (*get)(), Setter setter, int target)
        : set(setter), previous(get()), changed(previous > 0 && previous < target && set(target) == 0)
    {}
    ~RaceClock() { if (changed) set(previous); }
};

} // namespace

int run_game(SceSize, void *)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    boot_log("vita: boot begins [%s main menu]\n", SGN_VITA_APP_VERSION);
    constexpr unsigned start_width = 960, start_height = 544;
    try
    {
        sgn::gxm::init_programs();
    }
    catch (const std::exception &error)
    {
        boot_log("vita: GXM shaders failed: %s\n", error.what());
        return 1;
    }
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);

    static sgn::vita::Overlay boot_overlay;
    if (boot_overlay.init(start_width, start_height))
        overlay = &boot_overlay;
    boot_log("vita: overlay %s\n", overlay ? "ok" : "unavailable");

    SceCtrlData pad{};
    PadInput input{};

    // Assets discovery with the on-screen install instruction: the player
    // copies the retail tree to ux0:/data/StuntGP/data/retail and retries.
    std::filesystem::path root;
    for (;;)
    {
        root = resolve_retail_root();
        if (!root.empty())
            break;
        boot_log("vita: assets NOT FOUND under app0: or ux0:/data/StuntGP\n");
        const char *lines[] = {
            "STUNTGP: GAME ASSETS NOT FOUND",
            "",
            "COPY THE GAME FILES TO",
            "UX0:/DATA/STUNTGP/RETAIL",
            "(WADS MESHDATA GAME GRAPHICS24",
            " AND THE THREE CFG FILES)",
            "",
            "CROSS: RETRY   START: EXIT",
        };
        for (;;)
        {
            poll_pad(pad, input);
            if (input.keys[vk_return])
            {
                // debounce the retry press
                for (int hold = 0; hold < 30; ++hold)
                {
                    poll_pad(pad, input);
                    message_screen(0.f, 0.15f, 0.f, lines, 8);
                }
                break;
            }
            if (pad.buttons & SCE_CTRL_START)
            {
                boot_log("vita: exit requested from the assets screen\n");
                return 0;
            }
            message_screen(0.f, 0.15f, 0.f, lines, 8);
        }
    }
    boot_log("vita: root %s\n", root.string().c_str());

    const RaceClock cpu(scePowerGetArmClockFrequency, scePowerSetArmClockFrequency, 444);
    const RaceClock bus(scePowerGetBusClockFrequency, scePowerSetBusClockFrequency, 222);
    const RaceClock gpu(scePowerGetGpuClockFrequency, scePowerSetGpuClockFrequency, 222);
    const RaceClock xbar(scePowerGetGpuXbarClockFrequency, scePowerSetGpuXbarClockFrequency, 166);
    boot_log("vita: clocks CPU=%d GPU=%d BUS=%d XBAR=%d MHz\n",
             scePowerGetArmClockFrequency(), scePowerGetGpuClockFrequency(),
             scePowerGetBusClockFrequency(), scePowerGetGpuXbarClockFrequency());
    int result = 0;
    try
    {
        sgn::vita::VertexWorker vertex_worker;
        result = sgn::vita::run_game_menu(root);
    }
    catch (const std::exception &failure)
    {
        boot_log("vita: menu failed: %s\n", failure.what());
        sgn_vita_commit_scene_log();
        const char *lines[] = {"MAIN MENU ERROR"};
        show_failure(lines, 1, failure.what());
        return 1;
    }
    boot_overlay.shutdown();
    overlay = nullptr;
    boot_log("vita: exit %d\n", result);
    return result;
}

int main()
{
    open_boot_log();
    std::set_new_handler([] {
        const auto info = mallinfo();
        boot_log("vita: allocation failed, heap used=%u free=%u arena=%u\n",
                 unsigned(info.uordblks), unsigned(info.fordblks), unsigned(info.arena));
        boot_print_backtrace("allocation");
        throw std::bad_alloc();
    });
    boot_log("vita: spawning 16 MiB main thread\n");
    boot_log("vita: direct SceGxm 960x544\n");
    try
    {
        sgn::gxm::init_device();
    }
    catch (const std::exception &error)
    {
        boot_log("vita: GXM device failed: %s\n", error.what());
        sgn::gxm::shutdown_device();
        return 1;
    }
    constexpr SceSize main_stack = 16u * 1024u * 1024u;
    const SceUID thread = sceKernelCreateThread("stuntgp_main", &run_game, 0x40, main_stack, 0, SCE_KERNEL_CPU_MASK_USER_0, nullptr);
    if (thread < 0)
    {
        boot_log("vita: thread create FAILED %d\n", thread);
        sgn::gxm::shutdown_device();
        return 1;
    }
    int result = 1;
    const int started = sceKernelStartThread(thread, 0, nullptr);
    if (started < 0)
        boot_log("vita: thread start failed %d\n", started);
    else if (sceKernelWaitThreadEnd(thread, &result, nullptr) < 0)
        result = 1;
    sceKernelDeleteThread(thread);
    sgn::gxm::finish();
    sgn::gxm::shutdown_textures();
    sgn::gxm::shutdown_programs();
    sgn::gxm::shutdown_device();
    if (boot_log_file)
    {
        std::fclose(boot_log_file);
        boot_log_file = nullptr;
    }
    return result;
}
