#pragma once
#include "device.hpp"
#include "programs.hpp"
#include "textures.hpp"
#include "sgn/sdr_gamma.hpp"
namespace sgn::gxm {
unsigned upload_rgba(const void *pixels, unsigned width, unsigned height);
void collect_textures(bool force = false);
void shutdown_textures() noexcept;
void clear(float r = 0.f, float g = 0.f, float b = 0.f);
void neutral();
void blit(Surface *source, const SdrGammaRamp *ramp);
void draw_text(unsigned name, const float *vertices, unsigned count, const float *color);
} // namespace sgn::gxm
