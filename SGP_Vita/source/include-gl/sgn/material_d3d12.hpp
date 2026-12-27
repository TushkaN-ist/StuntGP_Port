#pragma once
// NEW HOST (GL runtime shim) for sgn/material_d3d12.hpp. The glue names
// sgn::MaterialD3D12 and sgn::MaterialTransparencyStorage; this overlay binds
// them to the GL adapter behind the same neutral retail::MaterialTextureBackend
// interface. sgn::SourceMenuMaterialRecovery is the shared empty tag and comes
// from the GL material header (the D3D12 header defines it locally). The D3D12
// name must stay a real class (the shared glue headers forward-declare
// `class MaterialD3D12;`), so the shim derives it from the GL adapter with
// inherited constructors; no state, override or behaviour is added.
#include "sgn/gl/material_gl.hpp"

namespace sgn
{
using MaterialTransparencyStorage = sgn::gl::MaterialTransparencyStorageGL;

class MaterialD3D12 final : public sgn::gl::MaterialGL
{
  public:
    using sgn::gl::MaterialGL::MaterialGL;
    // The D3D12 glue names these as MaterialD3D12 members. Inherited members
    // keep the BASE-class mangle, so the D3D12-compiled archives would bind
    // the D3D12 library's implementations onto this object's GL layout; each
    // redeclaration keeps the name on the GL type and forwards instead.
    void release_all() override;
    std::uint8_t &current_transparency() override;
    void begin_pending_record(std::uint32_t motion_index) override;
    retail::CompletedMaterialUpload upload(retail::PreparedMaterialPixels pixels) override;
    retail::CompletedMaterialUpload generate(std::uint32_t dimension) override;
    std::uint32_t upload_font_primary(retail::PreparedMaterialPixels pixels);
    void require_font_upload_ready() const;
    void reset_transparency_430690();
    std::uint64_t resource_epoch() const;
    std::uint32_t resource_entries() const;
    std::uint32_t resource_primary_token(std::uint32_t slot) const;
};
} // namespace sgn
