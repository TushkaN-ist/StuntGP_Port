#pragma once
#include <psp2/types.h>
#include <ctime>
#include <emscripten/emscripten.h>
struct SceDateTime {unsigned short year,month,day,hour,minute,second;unsigned microsecond;};
struct SceRtcTick {SceUInt64 tick;};
inline int web_read_clock(SceDateTime *d,bool local){
    const auto now=std::time(nullptr);
    auto t=local?*std::localtime(&now):*std::gmtime(&now);
    d->year=t.tm_year+1900; d->month=t.tm_mon+1; d->day=t.tm_mday; d->hour=t.tm_hour;
    d->minute=t.tm_min; d->second=t.tm_sec;d->microsecond=0;
    return 0;
}
inline int sceRtcGetCurrentClockLocalTime(SceDateTime *d) {return web_read_clock(d,true);}
inline int sceRtcGetCurrentClock(SceDateTime *d,int) {return web_read_clock(d,false);}
inline int sceRtcGetDayOfWeek(int y,int m,int d) {
    std::tm t{}; t.tm_year=y-1900;t.tm_mon=m-1;t.tm_mday=d;t.tm_hour=12;t.tm_isdst=-1;
    std::mktime(&t);
    return t.tm_wday;
}
inline int sceRtcGetCurrentTick(SceRtcTick *p){p->tick=std::time(nullptr)*1000000LL;return 0;}
inline int sceRtcConvertUtcToLocalTime(const SceRtcTick *in,SceRtcTick *out) {
    out->tick=in->tick-60000000LL*EM_ASM_INT({return new Date().getTimezoneOffset();});return 0;
}
