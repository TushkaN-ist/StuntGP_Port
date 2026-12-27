#pragma once
#include <psp2/gxm.h>
#include <cstddef>
#include <cstdint>

namespace sgn::gxm {
// All functions except logging and CPU allocation are used from the sole
// owner of the GPU context. No two callers submit work concurrently.
void init_device();
void shutdown_device() noexcept;
SceGxmContext *context() noexcept;
SceGxmShaderPatcher *patcher() noexcept;
struct Surface;
Surface *create_surface(); // 960x544, sampled with top row at v=0
void destroy_surface(Surface *) noexcept;
const SceGxmTexture *surface_texture(const Surface *);
void begin_scene(Surface *target); // nullptr = next display buffer, starts with full viewport
void viewport(unsigned x, unsigned y, unsigned width, unsigned height); // top-left, NDC y up, z from [-1,1]
void end_scene();
void present(bool vsync);
void finish(); // block until submitted draws retired
void *stream(std::size_t bytes, unsigned alignment=16); // transient vertex/index data through current present
void *allocate(std::size_t bytes, bool prefer_vram=false); // persistent CPU/GPU mapped data
void release(void *) noexcept; // persistent data, caller ensures no draws outstanding
const std::uint32_t *display_pixels() noexcept; // last display buffer, pitch specified below
unsigned display_pitch() noexcept;
} // namespace sgn::gxm
