#pragma once
#include <psp2/types.h>
inline int sceAppMgrGetDevInfo(const char*,SceUInt64* capacity,SceUInt64* available) {
    *capacity=*available=1024u*1024*1024;
    return 0;
}
