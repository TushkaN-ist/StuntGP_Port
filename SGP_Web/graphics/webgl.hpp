#pragma once
#include "gxm/utilities.hpp"
#include "vita_world_state.hpp"
#include "sgn/gl/polygon_gl.hpp"
#include <stdexcept>

namespace sgn::gxm {
// A single WebGL buffer upload per Vita segment, then a draw per compacted batch.
void upload_segment(const void *vertices, std::size_t vertex_bytes,
                    const void *indices, std::size_t index_count);
void draw_batch(const gl::FfpPlan &plan, int shader, const float *canvas,
                const vita::WorldState *world, unsigned primitive, unsigned base,
                std::size_t offset, std::size_t count);
unsigned hud_factor() noexcept;

unsigned begin_upload(unsigned w, unsigned h, unsigned levels);
unsigned upload_image(const void *rgba, unsigned w, unsigned h, unsigned levels);
void upload_level(unsigned level, unsigned w, unsigned h, const std::uint32_t *bgra);
void upload_level(unsigned level, unsigned w, unsigned h, const std::uint16_t *words);
template<class Source>
unsigned upload_words(unsigned w, unsigned h, unsigned levels, Source source) {
    const auto name=begin_upload(w,h,levels);
    try {
        for (unsigned i=0;i<levels;++i) {
            const auto words=source(i);
            if (words.size()!=std::size_t(w)*h)
                throw std::runtime_error("WebGL texture mip extent mismatch");
            upload_level(i,w,h,words.data());
            if (w>1) w>>=1;
            if (h>1) h>>=1;
        }
    } catch (...) {
        retire_texture(name);
        throw;
    }
    return name;
}
}
