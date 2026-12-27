#pragma once
// NEW HOST (GL preparation): the exact OpenGL ES 2.0 subset the polygon
// rasterizer uses, declared as a loadable function table. Desktop builds bind
// the same entry points through WGL; a PS Vita build binds them from vitaGL
// (the header intentionally declares no GL types of its own beyond the table,
// so the Vita toolchain's own GL headers can also be used directly).
//
// One GLSL source set serves desktop GL and GLES2: the shaders are written in
// ES2 style (attribute/varying/gl_FragColor). Desktop compatibility profiles
// accept that style; GLES requires the precision block, which is prepended
// only for ES targets (see sgn::gl::shader_text).
#include <cstddef>
#include <cstdint>

#ifndef SGN_GL_APIENTRY
#ifdef _WIN32
#define SGN_GL_APIENTRY __stdcall
#else
#define SGN_GL_APIENTRY
#endif
#endif

namespace sgn::gl
{
// Numeric values are identical on desktop GL and GLES2 for everything used here.
enum : std::uint32_t
{
    gl_never = 0x0200,
    gl_less = 0x0201,
    gl_equal = 0x0202,
    gl_lequal = 0x0203,
    gl_greater = 0x0204,
    gl_notequal = 0x0205,
    gl_gequal = 0x0206,
    gl_always = 0x0207,
    gl_zero = 0,
    gl_one = 1,
    gl_src_color = 0x0300,
    gl_one_minus_src_color = 0x0301,
    gl_src_alpha = 0x0302,
    gl_one_minus_src_alpha = 0x0303,
    gl_dst_alpha = 0x0304,
    gl_one_minus_dst_alpha = 0x0305,
    gl_dst_color = 0x0306,
    gl_one_minus_dst_color = 0x0307,
    gl_points = 0,
    gl_lines = 1,
    gl_line_loop = 2,
    gl_triangles = 4,
    gl_triangle_strip = 5,
    gl_triangle_fan = 6,
    gl_depth_test = 0x0B71,
    gl_blend = 0x0BE2,
    gl_cull_face = 0x0B44,
    gl_scissor_test = 0x0C11,
    gl_front = 0x0404,
    gl_back = 0x0405,
    gl_front_and_back = 0x0408,
    gl_ccw = 0x0901,
    gl_cw = 0x0900,
    gl_texture_2d = 0x0DE1,
    gl_texture0 = 0x84C0,
    gl_rgb = 0x1907,
    gl_rgba = 0x1908,
    gl_rgba8 = 0x8058,
    gl_rgb8 = 0x8051,
    gl_rgb5_a1 = 0x8057,
    gl_depth_component16 = 0x81A5,
    gl_depth_component24 = 0x81A6,
    gl_unsigned_byte = 0x1401,
    gl_unsigned_short_5_6_5 = 0x8363,
    gl_unsigned_short_4_4_4_4 = 0x8033,
    gl_unsigned_short_5_5_5_1 = 0x8034,
    gl_unsigned_short_1_5_5_5_rev = 0x8366, // desktop GL packs A1R5G5B5 words
    gl_nearest = 0x2600,
    gl_linear = 0x2601,
    gl_nearest_mipmap_nearest = 0x2700,
    gl_linear_mipmap_nearest = 0x2701,
    gl_nearest_mipmap_linear = 0x2702,
    gl_linear_mipmap_linear = 0x2703,
    gl_repeat = 0x2901,
    gl_mirrored_repeat = 0x8370,
    gl_clamp_to_edge = 0x812F,
    gl_texture_wrap_s = 0x2802,
    gl_texture_wrap_t = 0x2803,
    gl_texture_min_filter = 0x2801,
    gl_texture_mag_filter = 0x2800,
    gl_texture_base_level = 0x813C, // desktop GL; ES2 keeps level 0 via min filter
    gl_framebuffer = 0x8D40,
    gl_framebuffer_binding = 0x8CA6,
    gl_renderbuffer = 0x8D41,
    gl_color_attachment0 = 0x8CE0,
    gl_depth_attachment = 0x8D00,
    gl_framebuffer_complete = 0x8CD5,
    gl_current_program = 0x8B8D,
    gl_viewport_query = 0x0BA2,
    gl_scissor_box = 0x0C10,
    gl_cull_face_query = 0x0B44,
    gl_front_face_query = 0x0B46,
    gl_color_buffer_bit = 0x4000,
    gl_depth_buffer_bit = 0x100,
    gl_array_buffer = 0x8892,
    gl_element_array_buffer = 0x8893,
    gl_static_draw = 0x88E4,
    gl_dynamic_draw = 0x88E8,
    gl_stream_draw = 0x88E0,
    gl_float = 0x1406,
    gl_unsigned_short = 0x1403,
    gl_fragment_shader = 0x8B30,
    gl_vertex_shader = 0x8B31,
    gl_compile_status = 0x8B81,
    gl_link_status = 0x8B82,
    gl_unpack_alignment = 0x0CF5,
    gl_bgra = 0x80E1 // desktop GL; ES2/Vita uploads expand to RGBA8 instead
};

using GLboolean = std::uint8_t;
using GLuint = std::uint32_t;
using GLint = std::int32_t;
using GLsizei = std::int32_t;
using GLenum = std::uint32_t;
using GLbitfield = std::uint32_t;
using GLfloat = float;
using GLchar = char;
using GLsizeiptr = std::ptrdiff_t;
using GLintptr = std::ptrdiff_t;

struct Api
{
    // Names follow the GLES2 spec; every pointer must be bound before use.
    const void *(SGN_GL_APIENTRY *GetString)(GLenum name) = nullptr;
    GLenum(SGN_GL_APIENTRY *GetError)() = nullptr;
    void(SGN_GL_APIENTRY *GetIntegerv)(GLenum pname, GLint *params) = nullptr;
    void(SGN_GL_APIENTRY *GenTextures)(GLsizei n, GLuint *textures) = nullptr;
    void(SGN_GL_APIENTRY *DeleteTextures)(GLsizei n, const GLuint *textures) = nullptr;
    void(SGN_GL_APIENTRY *BindTexture)(GLenum target, GLuint texture) = nullptr;
    void(SGN_GL_APIENTRY *TexImage2D)(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height,
                                      GLint border, GLenum format, GLenum type, const void *pixels) = nullptr;
    void(SGN_GL_APIENTRY *TexParameteri)(GLenum target, GLenum pname, GLint param) = nullptr;
    void(SGN_GL_APIENTRY *ActiveTexture)(GLenum texture) = nullptr;
    void(SGN_GL_APIENTRY *PixelStorei)(GLenum pname, GLint param) = nullptr;
    void(SGN_GL_APIENTRY *GenerateMipmap)(GLenum target) = nullptr;
    GLuint(SGN_GL_APIENTRY *CreateShader)(GLenum type) = nullptr;
    void(SGN_GL_APIENTRY *ShaderSource)(GLuint shader, GLsizei count, const GLchar **string, const GLint *length) = nullptr;
    void(SGN_GL_APIENTRY *CompileShader)(GLuint shader) = nullptr;
    void(SGN_GL_APIENTRY *GetShaderiv)(GLuint shader, GLenum pname, GLint *params) = nullptr;
    void(SGN_GL_APIENTRY *GetShaderInfoLog)(GLuint shader, GLsizei bufSize, GLsizei *length, GLchar *infoLog) = nullptr;
    void(SGN_GL_APIENTRY *DeleteShader)(GLuint shader) = nullptr;
    GLuint(SGN_GL_APIENTRY *CreateProgram)() = nullptr;
    void(SGN_GL_APIENTRY *AttachShader)(GLuint program, GLuint shader) = nullptr;
    void(SGN_GL_APIENTRY *LinkProgram)(GLuint program) = nullptr;
    void(SGN_GL_APIENTRY *GetProgramiv)(GLuint program, GLenum pname, GLint *params) = nullptr;
    void(SGN_GL_APIENTRY *GetProgramInfoLog)(GLuint program, GLsizei bufSize, GLsizei *length, GLchar *infoLog) = nullptr;
    void(SGN_GL_APIENTRY *DeleteProgram)(GLuint program) = nullptr;
    void(SGN_GL_APIENTRY *UseProgram)(GLuint program) = nullptr;
    GLint(SGN_GL_APIENTRY *GetUniformLocation)(GLuint program, const GLchar *name) = nullptr;
    void(SGN_GL_APIENTRY *GetAttribLocation)(GLuint program, const GLchar *name) = nullptr;
    void(SGN_GL_APIENTRY *BindAttribLocation)(GLuint program, GLuint index, const GLchar *name) = nullptr;
    void(SGN_GL_APIENTRY *Uniform1i)(GLint location, GLint v0) = nullptr;
    void(SGN_GL_APIENTRY *Uniform1fv)(GLint location, GLsizei count, const GLfloat *value) = nullptr;
    void(SGN_GL_APIENTRY *Uniform4fv)(GLint location, GLsizei count, const GLfloat *value) = nullptr;
    void(SGN_GL_APIENTRY *GetUniformfv)(GLuint program, GLint location, GLfloat *params) = nullptr;
    void(SGN_GL_APIENTRY *VertexAttribPointer)(GLuint index, GLint size, GLenum type, GLboolean normalized,
                                               GLsizei stride, const void *pointer) = nullptr;
    void(SGN_GL_APIENTRY *EnableVertexAttribArray)(GLuint index) = nullptr;
    void(SGN_GL_APIENTRY *DisableVertexAttribArray)(GLuint index) = nullptr;
    void(SGN_GL_APIENTRY *DrawArrays)(GLenum mode, GLint first, GLsizei count) = nullptr;
    void(SGN_GL_APIENTRY *DrawElements)(GLenum mode, GLsizei count, GLenum type, const void *indices) = nullptr;
    void(SGN_GL_APIENTRY *GenBuffers)(GLsizei n, GLuint *buffers) = nullptr;
    void(SGN_GL_APIENTRY *DeleteBuffers)(GLsizei n, const GLuint *buffers) = nullptr;
    void(SGN_GL_APIENTRY *BindBuffer)(GLenum target, GLuint buffer) = nullptr;
    void(SGN_GL_APIENTRY *BufferData)(GLenum target, GLsizeiptr size, const void *data, GLenum usage) = nullptr;
    void(SGN_GL_APIENTRY *BufferSubData)(GLenum target, GLintptr offset, GLsizeiptr size, const void *data) = nullptr;
    void(SGN_GL_APIENTRY *GetBufferSubData)(GLenum target, GLintptr offset, GLsizeiptr size, void *data) = nullptr;
    // Vertex array objects (desktop GL 2.0+ core / ES VAO extension). Optional:
    // when absent, the backend shares the default attribute state.
    void(SGN_GL_APIENTRY *GenVertexArrays)(GLsizei n, GLuint *arrays) = nullptr;
    void(SGN_GL_APIENTRY *DeleteVertexArrays)(GLsizei n, const GLuint *arrays) = nullptr;
    void(SGN_GL_APIENTRY *BindVertexArray)(GLuint array) = nullptr;
    void(SGN_GL_APIENTRY *Enable)(GLenum cap) = nullptr;
    void(SGN_GL_APIENTRY *Disable)(GLenum cap) = nullptr;
    void(SGN_GL_APIENTRY *BlendFunc)(GLenum sfactor, GLenum dfactor) = nullptr;
    void(SGN_GL_APIENTRY *BlendFuncSeparate)(GLenum sfactorRGB, GLenum dfactorRGB, GLenum sfactorAlpha,
                                              GLenum dfactorAlpha) = nullptr;
    void(SGN_GL_APIENTRY *GetTexParameteriv)(GLenum target, GLenum pname, GLint *params) = nullptr;
    void(SGN_GL_APIENTRY *DepthFunc)(GLenum func) = nullptr;
    void(SGN_GL_APIENTRY *DepthMask)(GLboolean flag) = nullptr;
    void(SGN_GL_APIENTRY *CullFace)(GLenum mode) = nullptr;
    void(SGN_GL_APIENTRY *FrontFace)(GLenum mode) = nullptr;
    void(SGN_GL_APIENTRY *ColorMask)(GLboolean r, GLboolean g, GLboolean b, GLboolean a) = nullptr;
    void(SGN_GL_APIENTRY *Viewport)(GLint x, GLint y, GLsizei width, GLsizei height) = nullptr;
    void(SGN_GL_APIENTRY *Scissor)(GLint x, GLint y, GLsizei width, GLsizei height) = nullptr;
    void(SGN_GL_APIENTRY *ClearColor)(GLfloat r, GLfloat g, GLfloat b, GLfloat a) = nullptr;
    void(SGN_GL_APIENTRY *ClearDepthf)(GLfloat d) = nullptr;
    void(SGN_GL_APIENTRY *ClearDepth)(double d) = nullptr; // desktop GL name; one of both is bound
    void(SGN_GL_APIENTRY *Clear)(GLbitfield mask) = nullptr;
    void(SGN_GL_APIENTRY *GenFramebuffers)(GLsizei n, GLuint *framebuffers) = nullptr;
    void(SGN_GL_APIENTRY *DeleteFramebuffers)(GLsizei n, const GLuint *framebuffers) = nullptr;
    void(SGN_GL_APIENTRY *BindFramebuffer)(GLenum target, GLuint framebuffer) = nullptr;
    void(SGN_GL_APIENTRY *FramebufferTexture2D)(GLenum target, GLenum attachment, GLenum textarget, GLuint texture,
                                                GLint level) = nullptr;
    void(SGN_GL_APIENTRY *FramebufferRenderbuffer)(GLenum target, GLenum attachment, GLenum renderbuffertarget,
                                                   GLuint renderbuffer) = nullptr;
    void(SGN_GL_APIENTRY *GenRenderbuffers)(GLsizei n, GLuint *renderbuffers) = nullptr;
    void(SGN_GL_APIENTRY *DeleteRenderbuffers)(GLsizei n, const GLuint *renderbuffers) = nullptr;
    void(SGN_GL_APIENTRY *BindRenderbuffer)(GLenum target, GLuint renderbuffer) = nullptr;
    void(SGN_GL_APIENTRY *RenderbufferStorage)(GLenum target, GLenum internalformat, GLsizei width,
                                              GLsizei height) = nullptr;
    GLenum(SGN_GL_APIENTRY *CheckFramebufferStatus)(GLenum target) = nullptr;
    void(SGN_GL_APIENTRY *ReadPixels)(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type,
                                      void *pixels) = nullptr;
    void(SGN_GL_APIENTRY *Flush)() = nullptr;
    void(SGN_GL_APIENTRY *Finish)() = nullptr;
};

// Resolves every entry point through `resolve` (a wglGetProcAddress-style
// lookup; on non-Windows hosts the factory passes dlsym or direct addresses).
using ResolveFn = void *(*)(const char *);
// Fills the table; returns false and fills `missing` with the first unresolved
// entry name. GL 1.1-era functions (GetString, GetError, ...) may resolve
// through a fallback static lookup supplied by the platform factory.
bool load_gl_api(Api &, ResolveFn resolve, ResolveFn static_fallback = nullptr);
} // namespace sgn::gl
