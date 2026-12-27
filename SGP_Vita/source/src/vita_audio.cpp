#include "sgn/vita_asset_path.hpp"
#include "sgn/vita_race_music.hpp"
#include "sgn/vita_audio_output.hpp"
#include <psp2/audioout.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/threadmgr.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace sgn::vita
{
namespace
{
constexpr unsigned block_frames = 2048;
constexpr unsigned blocks_per_chunk = 4, chunks = 3;
constexpr unsigned frame_bytes = 4; // interleaved stereo PCM16

std::uint32_t little32(const unsigned char *p)
{
    return p[0] | (unsigned(p[1]) << 8) | (unsigned(p[2]) << 16) | (unsigned(p[3]) << 24);
}

bool read_all(int file, void *buffer, unsigned bytes)
{
    auto *next = static_cast<unsigned char *>(buffer);
    while (bytes)
    {
        const int n = sceIoRead(file, next, bytes);
        if (n <= 0)
            return false;
        next += n;
        bytes -= unsigned(n);
    }
    return true;
}
}

struct RaceMusic::Stream
{
    alignas(64) std::array<std::array<unsigned char, block_frames * frame_bytes * blocks_per_chunk>, chunks> pcm;
    unsigned remaining{};
    int free_slots{-1}, ready_slots{-1};
    std::atomic<bool> read_failed{};
    ~Stream()
    {
        if (ready_slots >= 0) sceKernelDeleteSema(ready_slots);
        if (free_slots >= 0) sceKernelDeleteSema(free_slots);
    }
};

RaceMusic::RaceMusic() = default;

bool RaceMusic::fill_chunk(unsigned slot)
{
    auto &pcm = stream_->pcm[slot];
    unsigned filled = 0;
    while (filled < pcm.size())
    {
        if (!stream_->remaining)
        {
            if (!loop_)
            {
                std::fill(pcm.begin() + filled, pcm.end(), 0);
                return true;
            }
            if (sceIoLseek(file_, data_offset_, SCE_SEEK_SET) < 0)
                return false;
            stream_->remaining = data_size_;
        }
        const auto bytes = std::min(stream_->remaining, unsigned(pcm.size()) - filled);
        if (!read_all(file_, pcm.data() + filled, bytes))
            return false;
        stream_->remaining -= bytes;
        filled += bytes;
    }
    return true;
}

int RaceMusic::apply_levels(int volume, int pan)
{
    if (volume == volume_db_ && pan == pan_db_)
        return 0;
    // DirectSound levels are hundredths of a decibel. Pan attenuates
    // only the opposite channel and -10000 denotes silence.
    const auto channel = [](int db) {
        return db <= -10000 ? 0 : static_cast<int>(std::lround(SCE_AUDIO_OUT_MAX_VOL * std::pow(10.0, db / 2000.0)));
    };
    int levels[]{channel(volume - std::max(0, pan)), channel(volume + std::min(0, pan))};
    const auto flags = static_cast<SceAudioOutChannelFlag>(SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH);
    const int result = sceAudioOutSetVolume(port_, flags, levels);
    if (result == 0)
    {
        volume_db_ = volume;
        pan_db_ = pan;
    }
    return result;
}
int RaceMusic::set_volume_db(int volume) { return apply_levels(volume, pan_db_); }
int RaceMusic::set_pan_db(int pan) { return apply_levels(volume_db_, pan); }

bool RaceMusic::start(const std::filesystem::path &root, std::uint32_t track, bool loop, int initial_volume_db)
{
    if (file_ >= 0 || track < 2 || track > 23)
        return false;
    const auto path = retail_asset_path(root, "sound/Music/Track" + std::to_string(track) + ".wav");
    file_ = sceIoOpen(path.string().c_str(), SCE_O_RDONLY, 0);
    if (file_ < 0)
        return false;
    const auto size = sceIoLseek(file_, 0, SCE_SEEK_END);
    unsigned char header[16]{};
    if (sceIoLseek(file_, 0, SCE_SEEK_SET) < 0 || !read_all(file_, header, 12) ||
        std::memcmp(header, "RIFF", 4) || std::memcmp(header + 8, "WAVE", 4))
        return false;
    const std::int64_t end = 8 + std::int64_t(little32(header + 4));
    if (end > size)
        return false;
    unsigned rate = 0;
    for (std::int64_t at = 12; at + 8 <= end;)
    {
        if (sceIoLseek(file_, at, SCE_SEEK_SET) < 0 || !read_all(file_, header, 8))
            return false;
        const unsigned bytes = little32(header + 4);
        const auto payload = at + 8;
        at = payload + bytes + (bytes & 1u);
        if (at > end)
            return false;
        if (std::memcmp(header, "fmt ", 4) == 0)
        {
            if (bytes < 16 || !read_all(file_, header, 16) || little32(header) != 0x00020001 ||
                little32(header + 12) != 0x00100004)
                return false;
            rate = little32(header + 4);
        }
        else if (std::memcmp(header, "data", 4) == 0)
        {
            data_offset_ = payload;
            data_size_ = bytes;
        }
    }
    if (!data_size_ || data_size_ % frame_bytes || !rate || rate > 48000 ||
        sceIoLseek(file_, data_offset_, SCE_SEEK_SET) < 0)
        return false;
    port_ = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, block_frames, rate, SCE_AUDIO_OUT_MODE_STEREO);
    // Vita opens a BGM port at full gain. Match the source level before
    // handing the first PCM block to the playback thread.
    if (port_ < 0 || set_volume_db(initial_volume_db) != 0)
        return false;
    rate_ = rate;
    loop_ = loop;
    stream_.reset(new (std::nothrow) Stream);
    if (!stream_)
        return false;
    stream_->remaining = data_size_;
    for (unsigned slot = 0; slot < chunks; ++slot)
        if (!fill_chunk(slot))
            return false;
    stream_->free_slots = sceKernelCreateSema("music_free", 0, 0, chunks, nullptr);
    stream_->ready_slots = sceKernelCreateSema("music_ready", 0, chunks, chunks, nullptr);
    if (stream_->free_slots < 0 || stream_->ready_slots < 0)
        return false;
    reader_ = start_audio_thread("race_music_read", prefetch, this, 0x50);
    if (reader_ < 0)
        return false;
    thread_ = start_audio_thread("race_music", play, this, 0x38);
    return thread_ >= 0;
}

int RaceMusic::prefetch(unsigned, void *argument)
{
    auto &m = **static_cast<RaceMusic **>(argument);
    auto &s = *m.stream_;
    for (unsigned slot = 0; !m.stopping_.load(); slot = (slot + 1) % chunks)
    {
        if (sceKernelWaitSema(s.free_slots, 1, nullptr) < 0 || m.stopping_.load())
            break;
        if (!m.fill_chunk(slot))
        {
            s.read_failed.store(true);
            ++music_output.errors;
            sceKernelSignalSema(s.ready_slots, 1);
            return 1;
        }
        sceKernelSignalSema(s.ready_slots, 1);
    }
    return 0;
}

int RaceMusic::play(unsigned, void *argument)
{
    auto &m = **static_cast<RaceMusic **>(argument);
    auto &s = *m.stream_;
    const unsigned period_us = 1000000u * block_frames / m.rate_;
    std::uint64_t previous{};
    std::uint64_t frames_played{};
    bool previous_chunk = false;
    for (unsigned slot = 0; !m.stopping_.load(); slot = (slot + 1) % chunks)
    {
        if (sceKernelPollSema(s.ready_slots, 1) < 0)
        {
            ++music_queue_waits;
            if (sceKernelWaitSema(s.ready_slots, 1, nullptr) < 0)
                break;
        }
        if (s.read_failed.load())
            break;
        for (unsigned i = 0; i < blocks_per_chunk; ++i)
        {
            while (m.paused_.load() && !m.stopping_.load())
            {
                previous = 0;
                sceKernelDelayThread(10000);
            }
            if (m.stopping_.load())
                break;
            const auto now = sceKernelGetProcessTimeWide();
            if (sceAudioOutOutput(m.port_, s.pcm[slot].data() + i * block_frames * frame_bytes) < 0)
            {
                ++music_output.errors;
                return 1;
            }
            music_output.submitted(now, previous, period_us);
            frames_played += block_frames;
            if (!m.loop_ && frames_played >= m.data_size_ / frame_bytes)
            {
                sceAudioOutOutput(m.port_, nullptr);
                m.finished_.store(true);
                return 0;
            }
            // The first output from the next chunk retires the last buffer of
            // its predecessor. The reader may now overwrite that entire chunk.
            if (i == 0 && previous_chunk)
                sceKernelSignalSema(s.free_slots, 1);
        }
        previous_chunk = true;
    }
    sceAudioOutOutput(m.port_, nullptr);
    return 0;
}

RaceMusic::~RaceMusic()
{
    stopping_.store(true);
    if (stream_)
    {
        if (stream_->free_slots >= 0) sceKernelSignalSema(stream_->free_slots, 1);
        if (stream_->ready_slots >= 0) sceKernelSignalSema(stream_->ready_slots, 1);
    }
    for (int id : {thread_, reader_})
    {
        if (id < 0) continue;
        sceKernelWaitThreadEnd(id, nullptr, nullptr);
        sceKernelDeleteThread(id);
    }
    if (port_ >= 0)
        sceAudioOutReleasePort(port_);
    if (file_ >= 0)
        sceIoClose(file_);
}
}
