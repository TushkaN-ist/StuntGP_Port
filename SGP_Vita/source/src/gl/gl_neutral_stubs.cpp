// NEW HOST (GL composition): GL-side definitions of the neutral surface
// helpers whose D3D12 bodies live in polygon_d3d12.cpp (a D3D12 archive the
// GL executable never links). The semantics mirror polygon_d3d12.cpp's
// polygon_texture_consistent: recorded profile/format/scale/recovery agree.
#include "sgn/gl/polygon_gl.hpp"
#include "sgn/gl/material_gl.hpp"
#include "sgn/material_d3d12.hpp"
#include "sgn/gpu_world.hpp"

namespace sgn
{
bool polygon_texture_consistent(const gl::GpuTexture &texture) noexcept
{
    if (!texture.name || !texture.recovery || texture.format != polygon_profile_texture_format(texture.profile))
        return false;
    const std::uint64_t scale = texture.scale;
    if (!(scale == 1 || ((scale == 2 || scale == 4) && scale <= texture.profile.upscale)))
        return false;
    return texture.width == texture.recovery->width * scale && texture.height == texture.recovery->height * scale;
}
} // namespace sgn

// NEW HOST (GL menu): the mesh GPU world has no GL implementation; the menu
// glue's device production calls these unconditionally, so they no-op here.
namespace sgn::gpu_world
{
void attach(sgn::Renderer &, sgn::PolygonDeviceContext &,
            const sgn::retail::PolygonSubmissionSink &)
{
}
void detach() noexcept {}
namespace detail
{
// WorldDraw is an internal D3D12 mesh-draw accumulator type (gpu_world_d3d12.cpp);
// the name/scope spelling is what the mangled reference needs.
struct WorldDraw;
bool attached_to(const sgn::retail::PolygonSubmissionSink &)
{
    return false; // no mesh world is ever attached on the GL runtime
}
void insert_world_draw(const std::shared_ptr<const StaticMesh> &, WorldDraw &&) {}
} // namespace detail
} // namespace sgn::gpu_world

// The D3D12-compiled menu archives call these as qualified MaterialD3D12
// members; the shim subclass redeclares them (inherited members keep the base
// mangle), and the definitions here forward to the GL implementation so no
// D3D12 archive object is ever pulled for them.
void sgn::MaterialD3D12::release_all() { sgn::gl::MaterialGL::release_all(); }
std::uint8_t &sgn::MaterialD3D12::current_transparency() { return sgn::gl::MaterialGL::current_transparency(); }
void sgn::MaterialD3D12::begin_pending_record(std::uint32_t motion_index)
{
    sgn::gl::MaterialGL::begin_pending_record(motion_index);
}
sgn::retail::CompletedMaterialUpload sgn::MaterialD3D12::upload(sgn::retail::PreparedMaterialPixels pixels)
{
    return sgn::gl::MaterialGL::upload(pixels);
}
sgn::retail::CompletedMaterialUpload sgn::MaterialD3D12::generate(std::uint32_t dimension)
{
    return sgn::gl::MaterialGL::generate(dimension);
}
std::uint32_t sgn::MaterialD3D12::upload_font_primary(sgn::retail::PreparedMaterialPixels pixels)
{
    return sgn::gl::MaterialGL::upload_font_primary(pixels);
}
void sgn::MaterialD3D12::require_font_upload_ready() const { sgn::gl::MaterialGL::require_font_upload_ready(); }
void sgn::MaterialD3D12::reset_transparency_430690() { sgn::gl::MaterialGL::reset_transparency_430690(); }
std::uint64_t sgn::MaterialD3D12::resource_epoch() const { return sgn::gl::MaterialGL::resource_epoch(); }
std::uint32_t sgn::MaterialD3D12::resource_entries() const { return sgn::gl::MaterialGL::resource_entries(); }
std::uint32_t sgn::MaterialD3D12::resource_primary_token(std::uint32_t slot) const
{
    return sgn::gl::MaterialGL::resource_primary_token(slot);
}
