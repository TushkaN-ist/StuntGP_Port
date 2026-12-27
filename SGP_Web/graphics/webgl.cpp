#include "webgl.hpp"
#include "shaders.hpp"
#include "gxm/memory.hpp"
#include <GLES3/gl3.h>
#include <emscripten/emscripten.h>
#include <emscripten/html5.h>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_set>
#include <vector>

extern "C" void web_present();

namespace sgn::gxm {
struct Surface { GLuint buffer{}, color{}; };
namespace {
constexpr int width = 960, height = 544;
constexpr GLenum texture_anisotropy = 0x84FE, max_anisotropy = 0x84FF;
EMSCRIPTEN_WEBGL_CONTEXT_HANDLE device{};
int scale = 2;
float anisotropy = 1.f;
bool sharp_hud{}, alpha_to_coverage{};
GLint display_samples{};
struct Program {
    GLuint shader{}, vao{}, vertices{}, indices{};
    GLint mode{}, world{}, state{}, color{}, quad{};
} polygons, quads;
struct Attachment {
    GLuint buffer{}, color{}, depth{};
    GLint samples{};
} offscreen;
Surface *target{};
GLuint white{}, gamma_lut{};
std::unordered_set<GLuint> textures;
struct Sampler { gl::FfpSampler state; GLuint id; };
std::vector<Sampler> samplers;
struct DrawState {
    const gl::FfpPlan *plan{};
    const vita::WorldState *world{};
    unsigned base{~0u};
    int variant{};
    bool lines{}, coverage{};
} active;

GLuint compile(GLenum type, const char *shader) {
    GLuint id = glCreateShader(type);
    glShaderSource(id, 1, &shader, nullptr);
    glCompileShader(id);
    GLint ok;
    glGetShaderiv(id, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char error[4096]{};
        glGetShaderInfoLog(id, sizeof error, nullptr, error);
        glDeleteShader(id);
        throw std::runtime_error(std::string("WebGL shader compile failed: ") + error);
    }
    return id;
}
void make_program(Program &p, const char *vs, const char *fs) {
    const GLuint v = compile(GL_VERTEX_SHADER, vs), f = compile(GL_FRAGMENT_SHADER, fs);
    p.shader = glCreateProgram();
    glAttachShader(p.shader, v);
    glAttachShader(p.shader, f);
    glLinkProgram(p.shader);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok;
    glGetProgramiv(p.shader, GL_LINK_STATUS, &ok);
    if (!ok) {
        char error[4096]{};
        glGetProgramInfoLog(p.shader, sizeof error, nullptr, error);
        throw std::runtime_error(std::string("WebGL program link failed: ") + error);
    }
    glUseProgram(p.shader);
    glUniform1i(glGetUniformLocation(p.shader, "uTex0"), 0);
    glUniform1i(glGetUniformLocation(p.shader, "uTex1"), 1);
    glGenVertexArrays(1, &p.vao);
    glBindVertexArray(p.vao);
    glGenBuffers(1, &p.vertices);
    glBindBuffer(GL_ARRAY_BUFFER, p.vertices);
}
void free_program(Program &p) {
    glDeleteProgram(p.shader);
    glDeleteBuffers(1, &p.vertices);
    glDeleteBuffers(1, &p.indices);
    glDeleteVertexArrays(1, &p.vao);
    p = {};
}
void texture_unit(unsigned unit, GLuint name, GLuint sampler = 0) {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, name);
    glBindSampler(unit, sampler);
}
GLuint new_texture(unsigned levels = 1) {
    GLuint name;
    glGenTextures(1, &name);
    texture_unit(0, name);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, levels - 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return name;
}
void free_attachments() {
    glDeleteRenderbuffers(1, &offscreen.depth);
    glDeleteRenderbuffers(1, &offscreen.color);
    glDeleteFramebuffers(1, &offscreen.buffer);
    offscreen = {};
}
// All offscreen targets are the same size and no two scenes overlap. Share
// depth and the multisample buffer, resolving only into persistent colours.
void make_attachments() {
    GLint limit;
    glGetIntegerv(GL_MAX_SAMPLES, &limit);
    for (int count : {4, 2, 0}) {
        if (count > limit) continue;
        offscreen.samples = count;
        glGenRenderbuffers(1, &offscreen.depth);
        glBindRenderbuffer(GL_RENDERBUFFER, offscreen.depth);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, count, GL_DEPTH_COMPONENT24,
                                         width * scale, height * scale);
        if (!count) return;
        glGenFramebuffers(1, &offscreen.buffer);
        glBindFramebuffer(GL_FRAMEBUFFER, offscreen.buffer);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, offscreen.depth);
        glGenRenderbuffers(1, &offscreen.color);
        glBindRenderbuffer(GL_RENDERBUFFER, offscreen.color);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, count, GL_RGBA8, width * scale, height * scale);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, offscreen.color);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) return;
        free_attachments();
    }
}

void set_world(const float *canvas, const vita::WorldState *world) {
    glUniform1i(polygons.mode, world ? (world->lit ? 2 : 1) : 0);
    if (!world) {
        glUniform4fv(polygons.world, 1, canvas);
        return;
    }
    const auto &view = world->view;
    const float dx = 2.f/canvas[0], dy = -2.f/canvas[1];
    float data[56];
    data[0] = view[0]*dx/32.f;
    data[1] = view[1]*dy/32.f;
    data[2] = (view[2]+canvas[2]+0.5f)*dx-1.f;
    data[3] = (view[3]+canvas[3]+0.5f)*dy+1.f;
    std::memcpy(data+4,world->matrix.data(),12*sizeof(float));
    if (world->lit) std::memcpy(data+16,world->lights.data(),40*sizeof(float));
    glUniform4fv(polygons.world, world->lit ? 14 : 4, data);
}
void set_state(const gl::FfpPlan &p, int shader, bool lines) {
    const auto *old = active.plan;
    if (!old || old->cull != p.cull || active.lines != lines) {
        if (lines || p.cull == 1) glDisable(GL_CULL_FACE);
        else {
            glEnable(GL_CULL_FACE);
            glCullFace(p.cull == 2 ? GL_FRONT : GL_BACK);
        }
    }
    if (!old || old->z_enable != p.z_enable || old->z_write != p.z_write || old->z_func != p.z_func) {
        if (p.z_enable) {
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_NEVER + p.z_func - 1);
        } else glDisable(GL_DEPTH_TEST);
        glDepthMask(p.z_enable && p.z_write);
    }
    if (!old || old->blend_enable != p.blend_enable || old->blend_source != p.blend_source ||
        old->blend_destination != p.blend_destination) {
        if (p.blend_enable) {
            constexpr GLenum factors[] = {GL_ZERO, GL_ONE, GL_SRC_COLOR, GL_ONE_MINUS_SRC_COLOR,
                GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA,
                GL_DST_COLOR, GL_ONE_MINUS_DST_COLOR};
            if (p.blend_source - 1 >= 10 || p.blend_destination - 1 >= 10)
                throw std::runtime_error("WebGL blend factor outside game domain");
            glEnable(GL_BLEND);
            glBlendEquation(GL_FUNC_ADD);
            glBlendFunc(factors[p.blend_source - 1], factors[p.blend_destination - 1]);
        } else glDisable(GL_BLEND);
    }
    for (unsigned i = 0; i < 2; ++i)
        if (!old || old->textures[i] != p.textures[i] || old->samplers[i] != p.samplers[i])
            bind_texture(i, p.textures[i] ? p.textures[i]->name : 0, p.samplers[i]);
    if (!old || active.variant != shader || old->blend_enable != p.blend_enable || old->constants != p.constants) {
        const bool opaque = shader >= 0 && (shader & 1);
        const bool coverage = alpha_to_coverage && (target ? offscreen.samples : display_samples) > 1 &&
            !opaque && !p.blend_enable && p.alpha_enable &&
            (p.alpha_func == 2 || p.alpha_func == 4 || p.alpha_func == 5 || p.alpha_func == 7);
        if (!old || active.coverage != coverage) {
            if (coverage) glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
            else glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
            active.coverage = coverage;
        }
        const int mapping = shader < 0 ? shader : (shader % 6) / 2;
        float data[24] = {float(p.alpha_enable && !opaque), float(p.alpha_ref), float(p.alpha_func),
            float(p.specular_enable), float(p.textures[0] != nullptr), float(p.textures[1] != nullptr),
            float(mapping), float(coverage)};
        if (shader == -2)
            for (unsigned i = 8; i < 24; ++i) data[i] = float(p.constants[i]);
        glUniform4fv(polygons.state, shader == -2 ? 6 : 2, data);
    }
    active.variant = shader;
    active.plan = &p;
    active.lines = lines;
}
constexpr float screen[] = {-1,-1,0,0, 1,-1,1,0, -1,1,0,1, 1,1,1,1};
void draw_quad(Quad kind, GLuint texture, const float *points = screen,
               unsigned count = 4, const float *color = nullptr) {
    glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    if (kind == Quad::overlay) {
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    } else if (kind == Quad::neutral) {
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_REVERSE_SUBTRACT);
        glBlendFunc(GL_ONE, GL_ONE);
    } else glDisable(GL_BLEND);
    texture_unit(0, texture);
    texture_unit(1, kind == Quad::gamma ? gamma_lut : white);
    glUseProgram(quads.shader);
    glUniform1i(quads.quad, int(kind));
    if (color) glUniform4fv(quads.color, 1, color);
    glBindVertexArray(quads.vao);
    glBindBuffer(GL_ARRAY_BUFFER, quads.vertices);
    glBufferData(GL_ARRAY_BUFFER, count*4*sizeof(float), points, GL_STREAM_DRAW);
    glDrawArrays(kind == Quad::overlay ? GL_TRIANGLES : GL_TRIANGLE_STRIP, 0, count);
}
} // namespace

unsigned hud_factor() noexcept { return sharp_hud && scale >= 2 ? 2 : 1; }
void init_device() {
    scale = std::clamp(EM_ASM_INT({ return Number(Module['renderScale']) || 2; }), 1, 4);
    sharp_hud = EM_ASM_INT({ return Module['sharpHud'] !== false; });
    alpha_to_coverage = EM_ASM_INT({ return Module['alphaToCoverage'] !== false; });
    emscripten_set_canvas_element_size("#canvas", width*scale, height*scale);
    EmscriptenWebGLContextAttributes attrs;
    emscripten_webgl_init_context_attributes(&attrs);
    attrs.majorVersion = 2;
    attrs.alpha = false;
    attrs.antialias = true;
    attrs.depth = true;
    device = emscripten_webgl_create_context("#canvas", &attrs);
    if (device <= 0 || emscripten_webgl_make_context_current(device) != EMSCRIPTEN_RESULT_SUCCESS)
        throw std::runtime_error("Cannot initialize WebGL 2");
    if (emscripten_webgl_enable_extension(device, "EXT_texture_filter_anisotropic")) {
        glGetFloatv(max_anisotropy, &anisotropy);
        anisotropy = std::min(16.f, anisotropy);
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glClearDepthf(0.f);
    glFrontFace(GL_CCW);
    glGetIntegerv(GL_SAMPLES, &display_samples);
    std::printf("WebGL 2: %dx%d, %d samples, %.0fx anisotropy, %ux HUD, A2C=%d\n",
                width*scale, height*scale, display_samples, anisotropy, hud_factor(), alpha_to_coverage);
}
void shutdown_device() noexcept {
    if (!device) return;
    free_attachments();
    emscripten_webgl_destroy_context(device);
    device = 0;
}
void init_programs() {
    make_program(polygons, glsl::polygon_vertex, glsl::polygon_fragment);
    polygons.mode = glGetUniformLocation(polygons.shader, "uMode");
    polygons.world = glGetUniformLocation(polygons.shader, "uWorld[0]");
    polygons.state = glGetUniformLocation(polygons.shader, "uState[0]");
    glGenBuffers(1, &polygons.indices);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, polygons.indices);
    for (unsigned i=0; i<5; ++i) glEnableVertexAttribArray(i);
    make_program(quads, glsl::quad_vertex, glsl::quad_fragment);
    quads.quad = glGetUniformLocation(quads.shader, "uQuad");
    quads.color = glGetUniformLocation(quads.shader, "uColor");
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 16, nullptr);
    const std::uint32_t pixel = 0xffffffff;
    white = new_texture();
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &pixel);
    gamma_lut = new_texture();
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_R8, 256, 3);
}
void shutdown_programs() noexcept {
    for (const auto &s : samplers) glDeleteSamplers(1, &s.id);
    samplers.clear();
    glDeleteTextures(1, &gamma_lut);
    glDeleteTextures(1, &white);
    free_program(polygons);
    free_program(quads);
}
void *stream(std::size_t bytes, unsigned alignment) {
    static std::vector<std::uint8_t> staging;
    staging.resize(bytes + alignment - 1);
    const auto start = reinterpret_cast<std::uintptr_t>(staging.data());
    return reinterpret_cast<void *>((start + alignment - 1) & ~(alignment - 1));
}
void upload_segment(const void *vertices, std::size_t vertex_bytes, const void *indices, std::size_t index_count) {
    active = {};
    glUseProgram(polygons.shader);
    glBindVertexArray(polygons.vao);
    glBindBuffer(GL_ARRAY_BUFFER, polygons.vertices);
    glBufferData(GL_ARRAY_BUFFER, vertex_bytes, vertices, GL_STREAM_DRAW);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, index_count * sizeof(std::uint16_t), indices, GL_STREAM_DRAW);
}
void draw_batch(const gl::FfpPlan &plan, int shader, const float *canvas, const vita::WorldState *world,
                unsigned primitive, unsigned base, std::size_t offset, std::size_t count) {
    if (!active.plan || active.world != world) {
        set_world(canvas, world);
        active.world = world;
    }
    if (active.plan != &plan || active.variant != shader || active.lines != (primitive == 2))
        set_state(plan, shader, primitive == 2);
    if (active.base != base) {
        active.base = base;
        auto at = [base](unsigned byte) { return reinterpret_cast<const void *>(base*40+byte); };
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 40, at(0));
        glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, 40, at(16));
        glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, 40, at(20));
        glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, 40, at(24));
        glVertexAttribPointer(4, 3, GL_FLOAT, GL_FALSE, 40, at(12));
    }
    const GLenum mode = primitive == 2 ? GL_LINES : primitive == 5 ? GL_TRIANGLE_STRIP : GL_TRIANGLES;
    glDrawElements(mode, count, GL_UNSIGNED_SHORT, reinterpret_cast<const void *>(offset * 2));
}
void bind_texture(unsigned unit, unsigned name, const gl::FfpSampler &s) {
    for (const auto &cached : samplers)
        if (cached.state == s) {
            texture_unit(unit, name ? name : white, cached.id);
            return;
        }
    GLuint id;
    glGenSamplers(1, &id);
    glSamplerParameteri(id, GL_TEXTURE_MIN_FILTER, s.min_filter);
    glSamplerParameteri(id, GL_TEXTURE_MAG_FILTER, s.mag_filter);
    glSamplerParameteri(id, GL_TEXTURE_WRAP_S, s.address_u);
    glSamplerParameteri(id, GL_TEXTURE_WRAP_T, s.address_v);
    if (anisotropy > 1 && s.min_filter == GL_LINEAR_MIPMAP_LINEAR && s.mag_filter == GL_LINEAR)
        glSamplerParameterf(id, texture_anisotropy, anisotropy);
    samplers.push_back({s, id});
    texture_unit(unit, name ? name : white, id);
}
unsigned begin_upload(unsigned w, unsigned h, unsigned levels) {
    GLuint name = new_texture(levels);
    textures.insert(name);
    glTexStorage2D(GL_TEXTURE_2D, levels, GL_RGBA8, w, h);
    return name;
}
void upload_level(unsigned level, unsigned w, unsigned h, const std::uint16_t *words) {
    std::vector<std::uint8_t> pixels(std::size_t(w)*h*4);
    auto expand = [](unsigned c) { c &= 31; return (c << 3) | (c >> 2); };
    for (std::size_t i = 0; i < pixels.size()/4; ++i) {
        const auto color = words[i];
        pixels[4*i] = expand(color >> 10);
        pixels[4*i+1] = expand(color >> 5);
        pixels[4*i+2] = expand(color);
        pixels[4*i+3] = (color & 0x8000) ? 255 : 0;
    }
    glTexSubImage2D(GL_TEXTURE_2D, level, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
}
void upload_level(unsigned level, unsigned w, unsigned h, const std::uint32_t *bgra) {
    std::vector<std::uint32_t> pixels(std::size_t(w)*h);
    for (std::size_t i = 0; i < pixels.size(); ++i) {
        const auto color = bgra[i];
        pixels[i] = (color & 0xff00ff00u) | ((color >> 16) & 255u) | ((color & 255u) << 16);
    }
    glTexSubImage2D(GL_TEXTURE_2D, level, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
}
unsigned upload_image(const void *rgba, unsigned w, unsigned h, unsigned levels) {
    const auto name = begin_upload(w, h, levels);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    if (levels > 1) glGenerateMipmap(GL_TEXTURE_2D);
    return name;
}
unsigned upload_rgba(const void *pixels, unsigned width, unsigned height) {
    return upload_image(pixels, width, height, 1);
}
unsigned upload_atlas(const std::uint16_t *pixels, unsigned w, unsigned h, bool tiled) {
    if (tiled) throw std::runtime_error("WebGL atlas input must use linear rows");
    const auto name = new_texture();
    textures.insert(name);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB5_A1, w, h, 0, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1, pixels);
    return name;
}
void retire_texture(unsigned name) noexcept {
    if (textures.erase(name)) glDeleteTextures(1, &name);
}
// GL defers destruction until in-flight texture references retire.
void collect_textures(bool) {}
void shutdown_textures() noexcept {
    for (const auto name : textures) glDeleteTextures(1, &name);
    textures.clear();
}
Surface *create_surface() {
    if (!offscreen.depth) make_attachments();
    auto *surface = new Surface;
    glGenFramebuffers(1, &surface->buffer);
    glBindFramebuffer(GL_FRAMEBUFFER, surface->buffer);
    surface->color = new_texture();
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, width*scale, height*scale);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, surface->color, 0);
    if (!offscreen.samples)
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, offscreen.depth);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        destroy_surface(surface);
        throw std::runtime_error("Incomplete WebGL render target");
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return surface;
}
void destroy_surface(Surface *s) noexcept {
    if (!s) return;
    glDeleteFramebuffers(1, &s->buffer);
    glDeleteTextures(1, &s->color);
    delete s;
}
void viewport(unsigned x, unsigned y, unsigned w, unsigned h) {
    glViewport(int(x)*scale, (height-int(y)-int(h))*scale, w*scale, h*scale);
}
void begin_scene(Surface *s) {
    target = s;
    glBindFramebuffer(GL_FRAMEBUFFER, s ? (offscreen.samples ? offscreen.buffer : s->buffer) : 0);
    viewport(0, 0, width, height);
}
void end_scene() {
    if (target && offscreen.samples) {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target->buffer);
        const int w = width*scale, h = height*scale;
        glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    target = nullptr;
}
void clear(float r, float g, float b) {
    glDepthMask(GL_TRUE);
    glClearColor(r, g, b, 1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}
void neutral() { draw_quad(Quad::neutral, white); }
void draw_text(unsigned name, const float *vertices, unsigned count, const float *color) {
    draw_quad(Quad::overlay, name, vertices, count, color);
}
void blit(Surface *source, const SdrGammaRamp *ramp) {
    if (ramp) {
        std::array<std::uint8_t, 768> bytes;
        for (std::size_t i=0; i<bytes.size(); ++i) bytes[i] = (*ramp)[i] >> 8;
        texture_unit(1, gamma_lut);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 3, GL_RED, GL_UNSIGNED_BYTE, bytes.data());
    }
    draw_quad(ramp ? Quad::gamma : Quad::copy, source->color);
}
void present(bool) { web_present(); }
void finish() { glFinish(); }
void log_memory(unsigned) {}
unsigned display_pitch() noexcept { return width; }
const std::uint32_t *display_pixels() noexcept {
    static std::array<std::uint32_t, width * height> display;
    const int w = width*scale, h = height*scale;
    std::vector<std::uint32_t> pixels(w*h);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    for (int y=0; y<height; ++y)
        for (int x=0; x<width; ++x)
            display[y*width+x] = pixels[(h-1-y*scale-scale/2)*w+x*scale+scale/2];
    return display.data();
}
} // namespace sgn::gxm
