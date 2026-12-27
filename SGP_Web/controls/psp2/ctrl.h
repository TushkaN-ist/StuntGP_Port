#pragma once

// The browser shell packs the low 16 bits in the same order as SceCtrl.
enum {
    SCE_CTRL_SELECT = 1, SCE_CTRL_L3 = 2, SCE_CTRL_R3 = 4, SCE_CTRL_START = 8,
    SCE_CTRL_UP = 16, SCE_CTRL_RIGHT = 32, SCE_CTRL_DOWN = 64, SCE_CTRL_LEFT = 128,
    SCE_CTRL_LTRIGGER = 256, SCE_CTRL_RTRIGGER = 512,
    SCE_CTRL_L1 = 1024, SCE_CTRL_R1 = 2048,
    SCE_CTRL_L2 = SCE_CTRL_LTRIGGER, SCE_CTRL_R2 = SCE_CTRL_RTRIGGER,
    SCE_CTRL_TRIANGLE = 4096, SCE_CTRL_CIRCLE = 8192, SCE_CTRL_CROSS = 16384, SCE_CTRL_SQUARE = 32768,
    SCE_CTRL_TYPE_UNPAIRED = 0, SCE_CTRL_TYPE_PHY = 1, SCE_CTRL_TYPE_DS4 = 8,
    SCE_CTRL_MODE_ANALOG = 1
};
struct SceCtrlData {
    unsigned buttons{};
    unsigned char lx{128}, ly{128}, rx{128}, ry{128};
};
struct SceCtrlPortInfo { unsigned char port[5]{}; };
inline int sceCtrlSetSamplingMode(int) { return 0; }
int sceCtrlPeekBufferPositive(int port, SceCtrlData *data, int count);
int sceCtrlPeekBufferPositive2(int port, SceCtrlData *data, int count);
int sceCtrlGetControllerPortInfo(SceCtrlPortInfo *info);
namespace sgn::retail { struct RaceSessionState; }
void web_pad_scene(sgn::retail::RaceSessionState &);
