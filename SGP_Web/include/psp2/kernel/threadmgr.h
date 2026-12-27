#pragma once
#include <psp2/kernel/processmgr.h>
inline int sceKernelGetThreadId() {return 1;}
int sceKernelDelayThread(unsigned us);
