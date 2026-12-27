#pragma once
#include "progress.hpp"
#include "sgn/race_session.hpp"
#include "sgn/retail_time_trial_tick.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace sgpplay::ghost {
using namespace sgn::retail;
using Bytes=std::span<const std::uint8_t>;
struct FileHeader {
    std::uint32_t magic,track,lap_ms,size,checksum;
};
constexpr unsigned format=0x31484753; // SGH1, followed by one complete retail recording
constexpr ReplayHandle personal{2};    // vehicle 3 in prepare_time_trial_selection
struct Name {
    char path[416]{};
    Name(unsigned track,const char *ext) {
        std::snprintf(path,sizeof path,"%s/tt%02u.%s",profile_folder(),track,ext);
    }
};
inline unsigned checksum(Bytes bytes) {
    unsigned value=2166136261u;
    for (auto v:bytes) value=(value^v)*16777619u;
    return value;
}
inline unsigned word(Bytes bytes,unsigned at) {
    unsigned value;
    std::memcpy(&value,bytes.data()+at,sizeof value);
    return value;
}
inline bool valid(Bytes bytes,unsigned lap_ms) {
    // All reads are bounded by the fixed header and the final sentinel.
    if (bytes.size()<ReplayBank::header_bytes+3*ReplayBank::frame_bytes ||
        bytes.size()>ReplayBank::stride || word(bytes,0x3c)!=bytes.size()) return false;
    const auto count=word(bytes,0)>>16;
    const auto ticks=word(bytes,0x1c);
    const auto car=word(bytes,0x20),skin=word(bytes,0x24);
    const auto model=car&65535u;
    if ((word(bytes,0)&65535u) || word(bytes,0xc)!=0x3eaaaaab ||
        count>=ReplayBank::frame_count || count*ReplayBank::frame_bytes+0xacu!=bytes.size() ||
        !ticks || ticks>7200 || ticks*1000u/60u!=lap_ms ||
        !model || model>20 || (car>>16)!=model || (skin&65535u)>7 ||
        (skin>>16)!=stock_car(model).tyre) return false;
    const auto frames=bytes.subspan(ReplayBank::header_bytes,count*ReplayBank::frame_bytes);
    return replay_checksum(frames)==word(bytes,0x28) && (bytes[bytes.size()-8]&1);
}

inline bool read(const Name &name,unsigned track,unsigned lap_ms,std::span<std::uint8_t> data) {
    auto *file=std::fopen(name.path,"rb");
    if (!file) return false;
    // Read straight into the inactive recording bank, never allocate a
    // second 100 KiB buffer. Invalid data must not reach stop_replay.
    FileHeader h{};
    bool ok=std::fread(&h,sizeof h,1,file)==1 && h.magic==format &&
            h.track==track && h.lap_ms==lap_ms && h.size<=data.size() &&
            std::fread(data.data(),1,h.size,file)==h.size && std::fgetc(file)==EOF &&
            !std::ferror(file);
    std::fclose(file);
    if (!ok || checksum(data.first(h.size))!=h.checksum || !valid(data.first(h.size),lap_ms)) {
        std::fill(data.begin(),data.end(),0);
        return false;
    }
    return true;
}
inline bool load(RaceSessionState &s,unsigned track,unsigned lap_ms) {
    if (!lap_ms || !*profile_folder()) return false;
    auto data=s.replays.bytes().subspan(ReplayBank::base(personal),ReplayBank::stride);
    // A power loss between publishing the profile and rotating the replay
    // may leave the matching lap in either secondary file.
    for (auto ext:{"gho","tmp","bak"}) if(read(Name(track,ext),track,lap_ms,data)) {
        s.trial_selection.selected={word(data,0x3c),{},personal};
        return true;
    }
    return false;
}

inline bool stage(RaceSessionState &s,unsigned track,unsigned lap_ms) {
    auto &bank=s.replays;
    const auto recording=s.vehicles.race[0].recording;
    if (!recording || recording->slot || bank.status(*recording)!=2 || !*profile_folder()) return false;
    // 443115 assigns recordings 0..4. Finalize a snapshot in the unused
    // sixth slot, leaving #0 intact for 443480 on the following tick.
    constexpr ReplayHandle staging{5};
    auto data=bank.bytes().subspan(ReplayBank::base(staging),ReplayBank::stride);
    const auto cursor=bank.cursor(*recording);
    if(cursor<ReplayBank::header_bytes || cursor>ReplayBank::stride-ReplayBank::frame_bytes)return false;
    std::copy_n(bank.bytes().begin(),cursor+ReplayBank::frame_bytes,data.begin());
    const auto addr=ReplayBank::source_base+ReplayBank::base(staging)+cursor;
    std::memcpy(data.data()+0x10,&addr,4);
    const auto ticks=unsigned(s.vehicles.race[0].split_timer);
    std::memcpy(data.data()+0x1c,&ticks,4);
    finalize_replay_header(bank,staging,s.cars[0]);
    const unsigned size=word(data,0x3c);
    if (size>ReplayBank::stride || !valid(data.first(size),lap_ms)) return false;
    const auto bytes=data.first(size);
    const FileHeader h{format,track,lap_ms,size,checksum(bytes)};
    prepare_profile_folder();
    const Name tmp(track,"tmp");
    auto *file=std::fopen(tmp.path,"wb");
    if (!file) return false;
    const bool ok=std::fwrite(&h,sizeof h,1,file)==1 &&
                  std::fwrite(bytes.data(),1,size,file)==size && std::fflush(file)==0;
    return std::fclose(file)==0 && ok && read(tmp,track,lap_ms,data);
}
inline bool publish(unsigned track) {
    const Name tmp(track,"tmp"),dest(track,"gho"),backup(track,"bak");
    auto *prior=std::fopen(dest.path,"rb");
    if(prior) {
        std::fclose(prior);
        std::remove(backup.path);
        if(std::rename(dest.path,backup.path))return false;
    }
    if(std::rename(tmp.path,dest.path)==0)return true;
    if(prior)std::rename(backup.path,dest.path);
    return false;
}
} // namespace sgpplay::ghost
