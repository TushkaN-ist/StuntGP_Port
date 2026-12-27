#pragma once
#include <psp2/gxm.h>
#include <cstdint>
namespace sgn::gl { struct FfpSampler; }
namespace sgn::gxm {
// Bind by the retained texture name, using 0 for 1x1 white.
void bind_texture(unsigned unit, unsigned name, const gl::FfpSampler &sampler);
unsigned upload_atlas(const std::uint16_t *pixels, unsigned width, unsigned height, bool tiled);
void retire_texture(unsigned name) noexcept;
} // namespace sgn::gxm
