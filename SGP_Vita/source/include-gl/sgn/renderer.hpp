#pragma once
// NEW HOST (GL runtime shim) for sgn/renderer.hpp. The application glue names
// sgn::Renderer, sgn::GraphicsError and the presentation-role types; this
// overlay binds Renderer to the verified GL backend (sgn::gl::RendererGL)
// while keeping the D3D12 renderer's supporting type shapes that the shared
// glue reads. The GL renderer raises sgn::GraphicsError (defined with the GL
// backend header) with code 0x8000FFFF for its infrastructure failures;
// FormatError keeps reporting the source-validation contract unchanged.
#include "sgn/assets.hpp"
#include "sgn/gl/renderer_gl.hpp"
#include "sgn/retail_projection.hpp"
#include "sgn/sdr_gamma.hpp"
#include <filesystem>
#include <optional>
#include <string>
#ifdef _WIN32
#include <windows.h>
#endif

namespace sgn
{
struct CapturedPolygonSubmission; // neutral glue type (sgn/polygon_submission.hpp)

using Renderer = sgn::gl::RendererGL;
using PolygonSurfaceFlip = sgn::gl::PolygonSurfaceFlip;

// The glue's role struct must stay a real type (polygon_submission_capture.hpp
// forward-declares `struct PolygonSurfaceRoles;`), so the shim carries the
// same four-field shape and converts to/from the GL backend's roles in both
// directions. Image ids remain stable host handles; back may be submitted but
// not yet presented.
struct PolygonSurfaceRoles
{
    bool active{};
    std::uint64_t front_image{}, back_image{};
    unsigned width{}, height{};
    PolygonSurfaceRoles() = default;
    PolygonSurfaceRoles(const sgn::gl::PolygonSurfaceRoles &roles) noexcept
        : active(roles.active), front_image(roles.front_image), back_image(roles.back_image), width(roles.width),
          height(roles.height)
    {
    }
    operator sgn::gl::PolygonSurfaceRoles() const noexcept
    {
        sgn::gl::PolygonSurfaceRoles roles;
        roles.active = active;
        roles.front_image = front_image;
        roles.back_image = back_image;
        roles.width = width;
        roles.height = height;
        return roles;
    }
};

// Creation options and host state live on the GL backend (renderer_gl.hpp);
// the glue names them through the sgn:: spellings exactly like the D3D12
// renderer's own types.
using RenderOptions = sgn::gl::RendererGL::RenderOptions;
using RendererHostState = sgn::gl::RendererGL::RendererHostState;
using RenderStats = sgn::gl::RendererGL::Stats;
using RendererAdapterInfo = sgn::gl::RendererAdapterInfo;
using RendererDeviceInfo = sgn::gl::RendererDeviceInfo;
} // namespace sgn
