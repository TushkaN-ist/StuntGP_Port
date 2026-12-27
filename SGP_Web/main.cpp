// Host for the normal Vita menu and its race loop. The Vita kernel splits
// work across threads. The browser does the same jobs on the WebGL owner.
#include "vita_game_menu.hpp"
#include "sgn/vita_vertex_worker.hpp"
#include "sgn/vita_version.h"
#include "gxm/utilities.hpp"
#include <psp2/ctrl.h>
#include <emscripten.h>
#include <cstdio>
#include <cstdarg>
#include <exception>

namespace sgn::vita {
VertexWorker::VertexWorker() noexcept = default;
VertexWorker::~VertexWorker() = default;
bool VertexWorker::split(std::uint32_t, const void *, Body) noexcept {
    return false; // The producer handles the entire vertex range on this thread.
}
}
extern "C" void sgn_vita_log(const char *fmt,...) {
    va_list ap;va_start(ap,fmt);std::vprintf(fmt,ap);va_end(ap);
}
extern "C" void sgn_vita_boot_stage(const char *stage){std::puts(stage);}
extern "C" void sgn_vita_stage(const char *stage){std::puts(stage);}
extern "C" void sgn_vita_commit_scene_log(){std::fflush(stdout);}
extern "C" void sgp_web_audio_tick();
namespace {
double last_yield{};
}

// The source executor uses the Vita 60 Hz timer both during gameplay
// and in transitions where no display frame is available.
int sceKernelDelayThread(unsigned us) {
    if (!us) return 0;
    const double now=emscripten_get_now();
    if (us>=1000 || now-last_yield>8) {
        sgp_web_audio_tick();
        emscripten_sleep((us+999)/1000);
        last_yield=emscripten_get_now();
    }
    return 0;
}

EM_ASYNC_JS(void, swap_frame, (), {
    Module['frameReady']();
    await new Promise(resolve=>requestAnimationFrame(resolve));
});

extern "C" void web_present() {
    sgp_web_audio_tick();
    swap_frame();
    last_yield=emscripten_get_now();
}

int main() {
    std::setvbuf(stdout,nullptr,_IONBF,0);
    std::printf("Stunt GP Classic, Vita %s / WebGL 2\n", SGN_VITA_APP_VERSION);
    try {
        sgn::gxm::init_device();
        sgn::gxm::init_programs();
        sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
        const int result=sgn::vita::run_game_menu("app0:/");
        sgn::gxm::finish();
        sgn::gxm::shutdown_textures();
        sgn::gxm::shutdown_programs();
        sgn::gxm::shutdown_device();
        EM_ASM({Module['onGameExit']();});
        return result;
    } catch (const std::exception& e) {
        std::printf("Web: %s\nFAILED startup or runtime\n",e.what());
    } catch (...) {
        std::puts("FAILED unknown error");
    }
    return 1;
}
