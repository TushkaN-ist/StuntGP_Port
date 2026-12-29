// PSP backend for the Vita race's stereo WindowsAudioDevice interface.
// The original audio driver owns attenuation, Doppler, voice choice and pan.
#include "effects.hpp"
#include "sgn/platform_audio.hpp"
#include "sgn/retail_audio_catalog.hpp"
#include <pspaudio.h>
#include <pspkernel.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace {
using namespace sgn;
using namespace sgn::retail;
constexpr unsigned rate=44100, frames=1024, period=1000000u*frames/rate;
constexpr unsigned frac=14, unit=1u<<frac;
constexpr int scale=4096;
constexpr AudioResult invalid=static_cast<AudioResult>(0x80070057u);
constexpr AudioResult unavailable=static_cast<AudioResult>(0x88780078u);

struct Clip {
    const unsigned char *data{};
    unsigned end{},hz{},slot{};
};
Clip pcm(std::span<const unsigned char> data,unsigned hz,unsigned slot)
{
    // All catalogue WAVs are little-endian mono PCM16. The longest clip
    // exceeds 65535 samples, so use 18.14 phase with room for one step.
    if (!hz || hz>200000 || data.empty() || (data.size()&1) ||
        data.size()/2 >= (1u<<(32-frac))-5 || (uintptr_t(data.data())&1))
        throw FormatError("invalid PSP effect sample");
    return {data.data(),unsigned(data.size()/2)<<frac,hz,slot};
}
Clip wave(std::span<const unsigned char> bytes,unsigned slot)
{
    // Archive::data retains its backing until after the audio device dies.
    // Keep views into that WAD instead of a second three-megabyte PCM bank.
    auto word=[&](unsigned at){ unsigned v; std::memcpy(&v,bytes.data()+at,4); return v; };
    if (bytes.size()<12 || std::memcmp(bytes.data(),"RIFF",4) ||
        word(4)!=bytes.size()-8 || std::memcmp(bytes.data()+8,"WAVE",4))
        throw FormatError("invalid effects RIFF header");
    unsigned hz=0;
    std::span<const unsigned char> data;
    for (unsigned at=12;at<bytes.size();) {
        if (bytes.size()-at<8) throw FormatError("short WAV chunk");
        const auto size=word(at+4);
        const auto *tag=bytes.data()+at;
        at+=8;
        if (size>bytes.size()-at || (size&1)>bytes.size()-at-size)
            throw FormatError("invalid WAV chunk size");
        if (!std::memcmp(tag,"fmt ",4)) {
            if (hz || size<16 || word(at)!=0x00010001 || word(at+12)!=0x00100002 ||
                !word(at+4) || word(at+8)!=2*word(at+4))
                throw FormatError("expected PCM16 mono effect");
            hz=word(at+4);
        } else if (!std::memcmp(tag,"data",4)) {
            if (!data.empty()) throw FormatError("duplicate WAV data");
            data=bytes.subspan(at,size);
        }
        at+=size+(size&1);
    }
    return pcm(data,hz,slot);
}
struct Lock {
    SceLwMutexWorkarea work{};
    Lock() {
        if (sceKernelCreateLwMutex(&work,"sgp voices",0,0,nullptr)<0)
            throw FormatError("cannot create PSP effects mutex");
    }
    ~Lock() { sceKernelDeleteLwMutex(&work); }
    void lock() { sceKernelLockLwMutex(&work,1,nullptr); }
    void unlock() { sceKernelUnlockLwMutex(&work,1); }
};
unsigned step_for(unsigned hz) { return unsigned(hz*(float(unit)/rate)+.5f); }
struct Voice {
    Clip sound{};
    unsigned phase{},step{};
    int volume{},pan{};
    int left{scale},right{scale};
    bool playing{},loop{};
    std::uint64_t played{};
};
struct Stats {
    unsigned blocks{},nonzero{},late{},errors{},max_gap{},max_voices{},starts{},peak{},limited{};
    unsigned mix_us{},max_mix_us{},engine{},turbo{},hits{},start_beeps{},skids{},road{},gears{};
};
struct MenuStats {
    unsigned requests{},starts{},mixed{},overlaps{},moves{},move_repeats{},steals{},moves_mixed{};
    void account(const Voice &v) {
        if(!v.played || v.sound.slot<51 || v.sound.slot>71)return;
        ++mixed;
        moves_mixed+=v.sound.slot==51;
    }
};
MenuStats last_menu;
alignas(64) short buffers[2][frames*2];
struct Mixer {
    Lock mutex;
    std::array<Voice,128> voices{};
    std::vector<Bytes> owned;
    std::atomic<bool> stopping{},paused{},failed{};
    int port{-1},thread{-1};
    Stats stats{};
    MenuStats menu{};
    unsigned catalog{};
    // Volume and pan are hundredths of a decibel. Combine the two in dB
    // once per change. No logarithms or floating point in the mixing loop.
    std::array<unsigned short,10001> levels{};
    explicit Mixer(float gain) {
        if (gain>0) {
            float amp=gain*scale;
            for (auto &level:levels) { level=unsigned(amp+.5f); amp*=.99884936994f; }
        }
    }
    void gains(Voice &v) const {
        v.left=levels[std::min(10000,-v.volume+std::max(0,v.pan))];
        v.right=levels[std::min(10000,-v.volume-std::min(0,v.pan))];
    }
    Voice *find(AudioBufferId id) {
        if (!id.value || id.value>voices.size()) return nullptr;
        Voice &v=voices[id.value-1];
        return v.sound.data ? &v : nullptr;
    }
    AudioBufferId allocate(const Voice &voice) {
        for (unsigned i=0;i<voices.size();++i)
            if (!voices[i].sound.data) { voices[i]=voice; return {i+1}; }
        return {};
    }
    AudioSample add(Clip c) {
        Voice v{c,0,step_for(c.hz)};
        gains(v);
        auto id=allocate(v);
        if (!id.value) throw FormatError("PSP effects voice limit");
        return {id,{},1,c.hz};
    }
    void render(short *out) {
        if (paused.load()) { std::memset(out,0,frames*4); return; }
        int mix[frames*2]{};
        unsigned active=0;
        {
            std::lock_guard lock(mutex);
            for (auto &v:voices) {
                if (!v.playing) continue;
                const auto *data=static_cast<const unsigned char *>(__builtin_assume_aligned(v.sound.data,2));
                const auto end=v.sound.end,step=v.step;
                const int left=v.left,right=v.right;
                unsigned phase=v.phase,done=frames;
                // Silent loops still need to advance their playheads.
                if (!(left|right)) {
                    const unsigned count=(end-phase-1)/step+1;
                    if (count<=frames && !v.loop) { v.playing=false; phase=0; done=count; }
                    else phase=unsigned((std::uint64_t(phase)+frames*step)%end);
                } else {
                    ++active;
                    // Bound a continuous run once per voice/loop, instead
                    // of testing the end of the clip at every sample.
                    unsigned i=0;
                    while (i<frames) {
                        const unsigned remaining=frames-i;
                        const unsigned span=remaining*step;
                        const unsigned count=span<=end-phase ? remaining : 1+(end-phase-1)/step;
                        int *dst=mix+i*2;
                        const auto add_frame=[&] {
                            short value;
                            std::memcpy(&value,data+2*(phase>>frac),2);
                            // Preserve 7 fractional bits while summing up to 128 voices.
                            dst[0]+=(value*left)>>5;
                            dst[1]+=(value*right)>>5;
                            dst+=2;
                            phase+=step;
                        };
                        for (unsigned k=0;k<count/4;++k) {
                            add_frame();add_frame();add_frame();add_frame();
                        }
                        for (unsigned k=0;k<(count&3);++k)add_frame();
                        i+=count;
                        if (phase<end) break;
                        if (!v.loop) { done=i; phase=0; v.playing=false; break; }
                        phase-=end;
                        if (phase>=end) phase%=end;
                    }
                }
                v.phase=phase;
                v.played+=done;
            }
        }
        stats.max_voices=std::max(stats.max_voices,active);
        unsigned peak=0,limited=0;
        for (unsigned i=0;i<frames*2;++i) {
            const int v=(mix[i]+64)>>7;
            int magnitude=std::abs(v);
            // Transparent up to the knee. Overlapping impacts approach
            // 19968 smoothly, leaving 12288 plus headroom for the SRC bus.
            if (magnitude>14336) {
                magnitude=19968-(5632*5632)/(magnitude-14336+5632);
                ++limited;
            }
            out[i]=short(v<0 ? -magnitude : magnitude);
            peak=std::max(peak,unsigned(magnitude));
        }
        stats.peak=std::max(peak,stats.peak);
        stats.limited+=limited;
        stats.nonzero+=peak!=0;
    }
    static int output(SceSize,void *arg) {
        auto &m=**static_cast<Mixer **>(arg);
        auto &s=m.stats;
        unsigned prev=0;
        while (!m.stopping.load()) {
            auto *buf=buffers[s.blocks&1];
            const unsigned start=sceKernelGetSystemTimeLow();
            m.render(buf);
            const unsigned now=sceKernelGetSystemTimeLow();
            if (sceAudioOutputBlocking(m.port,PSP_AUDIO_VOLUME_MAX,buf)<0) {
                ++s.errors; m.failed.store(true); break;
            }
            if (prev) {
                const unsigned gap=now-prev;
                s.late+=gap>period+period/2;
                s.max_gap=std::max(s.max_gap,gap);
            }
            s.mix_us+=now-start;
            s.max_mix_us=std::max(s.max_mix_us,now-start);
            prev=now;
            ++s.blocks;
        }
        return 0;
    }
    void start() {
        port=sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL,frames,PSP_AUDIO_FORMAT_STEREO);
        if (port<0) throw FormatError("cannot reserve PSP effects channel");
        thread=sceKernelCreateThread("SGP effects",output,17,24576,PSP_THREAD_ATTR_USER,nullptr);
        Mixer *self=this;
        if (thread<0 || sceKernelStartThread(thread,sizeof(self),&self)<0) {
            if (thread>=0) sceKernelDeleteThread(thread);
            thread=-1;
            stop();
            throw FormatError("cannot start PSP effects thread");
        }
    }
    void stop() {
        if (thread>=0) {
            stopping.store(true);
            sceKernelWaitThreadEnd(thread,nullptr);
            sceKernelDeleteThread(thread);
            thread=-1;
        }
        if (port>=0) {
            for (unsigned i=0;i<80 && sceAudioGetChannelRestLen(port)>0;++i)
                sceKernelDelayThread(1000);
            if (sceAudioChRelease(port)<0) ++stats.errors;
            port=-1;
        }
    }
    ~Mixer() { stop(); }
};
Mixer *current{};
}

namespace sgpaudio {
void start() { if (current) current->start(); }
void pause(bool paused) {
    if(!current)return;
    current->paused.store(paused);
    // Muting the front end discards its pending cues. A later unmute
    // must not replay old key presses. Race pause still freezes cursors.
    if(paused && !mode && current->menu.requests) {
        std::lock_guard lock(current->mutex);
        for(auto &v:current->voices)
            if(v.sound.slot>=51 && v.sound.slot<=71)v.playing=false;
    }
}
void menu_sound(sgn::retail::AudioBufferId id) {
    auto *m=current;
    if(!m || !mode || m->paused.load())return;
    std::lock_guard lock(m->mutex);
    auto &s=m->menu;
    ++s.requests;
    auto *source=m->find(id);
    if(!source || source->sound.slot<51 || source->sound.slot>71)return;
    const bool move=source->sound.slot==51;
    bool overlap=source->playing;
    auto *voice=source;
    // Vita 461150 duplicates a busy menu sample. Use the same 32
    // scratch voices immediately after the menu catalogue. Each copy
    // reads the original WAD bytes with its own cursor and lifetime.
    const unsigned end=std::min(unsigned(m->voices.size()),m->catalog+32);
    for(unsigned i=m->catalog;i<end;++i) {
        auto &copy=m->voices[i];
        if(source->playing) {
            if(!copy.playing) { voice=&copy; break; }
        } else if(copy.playing && copy.sound.slot==source->sound.slot) {
            // The original has finished but a later duplicate is audible.
            overlap=true;
            break;
        }
    }
    // If a script exhausts the pool, restart the original on this key.
    s.steals+=voice->playing;
    s.overlaps+=overlap;
    s.move_repeats+=move && overlap;
    // A nonzero playhead counter proves the old start reached the mixer.
    // Account for it before reusing the voice, outside the audio hot loop.
    s.account(*voice);
    if(voice!=source)*voice=*source;
    voice->phase=0;
    voice->played=0;
    voice->loop=false;
    voice->playing=true;
    ++m->stats.starts;
    ++s.starts;
    s.moves+=move;
}
void stop() {
    last_menu={};
    if(!current)return;
    current->stop();
    if(current->menu.requests) {
        // Thread joined. Count the last use of each voice before the menu
        // releases its device and the backing archive.
        last_menu=current->menu;
        for(const auto &v:current->voices)last_menu.account(v);
    }
}
void menu_report(char *out,unsigned size) {
    const auto &s=last_menu;
    std::snprintf(out,size,
        "MENU_SFX requests=%u starts=%u mixed=%u overlaps=%u moves=%u move_repeats=%u steals=%u moves_mixed=%u",
        s.requests,s.starts,s.mixed,s.overlaps,s.moves,s.move_repeats,s.steals,s.moves_mixed);
    last_menu={};
}
void report(char *out,unsigned size) {
    if (!current) { std::snprintf(out,size,"SFX catalog=0"); return; }
    const auto &s=current->stats;
    std::snprintf(out,size,
        "SFX catalog=%u rate=%u frames=%u blocks=%u nonzero=%u late=%u errors=%u max_gap_us=%u "
        "mix_us=%u max_mix_us=%u voices=%u peak=%u limited=%u starts=%u engines=%u turbo=%u hits=%u "
        "beeps=%u skids=%u road=%u gears=%u",
        current->catalog,rate,frames,s.blocks,s.nonzero,s.late,s.errors,s.max_gap,
        s.mix_us,s.max_mix_us,s.max_voices,s.peak,s.limited,s.starts,s.engine,s.turbo,s.hits,
        s.start_beeps,s.skids,s.road,s.gears);
}
}

namespace sgn {
using namespace retail;
struct WindowsAudioDevice::Impl : Mixer { using Mixer::Mixer; };
WindowsAudioDevice::WindowsAudioDevice(float gain) : impl_(std::make_unique<Impl>(gain)) {}
WindowsAudioDevice::WindowsAudioDevice(DeferredAudioConstructionOnly,float gain) : WindowsAudioDevice(gain) {}
WindowsAudioDevice::~WindowsAudioDevice() {
    if (current==impl_.get()) current=nullptr;
}
AudioDeviceInfo WindowsAudioDevice::info() const { return {2,rate,3}; }
std::uint64_t WindowsAudioDevice::source_device_identity() const { return impl_->port+1; }
AudioResult WindowsAudioDevice::health() const { return impl_->failed.load() ? unavailable : 0; }
std::size_t WindowsAudioDevice::live_buffers() const {
    std::lock_guard lock(impl_->mutex);
    return std::count_if(impl_->voices.begin(),impl_->voices.end(),[](auto &v){return v.sound.data;});
}
AudioVoiceInfo WindowsAudioDevice::inspect(AudioBufferId id) const {
    std::lock_guard lock(impl_->mutex);
    auto *v=impl_->find(id);
    if (!v) throw AudioError(invalid,"unknown PSP voice");
    return {v->played,unsigned(v->playing),1u,v->playing,
            float(v->step)*rate/(float(unit)*v->sound.hz),{float(v->left)/scale,float(v->right)/scale}};
}
AudioSample WindowsAudioDevice::create_sample(PcmWave wave,bool spatial) {
    if (spatial || wave.channels!=1 || wave.bits_per_sample!=16)
        throw FormatError("expected PCM16 mono effect");
    std::lock_guard lock(impl_->mutex);
    auto c=pcm(wave.samples,wave.sample_rate,0);
    impl_->owned.emplace_back(std::move(wave.samples));
    return impl_->add(c);
}
void WindowsAudioDevice::load_catalog(const AssetStore &assets,AudioDriverState &d,bool spatial) {
    if (spatial || d.initialized || current) throw FormatError("expected fresh stereo session");
    for (auto &def:audio_sample_definitions) {
        d.samples[def.slot]=impl_->add(wave(assets.resource(def.resource),def.slot));
        ++impl_->catalog;
    }
    d.spatial_mode=0;
    d.initialized=1;
    current=impl_.get();
}
bool WindowsAudioDevice::source_sample_stop_admitted(AudioBufferId id) const {
    std::lock_guard lock(impl_->mutex);
    return impl_->find(id)!=nullptr;
}
AudioResult WindowsAudioDevice::status(AudioBufferId id,std::uint32_t &flags) {
    std::lock_guard lock(impl_->mutex);
    auto *v=impl_->find(id);
    if (!v) return invalid;
    flags=v->playing ? (v->loop?5:1) : 0;
    return 0;
}
AudioResult WindowsAudioDevice::duplicate(AudioBufferId id,AudioBufferId &out) {
    std::lock_guard lock(impl_->mutex);
    auto *v=impl_->find(id);
    if (!v) return invalid;
    auto copy=*v;
    copy.playing=copy.loop=false;
    copy.phase=copy.played=0;
    out=impl_->allocate(copy);
    return out.value ? 0 : invalid;
}
std::uint32_t WindowsAudioDevice::release(AudioBufferId id) {
    std::lock_guard lock(impl_->mutex);
    if (auto *v=impl_->find(id)) *v={};
    return 0;
}
AudioResult WindowsAudioDevice::frequency(AudioBufferId id,std::uint32_t hz) {
    std::lock_guard lock(impl_->mutex);
    auto *v=impl_->find(id);
    if (!v || (hz && (hz<100 || hz>200000))) return invalid;
    v->step=step_for(hz?hz:v->sound.hz);
    return 0;
}
AudioResult WindowsAudioDevice::volume(AudioBufferId id,int db) {
    std::lock_guard lock(impl_->mutex);
    auto *v=impl_->find(id);
    if (!v || db>0 || db< -10000) return invalid;
    if (v->volume!=db) { v->volume=db; impl_->gains(*v); }
    return 0;
}
AudioResult WindowsAudioDevice::pan(AudioBufferId id,int db) {
    std::lock_guard lock(impl_->mutex);
    auto *v=impl_->find(id);
    if (!v || db>10000 || db< -10000) return invalid;
    if (v->pan!=db) { v->pan=db; impl_->gains(*v); }
    return 0;
}
AudioResult WindowsAudioDevice::play(AudioBufferId id,std::uint32_t a,std::uint32_t b,std::uint32_t flags) {
    std::lock_guard lock(impl_->mutex);
    auto *v=impl_->find(id);
    if (!v || a || b || flags>1) return invalid;
    v->loop=flags==1;
    v->playing=true;
    auto &s=impl_->stats;
    const auto slot=v->sound.slot;
    ++s.starts;
    s.engine+=slot>=1 && slot<=10;
    s.turbo+=slot==11;
    s.hits+=slot>=12 && slot<=14;
    s.start_beeps+=slot==44 || slot==45;
    s.skids+=slot==26 || slot==27;
    s.road+=slot==24;
    s.gears+=slot==33;
    return 0;
}
AudioResult WindowsAudioDevice::stop(AudioBufferId id) {
    std::lock_guard lock(impl_->mutex);
    auto *v=impl_->find(id);
    if (!v) return invalid;
    v->playing=false;
    return 0;
}
} // namespace sgn
