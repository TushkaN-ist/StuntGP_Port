#pragma once
#include <psp2/types.h>
#include <emscripten/emscripten.h>
inline SceUInt64 sceKernelGetProcessTimeWide() {return static_cast<SceUInt64>(emscripten_get_now()*1000.);}
inline int sceKernelGetProcessId() {return 1;}
