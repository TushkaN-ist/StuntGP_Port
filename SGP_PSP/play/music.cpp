// Native counterpart of Vita's RaceMusic. Only the local, original stereo
// PCM16 track is streamed. The independent SRC port handles its sample rate.
#include "music.hpp"
#include <pspkernel.h>
#include <pspaudio.h>
#include <pspiofilemgr.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>

namespace sgpmusic {
namespace {
constexpr unsigned frames=1024, frame_bytes=4, blocks_per_chunk=8, chunks=3;
constexpr unsigned bytes_per_chunk=frames*frame_bytes*blocks_per_chunk;
constexpr unsigned volume=PSP_AUDIO_VOLUME_MAX*3/8;
constexpr int busy=static_cast<int>(SCE_AUDIO_ERROR_OUTPUT_BUSY);
enum WaveError { bad_track=-1, bad_header=-2, unsupported_format=-3, short_read=-4 };

struct Stats {
    unsigned track{}, rate{}, blocks{}, late{}, waits{}, nonzero{}, max_gap_us{};
    unsigned retries{}, loops{};
} stats,finish_stats;

struct Stream {
    alignas(64) unsigned pcm[chunks][blocks_per_chunk][frames];
    int file{-1}, reader{-1}, output{-1}, free{-1}, ready{-1};
    bool reserved{};
    unsigned data_offset{}, data_size{}, remaining{};
    std::atomic<bool> stopping{true}, paused{};
    std::atomic<bool> finish_playing{};
    std::atomic<unsigned> gain{volume};
    std::atomic<int> error{};
    std::atomic<unsigned> errors{};
} stream;
// Only the main thread starts and joins this worker. It exclusively owns
// the reader, output port and their statistics during a change of track.
int switching=-1;
unsigned requested{};
bool replace_music{};

void wake_workers()
{
    stream.stopping.store(true);
    // Both semaphores allow one extra shutdown token.
    if (stream.free>=0) sceKernelSignalSema(stream.free,1);
    if (stream.ready>=0) sceKernelSignalSema(stream.ready,1);
}
void fail(int error)
{
    int empty=0;
    stream.error.compare_exchange_strong(empty,error);
    ++stream.errors;
    wake_workers();
}

unsigned le32(const unsigned char *p)
{
    return p[0] | (unsigned(p[1])<<8) | (unsigned(p[2])<<16) | (unsigned(p[3])<<24);
}
int read_all(unsigned char *dst,unsigned bytes)
{
    while (bytes) {
        const int n=sceIoRead(stream.file,dst,bytes);
        if (n<=0) return n<0 ? n : short_read;
        dst+=n;
        bytes-=unsigned(n);
    }
    return 0;
}

void filename(char (&name)[96],unsigned track)
{
    std::snprintf(name,sizeof name,"ms0:/PSP/GAME/SGPPLAY/retail/sound/Music/Track%u.wav",track);
}
bool available(unsigned track)
{
    char name[96];
    filename(name,track);
    SceIoStat stat{};
    return sceIoGetstat(name,&stat)==0 && stat.st_size>44;
}
int open_track(unsigned track)
{
    if (track<2 || track>23) return bad_track;
    char name[96];
    filename(name,track);
    stream.file=sceIoOpen(name,PSP_O_RDONLY,0);
    if (stream.file<0) return stream.file;
    int size=sceIoLseek32(stream.file,0,PSP_SEEK_END);
    if (size<0) return size;
    if (size<12) return bad_header;
    int rc=sceIoLseek32(stream.file,0,PSP_SEEK_SET);
    if (rc<0) return rc;
    unsigned char header[16];
    if ((rc=read_all(header,12))<0) return rc;
    const unsigned riff=le32(header+4);
    if (std::memcmp(header,"RIFF",4) || std::memcmp(header+8,"WAVE",4) ||
        riff<4 || riff>unsigned(size)-8) return bad_header;
    const unsigned end=8+riff;
    for (unsigned at=12;at+8<=end;) {
        if ((rc=sceIoLseek32(stream.file,int(at),PSP_SEEK_SET))<0) return rc;
        if ((rc=read_all(header,8))<0) return rc;
        const unsigned length=le32(header+4), payload=at+8;
        if (length>end-payload) return bad_header;
        at=payload+length+(length&1u);
        if (at>end) return bad_header;
        if (std::memcmp(header,"fmt ",4)==0) {
            if (length<16) return bad_header;
            if ((rc=read_all(header,16))<0) return rc;
            if (le32(header)!=0x00020001 || le32(header+12)!=0x00100004)
                return unsupported_format;
            stats.rate=le32(header+4);
        } else if (std::memcmp(header,"data",4)==0) {
            stream.data_offset=payload;
            stream.data_size=length;
        }
        if (stats.rate && stream.data_size) break;
    }
    if (!stream.data_size || stream.data_size%frame_bytes) return bad_header;
    if (stats.rate!=22050 && stats.rate!=32000) return unsupported_format;
    stream.remaining=stream.data_size;
    rc=sceIoLseek32(stream.file,int(stream.data_offset),PSP_SEEK_SET);
    return rc<0 ? rc : 0;
}

int fill(unsigned slot)
{
    auto *dst=reinterpret_cast<unsigned char*>(stream.pcm[slot]);
    unsigned filled=0;
    while (filled<bytes_per_chunk && !stream.stopping.load()) {
        if (!stream.remaining) {
            if (stats.track==21 || stats.track==22) {
                std::memset(dst+filled,0,bytes_per_chunk-filled);
                break;
            }
            const int pos=sceIoLseek32(stream.file,int(stream.data_offset),PSP_SEEK_SET);
            if (pos<0) return pos;
            stream.remaining=stream.data_size;
            ++stats.loops;
        }
        const unsigned n=std::min(stream.remaining,bytes_per_chunk-filled);
        const int rc=read_all(dst+filled,n);
        if (rc<0) return rc;
        filled+=n;
        stream.remaining-=n;
    }
    return 0;
}

int prefetch(SceSize,void*)
{
    for (unsigned slot=0;!stream.stopping.load();slot=(slot+1)%chunks) {
        int rc=sceKernelWaitSema(stream.free,1,nullptr);
        if (stream.stopping.load()) break;
        if (rc>=0) rc=fill(slot);
        if (stream.stopping.load()) break;
        if (rc>=0) rc=sceKernelSignalSema(stream.ready,1);
        if (rc<0) { fail(rc); break; }
    }
    return 0;
}

int play(SceSize,void*)
{
    const unsigned period=1000000u*frames/stats.rate;
    unsigned previous=0;
    bool previous_chunk=false;
    for (unsigned slot=0;!stream.stopping.load();slot=(slot+1)%chunks) {
        if (sceKernelPollSema(stream.ready,1)<0) {
            ++stats.waits;
            const int rc=sceKernelWaitSema(stream.ready,1,nullptr);
            if (rc<0 && !stream.stopping.load()) { fail(rc); return 1; }
        }
        for (unsigned i=0;i<blocks_per_chunk;++i) {
            auto *pcm=stream.pcm[slot][i];
            unsigned now=0;
            int rc;
            for (unsigned attempt=0;;++attempt) {
                while (!stream.stopping.load() && stream.paused.load()) {
                    previous=0;
                    sceKernelDelayThread(5000);
                }
                if (stream.stopping.load()) return 0;
                now=sceKernelGetSystemTimeLow();
                // Leave room for stereo effects on the PSP output bus.
                rc=sceAudioSRCOutputBlocking(stream.gain.load(),pcm);
                if (rc!=busy || attempt>=50) break;
                ++stats.retries;
                sceKernelDelayThread(2000);
            }
            if (rc<0) { fail(rc); return 1; }
            // Same submission-to-submission 1.5-period threshold as Vita.
            if (previous) {
                const unsigned gap=now-previous;
                stats.max_gap_us=std::max(stats.max_gap_us,gap);
                if (gap>period+period/2) ++stats.late;
            }
            previous=now;
            ++stats.blocks;
            for (unsigned f=0;f<frames;++f)
                if (pcm[f]) { ++stats.nonzero; break; }
            if ((stats.track==21 || stats.track==22) && stats.blocks*frames>=stream.data_size/frame_bytes) {
                // Streamed exactly once. Leave the last SRC buffer to drain;
                // stop_stream() will wake and retire the blocked reader.
                stream.finish_playing=false;
                return 0;
            }
            // The first blocking submit of a new chunk retires the last
            // block of its predecessor. Only then may the reader reuse it.
            if (i==0 && previous_chunk) {
                rc=sceKernelSignalSema(stream.free,1);
                if (rc<0 && !stream.stopping.load()) { fail(rc); return 1; }
            }
        }
        previous_chunk=true;
    }
    return 0;
}

int launch(int &thread,const char *name,SceKernelThreadEntry fn,int priority)
{
    int id=sceKernelCreateThread(name,fn,priority,16*1024,PSP_THREAD_ATTR_USER,nullptr);
    if (id<0) return id;
    const int rc=sceKernelStartThread(id,0,nullptr);
    if (rc<0) { sceKernelDeleteThread(id); return rc; }
    thread=id;
    return 0;
}
int begin(unsigned track)
{
    int rc=open_track(track);
    if (rc<0) return rc;
    for (unsigned i=0;i<chunks;++i)
        if ((rc=fill(i))<0) return rc;
    rc=sceAudioSRCChReserve(frames,stats.rate,2);
    if (rc<0) return rc;
    stream.reserved=true;
    stream.free=sceKernelCreateSema("sgpMusicFree",0,0,chunks+1,nullptr);
    if (stream.free<0) return stream.free;
    stream.ready=sceKernelCreateSema("sgpMusicReady",0,chunks,chunks+1,nullptr);
    if (stream.ready<0) return stream.ready;
    rc=launch(stream.reader,"sgpMusicRead",prefetch,26);
    if (rc<0) return rc;
    return launch(stream.output,"sgpMusicOut",play,18);
}
void stop_stream();
bool start_stream(unsigned track)
{
    stop_stream();
    stats={};
    stats.track=track;
    stream.error=0;
    stream.errors=0;
    stream.data_offset=stream.data_size=stream.remaining=0;
    stream.paused=false;
    stream.stopping=false;
    const int rc=begin(track);
    if (rc<0) fail(rc);
    if (stream.stopping.load()) { stop_stream(); return false; }
    return true;
}
void stop_stream()
{
    wake_workers();
    for (int id : {stream.output,stream.reader}) {
        if (id<0) continue;
        sceKernelWaitThreadEnd(id,nullptr);
        sceKernelDeleteThread(id);
    }
    stream.output=stream.reader=-1;
    if (stream.reserved) {
        // A successful blocking submission still leaves a block in flight.
        // Retire both possible queued blocks before releasing the SRC port.
        if (stats.blocks) sceKernelDelayThread(2000000u*frames/stats.rate+2000);
        int rc=sceAudioSRCChRelease();
        constexpr int reserved=static_cast<int>(0x80268002u);
        for (unsigned attempt=0;(rc==busy || rc==reserved) && attempt<50;++attempt) {
            ++stats.retries;
            sceKernelDelayThread(2000);
            rc=sceAudioSRCChRelease();
        }
        if (rc<0) fail(rc);
        stream.reserved=false;
    }
    if (stream.ready>=0) sceKernelDeleteSema(stream.ready);
    if (stream.free>=0) sceKernelDeleteSema(stream.free);
    if (stream.file>=0) {
        sceIoClose(stream.file);
        if (stats.track==21 || stats.track==22) finish_stats=stats;
    }
    stream.ready=stream.free=stream.file=-1;
}
int change_track(SceSize,void*)
{
    if(!start_stream(requested))stream.finish_playing=false;
    return 0;
}
void join_switch()
{
    if(switching<0)return;
    sceKernelWaitThreadEnd(switching,nullptr);
    sceKernelDeleteThread(switching);
    switching=-1;
}
void switch_to(unsigned track)
{
    join_switch();
    requested=track;
    stream.finish_playing=track!=23;
    if(launch(switching,"sgpMusicChange",change_track,25)<0) {
        stream.finish_playing=false;
        replace_music=false;
    }
}
} // namespace

bool start(unsigned track)
{
    join_switch();
    stream.gain=volume;
    stream.finish_playing=false;
    replace_music=false;
    finish_stats={};
    return start_stream(track);
}
void finish(unsigned place,bool challenge)
{
    const unsigned track=place<=3 ? 21:22;
    // Older installations contain only tracks 2..12. Keep the background
    // stream intact unless the entire sequence for this event is available.
    if(stream.output<0 || !available(track) || (!challenge && !available(23)))return;
    replace_music=true;
    switch_to(track);
}
bool finish_playing() {return stream.finish_playing.load() && !stream.error.load();}
void results()
{
    if(replace_music) {
        switch_to(23);
        replace_music=false;
    }
}
void fade(unsigned remaining) {stream.gain=volume*std::min(remaining,60u)/60u;}
void pause(bool paused) { stream.paused=paused; }
void stop()
{
    join_switch();
    stop_stream();
    stream.finish_playing=false;
    replace_music=false;
}
void report(char *out,unsigned size)
{
    std::snprintf(out,size,
        "MUSIC track=%u rate=%u blocks=%u late=%u errors=%u waits=%u nonzero=%u max_gap_us=%u retries=%u loops=%u error=%08x "
        "finish_track=%u finish_blocks=%u finish_rate=%u finish_nonzero=%u",
        stats.track,stats.rate,stats.blocks,stats.late,stream.errors.load(),stats.waits,
        stats.nonzero,stats.max_gap_us,stats.retries,stats.loops,unsigned(stream.error.load()),
        finish_stats.track,finish_stats.blocks,finish_stats.rate,finish_stats.nonzero);
}
} // namespace sgpmusic
