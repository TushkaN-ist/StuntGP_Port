#pragma once
// NEW HOST (GL runtime shim) for sgn/font_material_d3d12.hpp. The GL font
// target implements the same retail::FontAtlasUploadTarget contract behind the
// D3D12 names. sgn::gl::FontMaterialPrimarySlot (GL material header) carries
// the D3D12 slot borrow shape, so both production constructors keep their
// signatures: span<const FontMaterialPrimarySlot> + the material cursor, or
// the sole retail::PhysicalMaterialStorage owner.
#include "sgn/gl/material_gl.hpp"
#include "sgn/retail_font_resources.hpp"

namespace sgn
{
using FontMaterialPrimarySlot = sgn::gl::FontMaterialPrimarySlot;
using FontMaterialD3D12Target = sgn::gl::FontMaterialGLTarget;
} // namespace sgn
