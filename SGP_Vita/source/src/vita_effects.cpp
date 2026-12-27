// Native stereo effects output for the race host. The gameplay audio driver
// computes positional attenuation, pan and Doppler on its two-channel path.
#include "sgn/platform_audio.hpp"
#include "sgn/retail_audio_catalog.hpp"
#include "sgn/vita_audio_output.hpp"
#include <psp2/audioout.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>

namespace sgn
{
using namespace retail;
namespace
{
constexpr unsigned rate = 48000, frames = 1024;
constexpr AudioResult invalid = static_cast<AudioResult>(0x80070057u);
struct Sound
{
    std::vector<std::int16_t> pcm;
    unsigned channels{}, hz{};
};
struct Voice
{
    std::shared_ptr<const Sound> sound;
    std::uint64_t phase{}, step{}; // 16 fractional bits of a sample frame
    float gain{1}, left{1}, right{1};
    int volume_db{}, pan_db{};
    bool playing{}, loop{};
    std::uint64_t samples_played{};
};
struct MixerLock
{
    SceKernelLwMutexWork work{};
    MixerLock()
    {
        if (sceKernelCreateLwMutex(&work, "race_effects_lock", 0, 0, nullptr) < 0)
            throw FormatError("cannot create effects mutex");
    }
    ~MixerLock() { sceKernelDeleteLwMutex(&work); }
    void lock() { sceKernelLockLwMutex(&work, 1, nullptr); }
    void unlock() { sceKernelUnlockLwMutex(&work, 1); }
};
float amplitude(int hundredths_db)
{
    return hundredths_db <= -10000 ? 0.f : std::pow(10.f, float(hundredths_db) / 2000.f);
}
}

struct WindowsAudioDevice::Impl
{
    MixerLock mutex;
    std::array<Voice, 128> voices{};
    std::atomic<bool> stopping{}, failed{};
    int port{-1}, thread{-1};
    float master;
    explicit Impl(float gain) : master(gain) {}
    Voice *find(AudioBufferId id)
    {
        if (!id.value || id.value > voices.size())
            return nullptr;
        auto &voice = voices[id.value - 1];
        return voice.sound ? &voice : nullptr;
    }
    AudioBufferId allocate(const Voice &v)
    {
        for (unsigned i = 0; i < voices.size(); ++i)
            if (!voices[i].sound)
            {
                voices[i] = v;
                return {i + 1};
            }
        return {};
    }
    void render(std::array<std::int16_t, frames * 2> &output)
    {
        std::array<float, frames * 2> sum{};
        {
            std::lock_guard lock(mutex);
            for (auto &v : voices)
            {
                if (!v.playing)
                    continue;
                const auto &s = *v.sound;
                const std::uint64_t end = (std::uint64_t(s.pcm.size()) / s.channels) << 16;
                const float left = v.gain * v.left, right = v.gain * v.right;
                for (unsigned i = 0; i < frames; ++i)
                {
                    const auto at = static_cast<std::size_t>(v.phase >> 16) * s.channels;
                    sum[2 * i] += s.pcm[at] * left;
                    sum[2 * i + 1] += s.pcm[at + s.channels - 1] * right;
                    ++v.samples_played;
                    v.phase += v.step;
                    if (v.phase >= end)
                    {
                        if (v.loop)
                            v.phase %= end;
                        else
                        {
                            v.playing = false;
                            v.phase = 0;
                            break;
                        }
                    }
                }
            }
        }
        for (unsigned i = 0; i < output.size(); ++i)
            output[i] = static_cast<std::int16_t>(std::clamp(sum[i] * master, -32768.f, 32767.f));
    }
    static int output_thread(unsigned, void *argument)
    {
        auto &self = **static_cast<Impl **>(argument);
        alignas(64) std::array<std::array<std::int16_t, frames * 2>, 2> buffers;
        unsigned slot = 0;
        std::uint64_t previous{};
        while (!self.stopping.load())
        {
            auto &samples = buffers[slot];
            self.render(samples);
            const auto now = sceKernelGetProcessTimeWide();
            if (sceAudioOutOutput(self.port, samples.data()) < 0)
            {
                ++vita::effects_output.errors;
                self.failed.store(true);
                return 1;
            }
            vita::effects_output.submitted(now, previous, 1000000u * frames / rate);
            slot ^= 1;
        }
        sceAudioOutOutput(self.port, nullptr);
        return 0;
    }
    bool start()
    {
        if (port >= 0)
            return thread >= 0 && !failed.load();
        port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, frames, rate, SCE_AUDIO_OUT_MODE_STEREO);
        if (port < 0)
            return false;
        thread = vita::start_audio_thread("race_effects", output_thread, this, 0x38);
        return thread >= 0;
    }
    ~Impl()
    {
        if (thread >= 0)
        {
            stopping.store(true);
            sceKernelWaitThreadEnd(thread, nullptr, nullptr);
            sceKernelDeleteThread(thread);
        }
        if (port >= 0)
            sceAudioOutReleasePort(port);
    }
};
WindowsAudioDevice::WindowsAudioDevice(float gain) : impl_(std::make_unique<Impl>(gain)) {}
WindowsAudioDevice::WindowsAudioDevice(DeferredAudioConstructionOnly, float gain) : WindowsAudioDevice(gain) {}
WindowsAudioDevice::~WindowsAudioDevice() = default;
AudioDeviceInfo WindowsAudioDevice::info() const
{
    return impl_->port >= 0 ? AudioDeviceInfo{2, rate, 3} : AudioDeviceInfo{};
}
std::uint64_t WindowsAudioDevice::source_device_identity() const
{
    return impl_->port < 0 ? 0 : static_cast<std::uint64_t>(impl_->port) + 1;
}
AudioResult WindowsAudioDevice::health() const
{
    return impl_->thread >= 0 && !impl_->failed.load() ? 0 : static_cast<AudioResult>(0x88780078u);
}
std::size_t WindowsAudioDevice::live_buffers() const
{
    std::lock_guard lock(impl_->mutex);
    return std::count_if(impl_->voices.begin(), impl_->voices.end(), [](const Voice &v) { return bool(v.sound); });
}
AudioVoiceInfo WindowsAudioDevice::inspect(AudioBufferId id) const
{
    std::lock_guard lock(impl_->mutex);
    const auto *v = impl_->find(id);
    if (!v)
        throw AudioError(invalid, "unknown effects voice");
    return {v->samples_played, v->playing ? 1u : 0u, 1u, v->playing,
            float(v->step) * rate / (65536.f * v->sound->hz), {v->left, v->right}};
}
AudioSample WindowsAudioDevice::create_sample(PcmWave wave, bool spatial)
{
    if (spatial || (wave.channels != 1 && wave.channels != 2) ||
        (wave.bits_per_sample != 8 && wave.bits_per_sample != 16) || !wave.sample_rate ||
        wave.samples.empty() || wave.samples.size() % (wave.channels * (wave.bits_per_sample / 8)))
        throw FormatError("invalid effects PCM");
    auto sound = std::make_shared<Sound>();
    sound->channels = wave.channels;
    sound->hz = wave.sample_rate;
    sound->pcm.resize(wave.samples.size() / (wave.bits_per_sample / 8));
    if (wave.bits_per_sample == 16)
        std::memcpy(sound->pcm.data(), wave.samples.data(), wave.samples.size());
    else
        for (unsigned i = 0; i < sound->pcm.size(); ++i)
            sound->pcm[i] = static_cast<std::int16_t>((int(wave.samples[i]) - 128) * 256);
    Voice voice{sound, 0, (std::uint64_t(sound->hz) << 16) / rate};
    std::lock_guard lock(impl_->mutex);
    const auto id = impl_->allocate(voice);
    if (!id.value)
        throw FormatError("effects voice pool exhausted");
    return {id, {}, 1, sound->hz};
}
void WindowsAudioDevice::load_catalog(const AssetStore &assets, AudioDriverState &driver, bool spatial)
{
    if (driver.initialized || spatial)
        throw FormatError("effects catalog requires a fresh stereo session");
    if (!impl_->start())
        return;
    auto pending = driver.samples;
    try
    {
        for (const auto &definition : audio_sample_definitions)
            pending[definition.slot] = create_sample(decode_pcm_wave(assets.resource(definition.resource)), false);
    }
    catch (...)
    {
        for (const auto &sample : pending)
            if (sample.buffer.value) release(sample.buffer);
        throw;
    }
    driver.samples = pending;
    driver.spatial_mode = 0;
    driver.initialized = 1;
}
bool WindowsAudioDevice::source_sample_stop_admitted(AudioBufferId id) const
{
    std::lock_guard lock(impl_->mutex);
    return impl_->find(id) != nullptr;
}
AudioResult WindowsAudioDevice::status(AudioBufferId id, std::uint32_t &flags)
{
    std::lock_guard lock(impl_->mutex);
    const auto *v = impl_->find(id);
    if (!v) return invalid;
    flags = v->playing ? (v->loop ? 5u : 1u) : 0u;
    return 0;
}
AudioResult WindowsAudioDevice::duplicate(AudioBufferId id, AudioBufferId &output)
{
    std::lock_guard lock(impl_->mutex);
    const auto *original = impl_->find(id);
    if (!original) return invalid;
    auto copy = *original;
    copy.playing = copy.loop = false;
    copy.phase = 0;
    copy.samples_played = 0;
    output = impl_->allocate(copy);
    return output.value ? 0 : invalid;
}
std::uint32_t WindowsAudioDevice::release(AudioBufferId id)
{
    std::lock_guard lock(impl_->mutex);
    if (auto *v = impl_->find(id)) *v = {};
    return 0;
}
AudioResult WindowsAudioDevice::frequency(AudioBufferId id, std::uint32_t hz)
{
    std::lock_guard lock(impl_->mutex);
    auto *v = impl_->find(id);
    if (!v || (hz && (hz < 100 || hz > 200000))) return invalid;
    v->step = (std::uint64_t(hz ? hz : v->sound->hz) << 16) / rate;
    return 0;
}
AudioResult WindowsAudioDevice::volume(AudioBufferId id, std::int32_t db)
{
    std::lock_guard lock(impl_->mutex);
    auto *v = impl_->find(id);
    if (!v || db < -10000 || db > 0) return invalid;
    if (v->volume_db == db) return 0;
    v->volume_db = db;
    v->gain = amplitude(db);
    return 0;
}
AudioResult WindowsAudioDevice::pan(AudioBufferId id, std::int32_t db)
{
    std::lock_guard lock(impl_->mutex);
    auto *v = impl_->find(id);
    if (!v || db < -10000 || db > 10000) return invalid;
    if (v->pan_db == db) return 0;
    v->pan_db = db;
    v->left = db > 0 ? amplitude(-db) : 1.f;
    v->right = db < 0 ? amplitude(db) : 1.f;
    return 0;
}
AudioResult WindowsAudioDevice::play(AudioBufferId id, std::uint32_t reserved1, std::uint32_t reserved2, std::uint32_t flags)
{
    std::lock_guard lock(impl_->mutex);
    auto *v = impl_->find(id);
    if (!v || reserved1 || reserved2 || flags > 1) return invalid;
    v->loop = flags == 1;
    v->playing = true;
    return 0;
}
AudioResult WindowsAudioDevice::stop(AudioBufferId id)
{
    std::lock_guard lock(impl_->mutex);
    auto *v = impl_->find(id);
    if (!v) return invalid;
    v->playing = false;
    return 0;
}
}
