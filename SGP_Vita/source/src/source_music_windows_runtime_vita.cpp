// NEW HOST (Vita): the source music platform with every device operation
// reporting "no audio device". The Vita host has no WinMM wave device, no
// DirectSound buffer registry, no MMIO transport and no media timers. Each
// class keeps the Windows platform's name and surface (the session binds
// them unconditionally), while the recovered music init/open paths observe
// the same device-absent outcomes they produce on a silent host: music is
// inert and every other race-session subsystem is unaffected.
#include "sgn/source_music_windows_runtime.hpp"
#include "sgn/race_session_platform.hpp"
#include "sgn/race_session.hpp"
#include "sgn/source_boot_config.hpp"
#include <algorithm>
#include <filesystem>

namespace sgn::retail
{
namespace
{
// DirectSound "no driver" — the failure the recovered paths already treat as
// the silent-host case (nonzero test results, music never starts).
constexpr std::uint32_t vita_audio_no_driver = 0x88780078u;
constexpr std::uint32_t winmm_no_device = 2u; // MMSYSERR_NODRIVER
// The Vita filesystem paths are narrow already: the Win32 ANSI best-fit
// conversion reduces to the native spelling itself.
std::string ansi_native_spelling(const std::filesystem::path &path, std::string fallback)
{
    auto text = path.string();
    if (text.empty() || text.size() >= 260)
        return fallback;
    return text;
}
} // namespace

// ---- SourceMusicWaveWinmm: the file boundary reports no device ----
struct SourceMusicWaveWinmm::Impl
{
};
SourceMusicWaveWinmm::SourceMusicWaveWinmm(std::shared_ptr<RaceSessionPlatform>) : impl_(std::make_unique<Impl>()) {}
SourceMusicWaveWinmm::~SourceMusicWaveWinmm() = default;
AudioFileId SourceMusicWaveWinmm::open(AudioStreamState &, std::array<std::uint32_t, 18> &, std::uint32_t)
{
    return AudioFileId{}; // zero identity: the mmio-open failure spelling
}
std::uint32_t SourceMusicWaveWinmm::descend(AudioFileId, SourceMusicWaveChunkAccess &, SourceMusicWaveChunkAccess *,
                                            std::uint32_t)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicWaveWinmm::read(AudioFileId, SourceMusicWaveBytes &, std::uint32_t)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicWaveWinmm::ascend(AudioFileId, SourceMusicWaveChunkAccess &, std::uint32_t)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicWaveWinmm::seek(AudioFileId, std::uint32_t, std::uint32_t)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicWaveWinmm::close(AudioFileId, std::uint32_t)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicWaveWinmm::read_locked(AudioFileId, std::span<std::uint8_t>, std::uint32_t)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicWaveWinmm::open_source_file()
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicWaveWinmm::read_source_stream(std::span<std::uint8_t>, std::uint32_t)
{
    return vita_audio_no_driver;
}

// ---- SourceMusicBufferDirectSound: the registry has no buffers ----
struct SourceMusicBufferDirectSound::Impl
{
};
SourceMusicBufferDirectSound::SourceMusicBufferDirectSound(std::shared_ptr<RaceSessionPlatform>) : impl_(nullptr) {}
SourceMusicBufferDirectSound::~SourceMusicBufferDirectSound() = default;
std::uint32_t SourceMusicBufferDirectSound::create(RaceSessionState &, SourceMusicBufferDescription &,
                                                   AudioMusicBuffer &output, std::uint32_t)
{
    output = AudioMusicBuffer{}; // no buffer identity is ever acquired
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicBufferDirectSound::lock(AudioBufferId, std::uint32_t, std::uint32_t, SourceMusicClearOutputs &,
                                                 std::uint32_t)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicBufferDirectSound::lock_split(AudioBufferId, std::uint32_t, std::uint32_t,
                                                       SourceMusicSplitLockOutputs &, std::uint32_t)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicBufferDirectSound::unlock(AudioBufferId, std::span<std::uint8_t>, std::uint32_t)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicBufferDirectSound::unlock_split(AudioBufferId, std::span<std::uint8_t>, std::uint32_t,
                                                         std::span<std::uint8_t>, std::uint32_t)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicBufferDirectSound::release(AudioBufferId)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicBufferDirectSound::status(AudioBufferId, std::uint32_t &actual_status)
{
    actual_status = 0; // no buffers exist: nothing playing
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicBufferDirectSound::cursors(AudioBufferId, SourceMusicCursorOutputs &outputs)
{
    outputs = SourceMusicCursorOutputs{}; // both optionals stay unset (failed cursors)
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicBufferDirectSound::volume(AudioBufferId, std::int32_t)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicBufferDirectSound::pan(AudioBufferId, std::int32_t)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicBufferDirectSound::play(AudioBufferId, std::uint32_t, std::uint32_t, std::uint32_t)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicBufferDirectSound::stop(AudioBufferId)
{
    return vita_audio_no_driver;
}

// ---- SourceMusicTimerDispatch: no media timers ----
struct SourceMusicTimerDispatch::Impl
{
};
SourceMusicTimerDispatch::SourceMusicTimerDispatch(std::shared_ptr<RaceSessionPlatform>) : impl_(nullptr) {}
SourceMusicTimerDispatch::~SourceMusicTimerDispatch() = default;
std::uint32_t SourceMusicTimerDispatch::start(std::uint32_t, std::uint32_t, std::function<void(std::shared_ptr<RaceSessionPlatform>)>,
                                              std::uint32_t)
{
    return winmm_no_device;
}
std::uint32_t SourceMusicTimerDispatch::kill(std::uint32_t)
{
    return winmm_no_device;
}
std::uint32_t SourceMusicTimerDispatch::start_source(std::uint32_t, std::uint32_t, std::weak_ptr<RaceSessionPlatform>,
                                                     std::weak_ptr<SourceMusicPeriodicIO>, std::weak_ptr<SourceMusicWaveIO>,
                                                     std::uint32_t, std::uint32_t)
{
    return winmm_no_device;
}
void SourceMusicTimerDispatch::check_health() {}

// ---- the path helper: narrow Vita filesystem, same 260-byte contract ----
namespace
{
class MusicOpenVitaPath final : public SourceMusicOpenPathIO
{
    SourceApplicationLiteralRef literals_;
    const NativeSourceBootFilePlatform &files_;

  public:
    MusicOpenVitaPath(SourceApplicationLiteralRef literals, const NativeSourceBootFilePlatform &files)
        : literals_(std::move(literals)), files_(files)
    {
    }
    void fullpath_463f7b(std::span<const char> input, std::array<std::optional<std::uint8_t>, 260> &local) override
    {
        if (input.empty() || input.front() == 0)
        {
            // The source reads the current directory on this branch; the Vita
            // app directory plays that role.
            std::error_code ec;
            const auto cwd = std::filesystem::current_path(ec).string();
            if (ec || cwd.size() >= 260)
                return; // 46A1EA: return null without copying
            for (std::size_t i = 0; i <= cwd.size(); ++i)
                local[i] = static_cast<std::uint8_t>(cwd[i]);
            return;
        }
        if (std::find(input.begin(), input.end(), '\0') == input.end())
            throw SourceMusicWaveUnknown("463F7B input string lacks qualified terminator");
        const std::string_view spelling(input.data());
        // Same relocation as the Windows host (audio-r36): the "<install>" root
        // resolves to the local retail file; the Vita filesystem has no drive
        // letters, so GetFullPathNameA reduces to the relocated spelling.
        const auto relocated = ansi_native_spelling(files_.native_path(spelling), std::string(spelling));
        if (relocated.size() >= 260)
        {
            literals_.write_errno_463fdc();
            throw SourceMusicWaveUnknown("463F7B oversized fullpath output bytes remain unqualified");
        }
        for (std::size_t i = 0; i <= relocated.size(); ++i)
            local[i] = static_cast<std::uint8_t>(relocated[i]);
    }
};
} // namespace

// ---- SourceMusicWindowsRuntime: same recovered steps, failing device ----
SourceMusicWindowsRuntime::SourceMusicWindowsRuntime(std::shared_ptr<RaceSessionPlatform> p,
                                                     SourceApplicationLiteralRef literals)
    : owner_(p), literals_(std::move(literals)), wave_(std::make_shared<SourceMusicWaveWinmm>(p)), buffers_(p),
      timers_(p)
{
}
std::shared_ptr<SourceMusicWindowsRuntime> SourceMusicWindowsRuntime::create_runtime(
    std::shared_ptr<RaceSessionPlatform> p)
{
    if (!p)
        throw std::invalid_argument("music runtime requires platform owner");
    p->require_owner_thread();
    const auto literals = p->source_application_literals(); // same existing weak App binding
    return std::shared_ptr<SourceMusicWindowsRuntime>(new SourceMusicWindowsRuntime(std::move(p), std::move(literals)));
}
std::shared_ptr<RaceSessionPlatform> SourceMusicWindowsRuntime::owner() const
{
    auto p = owner_.lock();
    if (!p)
        throw std::logic_error("music runtime platform expired");
    p->require_owner_thread();
    return p;
}
SourceMusicInitializationResult SourceMusicWindowsRuntime::initialize(SourceMusicTimerCapsReceiving &caps,
                                                                      SourceMusicDriveTypeReceiving &drive,
                                                                      SourceMusicDiskFreeSpaceReceiving &disk)
{
    const auto self = shared_from_this(); // spans source callbacks and unwind
    (void)self;
    return source_music_initialize_45fda0(owner(), caps, drive, disk, *wave_, *this);
}
void SourceMusicWindowsRuntime::close_source()
{
    const auto platform = owner();
    vita_music_.reset();
    platform->state().audio_stream.playback_active = 0;
}
void SourceMusicWindowsRuntime::stop_music()
{
    const auto platform = owner();
    vita_music_.reset();
    platform->state().audio_stream.playback_active = 0;
}
SourceMusicOpenResult SourceMusicWindowsRuntime::open_source(std::span<const char> input, SourceMusicOpenArguments args,
                                                             SourceMusicTimerCapsReceiving &caps,
                                                             SourceMusicDriveTypeReceiving &drive,
                                                             SourceMusicDiskFreeSpaceReceiving &disk)
{
    const auto self = shared_from_this();
    (void)self;
    const auto p = owner();
    const NativeSourceBootFilePlatform files(p->retail_root(), p->state().boot_config);
    MusicOpenVitaPath path(literals_, files);
    return source_music_open_45fb50(owner(), input, args, path, caps, drive, disk, *wave_, *this);
}
void SourceMusicWindowsRuntime::check_health()
{
    const auto p = owner();
    (void)p;
    if (vita_music_ && vita_music_->finished())
        stop_music();
    timers_.check_health();
}

// ---- SourceMusicPeriodicIO / SourceMusicInitializationIO: no device ----
std::uint32_t SourceMusicWindowsRuntime::create(RaceSessionState &, SourceMusicBufferDescription &,
                                                AudioMusicBuffer &output, std::uint32_t)
{
    output = AudioMusicBuffer{}; // no buffer identity is ever acquired
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicWindowsRuntime::lock(AudioBufferId, std::uint32_t, std::uint32_t, SourceMusicClearOutputs &,
                                              std::uint32_t)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicWindowsRuntime::unlock(AudioBufferId, std::span<std::uint8_t>, std::uint32_t)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicWindowsRuntime::release(AudioBufferId)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicWindowsRuntime::end_period(std::uint32_t)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicWindowsRuntime::exchange_flags(std::uint32_t &actual_flags, std::uint32_t value)
{
    actual_flags = value; // the source stores before any child call
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicWindowsRuntime::kill_timer(std::uint32_t)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicWindowsRuntime::stop_buffer(AudioBufferId)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicWindowsRuntime::set_position(AudioBufferId, std::uint32_t)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicWindowsRuntime::get_status(AudioBufferId, std::uint32_t &actual_status)
{
    actual_status = 0; // no buffers exist: nothing playing
    return vita_audio_no_driver;
}
std::uint16_t SourceMusicWindowsRuntime::volume_word_4897f8()
{
    return 0;
}
std::uint32_t SourceMusicWindowsRuntime::set_volume(AudioBufferId, std::int32_t)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicWindowsRuntime::play(AudioBufferId, std::uint32_t, std::uint32_t, std::uint32_t)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicWindowsRuntime::read_locked(AudioFileId, std::span<std::uint8_t>, std::uint32_t)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicWindowsRuntime::start_timer(std::uint32_t, std::uint32_t, std::weak_ptr<RaceSessionPlatform>,
                                                     std::uint32_t, std::uint32_t)
{
    return winmm_no_device;
}
std::uint32_t SourceMusicWindowsRuntime::cursors(AudioBufferId, SourceMusicCursorOutputs &outputs)
{
    outputs = SourceMusicCursorOutputs{}; // both optionals stay unset (failed cursors)
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicWindowsRuntime::milliseconds()
{
    return 0;
}
std::uint32_t SourceMusicWindowsRuntime::lock_split(AudioBufferId, std::uint32_t, std::uint32_t,
                                                    SourceMusicSplitLockOutputs &, std::uint32_t)
{
    return vita_audio_no_driver;
}
std::uint32_t SourceMusicWindowsRuntime::unlock_split(AudioBufferId, std::span<std::uint8_t>, std::uint32_t,
                                                      std::span<std::uint8_t>, std::uint32_t)
{
    return vita_audio_no_driver;
}
void SourceMusicWindowsRuntime::completion_thread(std::weak_ptr<RaceSessionPlatform>, std::uint32_t, std::uint32_t,
                                                  std::optional<std::uint32_t> &thread_id_output)
{
    // No completion thread exists; the output cell stays unset exactly like a
    // failed source CreateThread.
    thread_id_output.reset();
}
} // namespace sgn::retail
