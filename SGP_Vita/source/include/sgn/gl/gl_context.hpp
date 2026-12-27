#pragma once
// NEW HOST (GL preparation): the native window/context seam of the GL backend.
// This build ships the Win32/WGL implementation (any GL 2.1+ compatibility
// context, hidden windows supported). A PS Vita build replaces this file with
// an EGL/vitaGL implementation of the same small surface; nothing else in
// sgn::gl names a windowing API.
#include "sgn/gl/gl_es2.hpp"
#include <memory>
#include <string>

namespace sgn::gl
{
// Opaque native window handle (HWND on Win32). The renderer never dereferences
// it; only the context factory does.
using NativeWindow = void *;

// One bound GL context for one native window. MakeCurrent is single-threaded
// (the polygon presentation is single-threaded like the D3D12 backend).
class Context
{
  public:
    virtual ~Context() = default;
    virtual bool make_current() = 0;
    virtual void swap_buffers() = 0;
    // 0 = no vsync wait, 1 = one swap per refresh.
    virtual void swap_interval(int) = 0;
    virtual Api &api() noexcept = 0;
    virtual NativeWindow native_window() const noexcept = 0;
    // "GL_VERSION" string as reported by the bound context.
    virtual std::string version_string() const = 0;
    // True when the context can sample GL_BGRA + UNSIGNED_SHORT_1_5_5_5_REV
    // texture data (desktop GL). GLES2 targets always expand to RGBA8.
    virtual bool supports_native_a1r5g5b5() const noexcept = 0;
};
// Creates a context for `window` (created by the platform layer). On failure
// returns null and fills `error`.
std::unique_ptr<Context> make_wgl_context(NativeWindow window, bool debug, std::string *error);
// PS Vita build: vitaGL owns the SceGxm context (vglInit); `window` is unused.
std::unique_ptr<Context> make_vita_context(NativeWindow window, bool debug, std::string *error);
} // namespace sgn::gl
