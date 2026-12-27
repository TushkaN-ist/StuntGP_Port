// Windows-only platform services referenced by the shared race session graph.
// The Vita host uses SceCtrl for input and vita_effects.cpp for stereo voices.
#include "sgn/platform_audio.hpp"
#include "sgn/race_session.hpp"
#include "sgn/source_audio_sample_creator.hpp"
#include "sgn/source_audio_catalog_load.hpp"
#include "sgn/window_input_owner.hpp"
#include "sgn/menu_directinput_startup.hpp"
#include "sgn/menu_directinput_acquisition.hpp"
#include "sgn/source_force_feedback.hpp"
#include "sgn/source_music_period_host.hpp"
#include "sgn/source_native_crt.hpp"

struct IDirectInputDevice2A;

namespace sgn
{
using namespace retail;
namespace
{
constexpr AudioResult no_driver = static_cast<AudioResult>(0x88780078u); // DSERR_NODRIVER
constexpr std::uint32_t winmm_no_device = 2u;                            // MMSYSERR_NODRIVER
} // namespace

void WindowsAudioDevice::prepare_host_backend() {}
bool WindowsAudioDevice::host_backend_ready() const
{
    // The native device opens its output port when the catalogue loads.
    return true;
}
AudioResult WindowsAudioDevice::create_source_default_device(AudioDeviceId &)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::set_source_cooperative_level(AudioDeviceId, std::uintptr_t, std::uint32_t)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::create_source_primary_buffer(AudioDeviceId, const AudioBufferRequest &, AudioPrimaryId &)
{
    return no_driver;
}
std::uint64_t WindowsAudioDevice::source_primary_identity() const
{
    return 0;
}
retail::SourceAudioPrimaryFormatResult WindowsAudioDevice::complete_source_primary_format(
    AudioDeviceId, AudioPrimaryId &, const std::uint32_t &, std::uint32_t &, std::uint32_t &)
{
    return {};
}
retail::SourceAudioListenerAcquisitionOutcome WindowsAudioDevice::acquire_source_listener_after_primary_format(
    AudioPrimaryId &, AudioListenerId &, const std::uint32_t &, std::uint32_t &)
{
    return {};
}
std::uint64_t WindowsAudioDevice::source_listener_identity() const
{
    return 0;
}
retail::SourceAudioSamplesBoundary WindowsAudioDevice::configure_source_listener_after_query(const AudioListenerId &)
{
    return {};
}
retail::SourceAudioSampleCreationResult WindowsAudioDevice::create_source_sample_buffer(AudioDeviceId, AudioSample &,
                                                                                       const AudioSampleLoadFields &,
                                                                                       bool, std::uint32_t)
{
    return {};
}
retail::SourceAudioSampleLoadResult WindowsAudioDevice::load_source_sample(const AudioDeviceId &, AudioSample &,
                                                                           AudioSampleLoadFields &,
                                                                           const AssetStore &, std::string_view,
                                                                           const std::uint32_t &, std::uint32_t)
{
    return {};
}
retail::SourceAudioCatalogLoadResult WindowsAudioDevice::load_source_catalog(
    AudioDriverState &, AudioSampleLoadStorage &, std::array<std::uint32_t, 72> &, const AudioDeviceId &,
    const AssetStore &, const std::uint32_t &)
{
    return {};
}
AudioResult WindowsAudioDevice::source_query_audio_property(AudioSpatialId, const AudioPropertyGuid &, AudioPropertyId &)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::source_audio_property_support(AudioPropertyId, const AudioPropertyGuid &, std::uint32_t,
                                                             std::uint32_t &)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::source_set_audio_property(AudioPropertyId, const AudioPropertyGuid &, std::uint32_t,
                                                          std::span<const std::uint8_t>, std::span<const std::uint8_t>)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::source_sample_status(AudioBufferId id, std::uint32_t &flags, std::uint32_t)
{
    return status(id, flags);
}
AudioResult WindowsAudioDevice::source_sample_duplicate(AudioDeviceId, AudioBufferId id, AudioBufferId &out, std::uint32_t)
{
    return duplicate(id, out);
}
AudioResult WindowsAudioDevice::source_sample_query_spatial(AudioBufferId, AudioSpatialId &)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::source_sample_spatial_mode(AudioSpatialId, std::uint32_t, std::uint32_t)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::source_sample_frequency(AudioBufferId id, std::uint32_t hz, std::uint32_t)
{
    return frequency(id, hz);
}
AudioResult WindowsAudioDevice::source_sample_volume(AudioBufferId id, std::int32_t db, std::uint32_t)
{
    return volume(id, db);
}
AudioResult WindowsAudioDevice::source_sample_pan(AudioBufferId id, std::int32_t db, std::uint32_t)
{
    return pan(id, db);
}
AudioResult WindowsAudioDevice::source_sample_play(AudioBufferId id, std::uint32_t flags, std::uint32_t)
{
    return play(id, 0, 0, flags);
}
AudioResult WindowsAudioDevice::source_sample_spatial_parameters(AudioSpatialId, const AudioSpatialParameters &,
                                                                 std::uint32_t, std::uint32_t)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::source_sample_spatial_position(AudioSpatialId, Vec3, std::uint32_t, std::uint32_t)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::source_sample_spatial_velocity(AudioSpatialId, Vec3, std::uint32_t, std::uint32_t)
{
    return no_driver;
}
std::uint32_t WindowsAudioDevice::source_sample_release(AudioBufferId id, std::uint32_t)
{
    return release(id);
}
std::uint32_t WindowsAudioDevice::source_sample_release_spatial(AudioSpatialId)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::source_sample_listener_position(AudioListenerId, Vec3)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::source_sample_listener_velocity(AudioListenerId, Vec3)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::source_sample_listener_orientation(AudioListenerId, Vec3, Vec3)
{
    return no_driver;
}
AudioListenerId WindowsAudioDevice::listener() const
{
    return {};
}
AudioResult WindowsAudioDevice::query_spatial(AudioBufferId, AudioSpatialId &)
{
    return no_driver;
}
std::uint32_t WindowsAudioDevice::release_spatial(AudioSpatialId)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::spatial_parameters(AudioSpatialId, const AudioSpatialParameters &, std::uint32_t)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::spatial_mode(AudioSpatialId, std::uint32_t, std::uint32_t)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::spatial_position(AudioSpatialId, Vec3, std::uint32_t)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::spatial_velocity(AudioSpatialId, Vec3, std::uint32_t)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::listener_position(AudioListenerId, Vec3, std::uint32_t)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::listener_velocity(AudioListenerId, Vec3, std::uint32_t)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::listener_orientation(AudioListenerId, Vec3, Vec3, std::uint32_t)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::enumerate(AudioEnumerationReceiver &)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::create_default_device(AudioDeviceId &)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::cooperative_level(AudioDeviceId, std::uint64_t, std::uint32_t)
{
    return no_driver;
}
std::uint32_t WindowsAudioDevice::release_device(AudioDeviceId)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::create_buffer(AudioDeviceId, const AudioBufferRequest &, AudioBufferId &)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::create_music_buffer(AudioDeviceId, const AudioBufferRequest &, AudioMusicBuffer &)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::query_spatial_buffer(AudioBufferId, AudioSpatialId &)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::lock_buffer(AudioBufferId, std::uint32_t, std::uint32_t, AudioBufferMemory &,
                                            std::uint32_t)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::unlock_buffer(AudioBufferId, std::span<std::uint8_t>, std::span<std::uint8_t>)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::capabilities(AudioDeviceId, std::span<std::uint32_t, 24>)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::primary_format(AudioPrimaryId, AudioWaveFormat &, std::uint32_t, std::uint32_t &)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::set_primary_format(AudioPrimaryId, const AudioWaveFormat &)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::query_listener(AudioPrimaryId, AudioListenerId &)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::listener_doppler(AudioListenerId, float, std::uint32_t)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::listener_rolloff(AudioListenerId, float, std::uint32_t)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::listener_distance(AudioListenerId, float, std::uint32_t)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::set_play_cursor(AudioBufferId, std::uint32_t)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::play_cursors(AudioBufferId, std::uint32_t &, std::uint32_t &)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::query_audio_property(AudioSpatialId, const AudioPropertyGuid &, AudioPropertyId &)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::audio_property_support(AudioPropertyId, const AudioPropertyGuid &, std::uint32_t,
                                                       std::uint32_t &)
{
    return no_driver;
}
AudioResult WindowsAudioDevice::set_audio_property(AudioPropertyId, const AudioPropertyGuid &, std::uint32_t,
                                                   std::span<const std::uint8_t>, std::span<const std::uint8_t>)
{
    return no_driver;
}

// ---- WindowsAudioStreamPlatform: the stream transport is inert ----
struct WindowsAudioStreamPlatform::Impl
{
};
WindowsAudioStreamPlatform::WindowsAudioStreamPlatform(WindowsAudioDevice &)
    : impl_(std::make_unique<Impl>())
{
}
WindowsAudioStreamPlatform::WindowsAudioStreamPlatform(WindowsAudioDevice &, const std::filesystem::path &)
    : impl_(std::make_unique<Impl>())
{
}
WindowsAudioStreamPlatform::~WindowsAudioStreamPlatform() = default;
void WindowsAudioStreamPlatform::cancel_pending_callbacks() noexcept {}
void WindowsAudioStreamPlatform::check_health() const {}
std::size_t WindowsAudioStreamPlatform::live_files() const noexcept
{
    return 0;
}
std::size_t WindowsAudioStreamPlatform::live_timers() const noexcept
{
    return 0;
}
std::uint32_t WindowsAudioStreamPlatform::kill_timer(std::uint32_t)
{
    return winmm_no_device;
}
std::uint32_t WindowsAudioStreamPlatform::end_timer_period(std::uint32_t)
{
    return winmm_no_device;
}
AudioResult WindowsAudioStreamPlatform::set_play_cursor(AudioBufferId, std::uint32_t)
{
    return no_driver;
}
std::int32_t WindowsAudioStreamPlatform::seek_wave(AudioFileId, std::int32_t, std::int32_t)
{
    return -1;
}
std::uint32_t WindowsAudioStreamPlatform::close_wave(AudioFileId, std::uint32_t)
{
    return winmm_no_device;
}
std::uint32_t WindowsAudioStreamPlatform::resource_length(std::string_view)
{
    return 0;
}
bool WindowsAudioStreamPlatform::full_path(std::string_view, std::span<std::uint8_t, 260>)
{
    return false;
}
std::uint32_t WindowsAudioStreamPlatform::timer_capabilities(std::uint32_t &minimum, std::uint32_t &maximum)
{
    minimum = 0;
    maximum = 0;
    return winmm_no_device;
}
std::uint32_t WindowsAudioStreamPlatform::begin_timer_period(std::uint32_t)
{
    return winmm_no_device;
}
std::uint32_t WindowsAudioStreamPlatform::drive_type(std::string_view)
{
    return 1; // DRIVE_NO_ROOT_DIR: no volumes on the Vita host
}
bool WindowsAudioStreamPlatform::disk_sector_bytes(std::string_view, std::uint32_t &)
{
    return false;
}
AudioFileId WindowsAudioStreamPlatform::open_wave(std::span<const std::uint8_t, 260>, std::uint32_t, std::uint32_t)
{
    return {};
}
std::uint32_t WindowsAudioStreamPlatform::descend_wave(AudioFileId, AudioWaveChunk &, const AudioWaveChunk *,
                                                       std::uint32_t)
{
    return winmm_no_device;
}
std::uint32_t WindowsAudioStreamPlatform::ascend_wave(AudioFileId, AudioWaveChunk &, std::uint32_t)
{
    return winmm_no_device;
}
std::int32_t WindowsAudioStreamPlatform::read_wave(AudioFileId, std::span<std::uint8_t>)
{
    return -1;
}
std::uint32_t WindowsAudioStreamPlatform::start_timer(std::uint32_t, std::uint32_t, std::function<void()>,
                                                      std::uint32_t)
{
    return winmm_no_device;
}
void WindowsAudioStreamPlatform::start_open_worker(std::function<void()>) {}
void WindowsAudioStreamPlatform::invoke_completion(std::uint32_t, std::uint32_t) {}
std::uint32_t WindowsAudioStreamPlatform::milliseconds()
{
    return 0;
}
} // namespace sgn

namespace sgn::retail
{
namespace
{
constexpr AudioResult no_driver = static_cast<AudioResult>(0x88780078u); // DSERR_NODRIVER
constexpr std::uint32_t winmm_no_device = 2u;                            // MMSYSERR_NODRIVER
} // namespace

// ---- force feedback: no DirectInput effect backend ----
SourceForceFeedbackWorld::SourceForceFeedbackWorld(RaceSession &session, SourceInputStorage &input,
                                                   Win32MenuDirectInputStartup &startup)
    : SourceForceFeedbackWorld(*session.shared_platform(), input, startup)
{
}
SourceForceFeedbackWorld::SourceForceFeedbackWorld(RaceSessionPlatform &platform, SourceInputStorage &input,
                                                   Win32MenuDirectInputStartup &startup)
    : platform(platform), input(input), startup(startup)
{
}
void require_force_feedback_dispatch_binding(const SourceInputWorld &, SourceForceFeedbackWorld &) {}
void force_feedback_410a10(SourceForceFeedbackWorld &, unsigned) {}

// ---- the WinMM music period calls: no media timer device ----
namespace
{
class VitaPeriodCalls final : public SourceMusicPeriodCalls
{
  public:
    std::uint32_t begin(std::uint32_t) noexcept override
    {
        return winmm_no_device;
    }
    std::uint32_t end(std::uint32_t) noexcept override
    {
        return winmm_no_device;
    }
};
} // namespace
std::shared_ptr<SourceMusicPeriodCalls> make_installed_music_period_calls()
{
    return std::make_shared<VitaPeriodCalls>();
}

} // namespace sgn::retail
