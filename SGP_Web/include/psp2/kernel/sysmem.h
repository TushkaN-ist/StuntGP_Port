#pragma once
struct SceKernelFreeMemorySizeInfo {int size, size_user, size_cdram;};
// The engine uses this as an asset budget for texture selection only.
inline int sceKernelGetFreeMemorySize(SceKernelFreeMemorySizeInfo *info) {
    info->size_user=512*1024*1024;
    info->size_cdram=256*1024*1024;
    return 0;
}
