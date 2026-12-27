#include "vita_game_menu.hpp"
#include "gxm/memory.hpp"
#include "vita_race_presenter.hpp"
#include "vita_render_statistics.hpp"
#include "sgn/host_graphics_menu_model.hpp"
#include "sgn/host_wide_layout.hpp"
#include "sgn/persistence_file_service.hpp"
#include "sgn/race_session.hpp"
#include "sgn/source_application_core.hpp"
#include "sgn/source_application_menu_composition.hpp"
#include "sgn/source_application_menu_services.hpp"
#include "sgn/source_application_surfaces_late_bound.hpp"
#include "sgn/source_frontend_initialization.hpp"
#include "sgn/source_host_pacing.hpp"
#include "sgn/source_menu_crt_exit.hpp"
#include "sgn/source_menu_remaining.hpp"
#include "sgn/source_native_crt.hpp"
#include "sgn/source_save_native_persistence.hpp"
#include "sgn/vita_audio_output.hpp"
#include "sgn/vita_race_view.hpp"
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <malloc.h>
#if defined(SGN_VITA_RACE_SWEEP)
#include "../../../test/race_sweep.hpp"
#endif

extern "C" void sgn_vita_log(const char *, ...);
extern "C" void sgn_vita_commit_scene_log();
namespace sgn::vita {
namespace {
class StartupFailure final : public retail::SourceDrawStartupFailure {
  std::string message_;

public:
  const char *describe_error_422690(std::uint32_t error) override {
    message_ = "Vita menu display error " + std::to_string(error);
    return message_.c_str();
  }
  [[noreturn]] void exit_44e4a0(const char *reason) override {
    throw FormatError(reason);
  }
};
// Input is sampled by the source acquisition step. This boundary paces the
// message-free Vita application with the same counter consumed by the game.
class MenuMessages final : public retail::SourceApplicationMessages {
  retail::SourceApplicationCore &core_;
  const std::unique_ptr<Renderer> &renderer_;
  std::optional<gl::VitaRacePresenter> presenter_;
  std::optional<std::uint32_t> previous_scene_;
  unsigned last_present_ = gl::VitaRacePresenter::present_count();
  std::uint64_t first_sample_us_{}, last_sample_us_{};
  unsigned window_start_frame_{}, windows_{}, active_windows_{};
  std::uint64_t active_frames_{}, active_time_us_{};
  double lowest_fps_{};
  RaceViewWindow views_;
  RaceView busiest_in_slowest_window_;
  unsigned window_start_tick_{}, slow_begin_tick_{}, slow_end_tick_{};

  // Sample stage totals once per two-second interval; write the log after the race.
  using StageTotals = std::array<std::uint64_t, 17>;
  StageTotals previous_totals_{};
  static StageTotals stage_totals() {
    auto &s = render_statistics;
    return {s.tick_us.load(std::memory_order_relaxed), s.entities_us.load(std::memory_order_relaxed),
            s.produce_us.load(std::memory_order_relaxed), s.clip_us.load(std::memory_order_relaxed),
            s.world_us.load(std::memory_order_relaxed), s.raster_us.load(std::memory_order_relaxed),
            s.swap_us.load(std::memory_order_relaxed), s.step_us.load(std::memory_order_relaxed),
            s.contact_us.load(std::memory_order_relaxed), s.plan_us.load(std::memory_order_relaxed),
            s.upload_us.load(std::memory_order_relaxed), s.issue_us.load(std::memory_order_relaxed),
            s.post_us.load(std::memory_order_relaxed), s.worker_us.load(std::memory_order_relaxed),
            s.heartbeat_us.load(std::memory_order_relaxed), s.queue_us.load(std::memory_order_relaxed),
            s.retire_us.load(std::memory_order_relaxed)};
  }

  struct WindowSample {
    unsigned first_tick{}, last_tick{}, phase{}, paused_samples{}, average_polygons{};
    float fps{};
    RaceView peak;
    std::array<float, std::tuple_size_v<StageTotals>> milliseconds_per_present;
  };
  std::array<WindowSample, 256> history_{};
  unsigned paused_samples_{};

  void report_windows() const {
    const auto retained = std::min<unsigned>(windows_, history_.size());
    for (unsigned i = windows_ - retained; i < windows_; ++i) {
      const auto &w = history_[i % history_.size()];
      const auto &v = w.peak;
      const auto &ms = w.milliseconds_per_present;
      sgn_vita_log("vita-window: ticks=%u..%u fps=%.1f phase=%u paused_samples=%u polygons_avg=%u peak=%u view=(%.3f,%.3f,%.3f) detail=%u/100 "
          "tick_ms=%.1f entities_ms=%.1f world_ms=%.1f clip_ms=%.1f submit_ms=%.1f raster_ms=%.1f swap_ms=%.1f vehicle_step_ms=%.1f contact_ms=%.1f "
          "plan_ms=%.2f upload_ms=%.2f issue_ms=%.2f post_ms=%.2f worker_ms=%.1f "
          "heartbeat_ms=%.3f queue_ms=%.3f retire_ms=%.3f\n",
          w.first_tick, w.last_tick, w.fps, w.phase, w.paused_samples, w.average_polygons,
          v.polygons, v.forward[0], v.forward[1], v.forward[2], v.detail,
          ms[0], ms[1], ms[2], ms[3], ms[4], ms[5], ms[6], ms[7], ms[8], ms[9], ms[10], ms[11], ms[12], ms[13],
          ms[14], ms[15], ms[16]);
    }
  }

  void sample_race_frames(unsigned presents, unsigned tick, unsigned phase, bool paused) {
    // Read the monotonic timer only after a displayed frame. Discard loading
    // before the first frame and the unfinished window on leaving the race.
    if (RaceViewWindow::current.valid) {
      RaceViewWindow::current.tick = tick;
      views_.record();
    }
    paused_samples_ += paused;
    if (presents == last_present_)
      return;
    last_present_ = presents;
    const auto now = sceKernelGetProcessTimeWide();
    if (!first_sample_us_) {
      first_sample_us_ = last_sample_us_ = now;
      window_start_frame_ = presents;
      previous_totals_ = stage_totals();
      window_start_tick_ = tick;
      paused_samples_ = paused;
      views_ = {};
      return;
    }
    const auto elapsed = now - last_sample_us_;
    if (elapsed < 2000000u)
      return;
    const double fps = (presents - window_start_frame_) * 1000000.0 / elapsed;
    if (!paused_samples_) {
      if (!active_windows_ || fps < lowest_fps_) {
        lowest_fps_ = fps;
        slow_begin_tick_ = window_start_tick_;
        slow_end_tick_ = tick;
        busiest_in_slowest_window_ = views_.peak;
      }
      ++active_windows_;
      active_frames_ += presents - window_start_frame_;
      active_time_us_ += elapsed;
    }
    history_[windows_ % history_.size()] = {window_start_tick_, tick, phase, paused_samples_,
        views_.frames ? static_cast<unsigned>(views_.total / views_.frames) : 0u,
        static_cast<float>(fps), views_.peak, {}};
    const auto totals = stage_totals();
    auto &ms = history_[windows_ % history_.size()].milliseconds_per_present;
    const double divisor = 1000.0 * (presents - window_start_frame_);
    for (std::size_t i = 0; i < totals.size(); ++i)
      ms[i] = static_cast<float>((totals[i] - previous_totals_[i]) / divisor);
    previous_totals_ = totals;
    ++windows_;
    paused_samples_ = 0;
    views_ = {};
    window_start_tick_ = tick;
    window_start_frame_ = presents;
    last_sample_us_ = now;
  }

public:
  MenuMessages(retail::SourceApplicationCore &core, const std::unique_ptr<Renderer> &renderer)
      : core_(core), renderer_(renderer) {}
  void finish_rendering() { presenter_.reset(); }
  bool peek_removed() override {
#if defined(SGN_VITA_RACE_SWEEP)
    ::sgn::vita::race_sweep::advance(core_.frontend().world());
#endif
    const auto &world = core_.frontend().world();
    const auto presents = gl::VitaRacePresenter::present_count();
    if (previous_scene_ != world.scene_mode) {
      gl::VitaRacePresenter::wait();
      gxm::log_memory(static_cast<unsigned>(world.scene_mode));
      auto &render = render_statistics;
      if (previous_scene_ == 1 && render.frames.load() > 0) {
        const auto frames = double(render.frames.load());
        const auto ms = 1000.0 * frames;
        sgn_vita_log("vita-geometry: projected=%llu track=%llu models=%llu lit=%llu\n",
            static_cast<unsigned long long>(render.gpu_projected),static_cast<unsigned long long>(render.gpu_track),
            static_cast<unsigned long long>(render.gpu_models),static_cast<unsigned long long>(render.gpu_lit));
        sgn_vita_log("vita-world: track_ms=%.2f parts_ms=%.2f models_ms=%.2f background_ms=%.2f vehicles_tick_ms=%.2f contact_ms=%.2f vehicle_step_ms=%.2f\n",
            render.base_us.load()/ms, render.parts_us.load()/ms, render.models_us.load()/ms,
            render.background_us.load()/ms, render.vehicles_us.load()/ms, render.contact_us.load()/ms, render.step_us.load()/ms);
        sgn_vita_log("vita-cpu: tick_ms=%.2f world_build_ms=%.2f clip_ms=%.2f project_ms=%.2f entities_ms=%.2f\n",
            render.tick_us.load()/ms, render.produce_us.load()/ms, render.clip_us.load()/ms,
            render.projection_us.load()/ms, render.entities_us.load()/ms);
        sgn_vita_log("vita-perf: frames=%u world_submit_ms=%.2f raster_ms=%.2f swap_ms=%.2f draws=%.1f atlas_draws=%.1f\n",
            render.frames.load(), render.world_us.load() / (1000.0 * frames),
            render.raster_us.load() / (1000.0 * frames), render.swap_us.load() / (1000.0 * frames),
            render.draws.load() / frames, render.atlas_draws.load() / frames);
      }
      if (presenter_) {
        const auto &gaps = presenter_->driving_intervals();
        sgn_vita_log("vita-native: segments=%u legacy=%u ranges=%u pipelines=%u world_batches=%u peak_vertices=%u peak_tick=%llu peak_worker_us=%llu\n",
            gaps.native, gaps.legacy, gaps.batches, gaps.pipelines, gaps.world, gaps.peak_vertices,
            static_cast<unsigned long long>(gaps.peak_tick), static_cast<unsigned long long>(gaps.peak_worker));
        sgn_vita_log("vita-frame-gaps: driving_intervals=%u within_16667us=%u over_33334us=%u max_us=%llu\n",
            gaps.count, gaps.within_60hz, gaps.over_two_refreshes, static_cast<unsigned long long>(gaps.longest_us));
        if (gaps.count && gaps.total_us)
          sgn_vita_log("vita-driving: intervals=%u fps=%.3f elapsed_us=%llu p50_us=%u p95_us=%u p99_us=%u "
                           "over_20ms=%u over_25ms=%u over_33334us=%u max_us=%llu worker_ms=%.3f queue_full=%u queue_wait_ms=%.3f\n",
              gaps.count, gaps.count * 1000000.0 / gaps.total_us, static_cast<unsigned long long>(gaps.total_us),
              gaps.percentile_us(50), gaps.percentile_us(95), gaps.percentile_us(99),
              gaps.over_20ms, gaps.over_25ms, gaps.over_two_refreshes, static_cast<unsigned long long>(gaps.longest_us),
              gaps.worker_us / (gaps.count * 1000.0), gaps.queue_full, gaps.wait_us / (gaps.count * 1000.0));
      }
      render.clear();
      render.scene.fetch_add(1, std::memory_order_relaxed);
      if (windows_)
        report_windows();
      if (active_windows_) {
        const double fps = active_frames_ * 1000000.0 / active_time_us_;
        sgn_vita_log("vita-race: windows=%u average_fps=%.1f lowest_2s_fps=%.1f ticks=%u..%u paused_windows=%u\n",
                         active_windows_, fps, lowest_fps_, slow_begin_tick_, slow_end_tick_, windows_ - active_windows_);
        const auto &view = busiest_in_slowest_window_;
        if (view.valid)
          sgn_vita_log("vita-view: peak_world_polygons=%u view_tick=%llu camera_forward=(%.3f,%.3f,%.3f) detail=%u/100\n",
              view.polygons, static_cast<unsigned long long>(view.tick), view.forward[0],
              view.forward[1], view.forward[2], view.detail);
      }
      first_sample_us_ = 0;
      windows_ = active_windows_ = paused_samples_ = 0;
      active_frames_ = active_time_us_ = 0;
      views_ = {};
      last_present_ = presents;
      sgn_vita_log("scene=%u heap_used=%u audio SFX blocks=%u late=%u errors=%u BGM blocks=%u late=%u errors=%u\n",
          static_cast<unsigned>(world.scene_mode), unsigned(mallinfo().uordblks), effects_output.blocks.load(), effects_output.late.load(),
          effects_output.errors.load(), music_output.blocks.load(), music_output.late.load(), music_output.errors.load());
      if (world.scene_mode == 1)
        sgn_vita_log("race launch: mode=%u track=%u views=%u\n",
            unsigned(core_.frontend().source.race_return_selector), unsigned(world.frontend_launch.track_index + 1),
            unsigned(world.split_setting == 0 ? 1 : world.split_setting == 1 ? 2 : world.split_setting));
      sgn_vita_commit_scene_log();
      previous_scene_ = world.scene_mode;
      if (world.scene_mode == 1 && renderer_)
        presenter_.emplace(*renderer_);
      else
        finish_rendering();
    } else if (world.scene_mode == 1) {
      sample_race_frames(presents, world.simulation_tick, world.clock.phase, world.frame_pause == 1);
    }
    if (presenter_)
      presenter_->set_driving(world.scene_mode == 1 && world.clock.phase == 2 && world.frame_pause != 1);
    RaceViewWindow::begin(world.simulation_tick, world.scene_mode == 1);
    auto &counter = core_.counter();
    if (world.source_scheduler.fixed_mode_a != 1 &&
        world.source_scheduler.fixed_mode_b != 1) {
      const auto counts = retail::source_host_counts_until_tick(
          world.tick_clock, counter.counter());
      if (counts)
        sceKernelDelayThread(static_cast<unsigned>(std::min<std::uint64_t>(
            16667, counts * 1000000ull / counter.frequency())));
    }
    return false;
  }
  std::uint32_t message_id() const override {
    throw std::logic_error("no queued Vita window message");
  }
  std::uint32_t source_wparam() const override {
    throw std::logic_error("no queued Vita window message");
  }
  void translate() override {}
  void dispatch() override {}
};
} // namespace
int run_game_menu(const std::filesystem::path &retail_root) {
  const std::filesystem::path user_root{"ux0:/data/StuntGP"};
  // Use the authored PC framing for both the very first boot quad and
  // subsequent frontend/race frames. Explicit settings still win.
  auto classic = host_graphics::current();
  classic.original_4x3 = true;
  classic.texture_filter = host_graphics::TextureFilter::original;
  classic.generate_mipmaps = false;
  classic.msaa_samples = 1;
  classic.interpolation = false;
  // The retail scheduler paces ticks from the 60 Hz performance counter.
  // Don't also block the renderer until the next vblank for a late frame.
  // Users can still select the additional wait in the graphics settings.
  classic.vsync = false;
  classic.smooth_effects = false;
  classic.smooth_gradients = false;
  classic.sharp_hud = false;
  classic.texture_edge_fix = false;
  classic.high_precision_textures = false;
  classic.alpha_to_coverage = false;
  host_graphics::set(classic);
  if (!host_graphics::load(host_graphics::default_path(user_root)))
    sgn_vita_log("vita-menu: could not read graphics settings\n");
  host_wide::set_original_4x3(host_graphics::current().original_4x3);
  sgn_vita_log("vita-menu: clock=60 swap_wait=%u\n", unsigned(host_graphics::current().vsync));
  sgn_vita_log("vita-menu: presentation=%s\n",
                   host_wide::original_4x3() ? "PC 4:3" : "wide");
  host_graphics_menu::begin_session(user_root, host_graphics::current(), {});
  static retail::SourceApplicationLiteralData literals;
  int display_owner{};
  HWND window{};
  std::unique_ptr<Renderer> renderer;
  std::exception_ptr window_failure, failure;
  StartupFailure startup;
  constexpr PolygonSubmissionCaptureLimits limits{
      {{20000, 32u * 1024u * 1024u}, 30000}, 16};
  RenderOptions options;
  options.host_graphics = true;
  options.vsync = host_graphics::current().vsync;
  retail::SourceApplicationCore core(
      literals, retail_root, {&display_owner, window}, renderer, window_failure,
      options, limits, startup, std::nullopt);
  window = &display_owner;
  sgn_vita_log("vita-menu: application core ready\n");
  retail::NativeSourceMenuCrt crt(literals.reference(), core.platform());
  crt.initialize();
  PersistenceFileService files(user_root);
  files.format_card(0);
  retail::SourceSaveNativePersistence save(core, crt, files);
  retail::SourceFrontendDataStartupImpl data;
  SourceMenuUnreconstructed remaining;
  MenuMessages messages(core, renderer);
  std::size_t depth{};
  bool retired{};
  auto words = core.window_words();
  words.active_61c374 = 1;
  retail::SourceApplicationMenuComposition composition(
      core, crt, remaining, remaining, files, data, save, remaining,
      {depth, retired},
      [&](retail::SourceApplicationMenuServices &app,
          retail::SourceMainMenuChildren &navigation) {
        app.require_window_message_binding(navigation, words,
                                           core.surface_bridge());
        sgn_vita_log("vita-menu: navigation attached\n");
      },
      [&] { retired = true; });
  int result = 0;
  try {
    (void)composition.run(
        {reinterpret_cast<std::uintptr_t>(&display_owner), 0, 1, ""}, messages);
  } catch (const retail::SourceHostProcessExit &exit) {
    result = static_cast<int>(exit.status);
  } catch (...) {
    failure = std::current_exception();
  }
  messages.finish_rendering();
  // The first exception belongs to the failing source operation. Cleanup
  // may also fail if the source had only partially initialized a scene.
  try {
    composition.finish_host_lifetime();
  } catch (...) {
    if (!failure)
      throw;
  }
  if (failure)
    std::rethrow_exception(failure);
  return result;
}
} // namespace sgn::vita
