// PS Vita startup and diagnostic display on the native GXM context.
#include "sgn/race_application.hpp"
#include "sgn/vita_audio_output.hpp"
#include "sgn/assets.hpp"
#include "sgn/retail_level.hpp"
#include "sgn/source_application_literals.hpp"
#include "sgn/clock.hpp"
#include "sgn/gl/renderer_gl.hpp"
#include "sgn/gl/vita_overlay.hpp"
#include "gxm/utilities.hpp"
#include "vita_race_presenter.hpp"
#include "vita_game_menu.hpp"
#include "sgn/vita_vertex_worker.hpp"
#include "sgn/vita_race_view.hpp"
#include "sgn/vita_version.h"
#include <psp2/ctrl.h>
#include <psp2/power.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <typeinfo>
#include <filesystem>
#include <memory>
#include <malloc.h>
#include <new>
#include <string>

extern "C"
{
unsigned int _newlib_heap_size_user = 160u * 1024u * 1024u;
}

namespace
{
using namespace std::chrono;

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

// Collect the two-second samples in RAM. Six samples cover the starting
// grid and launch before the first write to the memory card.
class RaceReportLog
{
    std::array<char, 4096> data_{};
    std::size_t used_{};
    unsigned samples_{};

public:
    void append(const char *format, ...) noexcept
    {
        va_list args;
        va_start(args, format);
        const int length = std::vsnprintf(data_.data() + used_, data_.size() - used_, format, args);
        va_end(args);
        if (length < 0 || static_cast<std::size_t>(length) >= data_.size() - used_)
            return;
        used_ += static_cast<std::size_t>(length);
        if (++samples_ == 6)
            flush();
    }
    void flush() noexcept
    {
        if (used_ && boot_log_file)
        {
            std::fwrite(data_.data(), 1, used_, boot_log_file);
            boot_log_file = std::freopen(boot_log_path, "a", boot_log_file);
        }
        used_ = samples_ = 0;
    }
};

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
std::vector<std::string> race_levels(const std::filesystem::path &root)
{
    const sgn::Archive config(sgn::read_file(root / "wads/config.wad"));
    const auto *entry = config.find("config\\lvscript.cfg");
    if (!entry)
        throw sgn::FormatError("level catalog missing from config.wad");
    const auto bytes = config.data(*entry);
    auto levels = sgn::retail::discover_level_blocks({reinterpret_cast<const char *>(bytes.data()), bytes.size()});
    // Only numbered races and challenges have playable level definitions.
    std::erase_if(levels, [](const std::string &name) {
        return !(name.starts_with("TRACK") || name.starts_with("CHALL")) || name.size() == 5 ||
               name.find_first_not_of("0123456789", 5) != std::string::npos;
    });
    if (levels.empty())
        throw sgn::FormatError("level catalog is empty");
    return levels;
}

bool choose_race(const std::vector<std::string> &levels, std::size_t &selected, sgn::RaceApplicationOptions &options)
{
    stage_text[0] = '\0';
    // A held button from the previous screen must be released before it can confirm.
    SceCtrlData pad{};
    sceCtrlPeekBufferPositive(0, &pad, 1);
    auto previous = pad.buttons;
    bool trial = options.mode == sgn::RaceApplicationMode::time_trial;
    for (;;)
    {
        const bool challenge = levels[selected].starts_with("CHALL");
        const char *mode = challenge ? "CHALLENGE" : trial ? "TIME TRIAL" : "RACE";
        const char *lines[] = {"SELECT RACE", levels[selected].c_str(), mode, "",
                               "LEFT / RIGHT  TRACK", "UP / DOWN     MODE", "CROSS  START     CIRCLE  EXIT"};
        message_screen(0.03f, 0.07f, 0.12f, lines, 7);
        if (sceCtrlPeekBufferPositive(0, &pad, 1) <= 0)
            continue;
        const auto pressed = pad.buttons & ~previous;
        previous = pad.buttons;
        if (pressed & SCE_CTRL_CIRCLE)
            return false;
        if (pressed & SCE_CTRL_LEFT)
            selected = (selected + levels.size() - 1) % levels.size();
        if (pressed & SCE_CTRL_RIGHT)
            selected = (selected + 1) % levels.size();
        if (!challenge && (pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)))
            trial = !trial;
        if (pressed & SCE_CTRL_CROSS)
        {
            options.level = levels[selected];
            options.mode = options.level.starts_with("CHALL") ? sgn::RaceApplicationMode::challenge :
                           trial ? sgn::RaceApplicationMode::time_trial : sgn::RaceApplicationMode::normal_race;
            return true;
        }
    }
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
int play_race(const std::filesystem::path &root, const sgn::RaceApplicationOptions &options)
{
    sgn::vita::effects_output.reset();
    sgn::vita::music_output.reset();
    sgn::vita::music_queue_waits = 0;
    const char *mode = options.mode == sgn::RaceApplicationMode::challenge ? "challenge" :
                       options.mode == sgn::RaceApplicationMode::time_trial ? "time trial" : "normal race";
    boot_log("vita: level=%s mode=%s\n", options.level.c_str(), mode);
    boot_log("vita: rendererGL construct\n");
    std::unique_ptr<sgn::gl::RendererGL> renderer;
    {
        // The renderer constructor throws GraphicsError (shader compile and
        // link failures carry the GLSL info log inside what()). An escaping
        // exception would terminate the process silently, so the whole
        // construction stays inside this guarded region.
        std::string error;
        try
        {
            renderer = std::make_unique<sgn::gl::RendererGL>(reinterpret_cast<void *>(0x1), /*vsync*/ true, &error);
            if (!*renderer)
                throw std::runtime_error(error);
            renderer->resize(960, 544);
            boot_log("vita: GL %s\n", renderer->version_string().c_str());
        }
        catch (const std::exception &failure)
        {
            boot_log("vita: renderer construct FAILED: %s\n", failure.what());
            const char *lines[] = {"RENDERER INIT FAILED", "SEE UX0:/DATA/STUNTGP/BOOT.LOG"};
            show_failure(lines, 2, failure.what());
            return 1;
        }
    }

    std::unique_ptr<sgn::RaceApplication> application;
    try
    {
        // Desktop --race binds SourceApplicationLiteralData into the session
        // (main.cpp). Without it the platform stays a source-construction
        // entry (source_entry=true) and the draw chain would drive the
        // source branch against an unloaded scene. The literal owner must
        // outlive the application.
        static sgn::retail::SourceApplicationLiteralData source_literals;
        boot_log("vita: RaceApplication construct\n");
        application = std::make_unique<sgn::RaceApplication>(root, options,
                                                             reinterpret_cast<HWND>(0x1), *renderer,
                                                             source_literals);
    }
    catch (const std::filesystem::filesystem_error &fe)
    {
        boot_log("vita: application boot FS-FAILED: %s | code=%d cat=%s | p1=%s p2=%s\n",
                 fe.what(), fe.code().value(), fe.code().category().name(),
                 fe.path1().string().c_str(), fe.path2().string().c_str());
        const char *lines[] = {"APPLICATION BOOT FS-FAILED", "SEE UX0:/DATA/STUNTGP/BOOT.LOG"};
        show_failure(lines, 2, fe.what());
        return 1;
    }
    catch (const std::system_error &se)
    {
        boot_log("vita: application boot SYS-FAILED: %s | code=%d cat=%s\n",
                 se.what(), se.code().value(), se.code().category().name());
        boot_print_backtrace("sys");
        const char *lines[] = {"APPLICATION BOOT SYS-FAILED", "SEE UX0:/DATA/STUNTGP/BOOT.LOG"};
        show_failure(lines, 2, se.what());
        return 1;
    }
    catch (const std::exception &failure)
    {
        boot_log("vita: application boot FAILED: %s (type=%s)\n", failure.what(), typeid(failure).name());
        const char *lines[] = {"APPLICATION BOOT FAILED", "SEE UX0:/DATA/STUNTGP/BOOT.LOG"};
        show_failure(lines, 2, failure.what());
        return 1;
    }
    boot_log("vita: application booted, entering loop\n");

    sgn::gl::VitaRacePresenter presenter(*renderer);
    boot_log("vita: render worker %s\n", presenter.enabled() ? "active" : "synchronous");
    sgn::TickClock clock;
    const auto race_time = [] { return microseconds(sceKernelGetProcessTimeWide()); };
    const auto loading_finished = race_time();
    auto previous = loading_finished - milliseconds(17);
    bool first_frame = true;
    SceCtrlData pad{};
    PadInput input{};
    microseconds tick_time{}, draw_time{};
    auto report_start = previous;
    auto report_ticks = application->ticks();
    RaceReportLog report_log;
    sgn::vita::RaceViewWindow views;
    const auto initial_presents = presenter.present_count();
    auto report_presents = initial_presents;
    for (;;)
    {
        try
        {
            const auto now = race_time();
            auto elapsed = duration_cast<nanoseconds>(now - previous);
            previous = now;
            // Keep time owed by active frames, including frames longer than
            // TickClock's 250 ms admission window. Discard time spent asleep.
            if (elapsed >= seconds(5))
            {
                clock.suspend();
                presenter.sample_worker();
                views = {};
                tick_time = draw_time = microseconds{};
                report_start = now;
                report_ticks = application->ticks();
                report_presents = presenter.present_count();
                continue;
            }
            unsigned due = 0;
            while (elapsed.count() > 0)
            {
                const auto slice = std::min(elapsed, duration_cast<nanoseconds>(milliseconds(250)));
                due += clock.advance(slice, [](std::uint64_t) {});
                elapsed -= slice;
            }
            if (!due)
            {
                sceKernelDelayThread(1000);
                continue;
            }
            const auto tick_begin = race_time();
            bool render_frame = false;
            for (unsigned step = 0; step < due; ++step)
            {
                poll_pad(pad, input);
                render_frame = step + 1 == due && presenter.can_submit();
                sgn::vita::RaceViewWindow::begin(application->ticks() + 1, render_frame);
                application->tick(input.keys, input.reset, false, *renderer, render_frame);
                if (application->exit_requested() || application->menu_requested())
                    break;
            }
            if (application->exit_requested() || application->menu_requested())
                break;
            const auto draw_begin = race_time();
            tick_time += draw_begin - tick_begin;
            if (render_frame && application->ready_to_draw())
            {
                application->draw(*renderer, 96.f, true, clock.alpha());
                views.record();
            }
            const auto end = race_time();
            if (first_frame)
            {
                // Initial material uploads and the first GPU frame are level loading.
                // Start the countdown clock when the first image reaches the display.
                presenter.wait();
                report_ticks = application->ticks();
                report_presents = presenter.present_count();
                presenter.sample_worker();
                views = {};
                previous = report_start = race_time();
                tick_time = draw_time = microseconds{};
                if (report_presents != initial_presents)
                {
                    first_frame = false;
                    boot_log("vita: first race frame after %.0f ms\n",
                             duration<double, std::milli>(report_start - loading_finished).count());
                }
                continue;
            }
            draw_time += end - draw_begin;
            if (end - report_start >= seconds(2))
            {
                const auto worker = presenter.sample_worker();
                const auto measured = end;
                const double seconds_elapsed = duration<double>(measured - report_start).count();
                const auto ticks = application->ticks();
                const auto presents = presenter.present_count();
                const auto &effects = sgn::vita::effects_output;
                const auto &music = sgn::vita::music_output;
                report_log.append("vita-race: %.1f fps, %.1f ticks/s, tick=%llu detail=%u/100\n"
                                  "vita-frame: tick=%.2f ms/step, submit=%.2f ms/frame, worker=%.2f ms/frame\n"
                                  "vita-pacing: intervals=%u over_34ms=%u max=%.2f ms\n"
                                  "vita-view: frames=%u avg_world_polygons=%.1f peak_world_polygons=%u view_tick=%llu camera_forward=(%.3f,%.3f,%.3f) peak_detail=%u/100\n"
                                  "vita-audio: effects blocks=%u late=%u errors=%u, music blocks=%u late=%u errors=%u read_waits=%u\n",
                                  (presents - report_presents) / seconds_elapsed,
                                  (ticks - report_ticks) / seconds_elapsed, static_cast<unsigned long long>(ticks), application->render_detail(),
                                  duration<double, std::milli>(tick_time).count() / std::max<decltype(ticks)>(1, ticks - report_ticks),
                                  duration<double, std::milli>(draw_time).count() / std::max<decltype(presents)>(1, presents - report_presents),
                                  worker.average_ms, worker.intervals, worker.over_34ms, worker.max_gap_us / 1000.0,
                                  views.frames, views.frames ? double(views.total) / views.frames : 0.0,
                                  views.peak.polygons, static_cast<unsigned long long>(views.peak.tick),
                                  views.peak.forward[0], views.peak.forward[1], views.peak.forward[2], views.peak.detail,
                                  effects.blocks.load(), effects.late.load(), effects.errors.load(),
                                  music.blocks.load(), music.late.load(), music.errors.load(), sgn::vita::music_queue_waits.load());
                tick_time = draw_time = microseconds{};
                views = {};
                report_start = measured;
                report_presents = presents;
                report_ticks = ticks;
            }
        }
        catch (const std::exception &frame_failure)
        {
            presenter.wait();
            report_log.flush();
            boot_log("vita frame exception: %s (type=%s)\n", frame_failure.what(), typeid(frame_failure).name());
            boot_print_backtrace("frame");
            const char *lines[] = {"FRAME ERROR", "SEE UX0:/DATA/STUNTGP/BOOT.LOG"};
            show_failure(lines, 2, frame_failure.what());
            return 1;
        }
    }
    // The application must release before the GL context dies (source surface
    // roles and material banks borrow the renderer).
    presenter.wait();
    report_log.flush();
    boot_log("vita: shutdown\n");
    application.reset();
    renderer.reset();
    return 0;
}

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
            " BMP AND CFG FILES)",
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
#if defined(SGN_VITA_RACE_DIAGNOSTICS)
        const auto levels = race_levels(root);
        std::size_t selected = 0;
        sgn::RaceApplicationOptions options;
        if (!overlay)
            return play_race(root, options);
        while (choose_race(levels, selected, options))
            play_race(root, options); // errors are displayed before returning to selection
#else
        sgn::vita::VertexWorker vertex_worker;
        result = sgn::vita::run_game_menu(root);
#endif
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
