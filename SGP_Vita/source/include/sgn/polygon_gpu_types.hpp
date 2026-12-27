#pragma once
// NEW HOST (GL preparation): neutral GPU-side types shared by the polygon
// rasterizers. Every definition here is byte-identical to the definition that
// used to live in sgn/polygon_d3d12.hpp; that header now includes this one and
// adds only the DXGI mapping (polygon_profile_format). Nothing in this file
// names a Windows, D3D or GL symbol: it is the portable contract for any
// backend (D3D12 today, OpenGL/GLES for the PS Vita port tomorrow).
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace sgn
{
// New platform state. No implicit retail device defaults: initialization must
// provide every state consumed by a draw, through the actual source API trace.
struct PolygonDeviceState
{
    std::array<std::optional<std::uint32_t>, 256> render;
    std::array<std::array<std::optional<std::uint32_t>, 32>, 2> stage;
    std::array<std::optional<std::uint32_t>, 2> texture;
};
struct PolygonTextureCreationEvidence
{
    std::uint32_t descriptor_flags{}, texture_stage{};
    std::uint8_t transparency_byte{};
};
// New immutable CPU recovery payload, shared by the existing GPU version and
// its captured banks. This is not a second source material/image registry.
struct PolygonTexturePixels
{
    std::uint32_t width{}, height{};
    std::vector<std::uint16_t> words;
};
// NEW HOST (R28b) conversion profile of ONE texture identity (token). It is
// fixed when the identity is created (material/font upload or 430730
// generation) from the settings snapshot at that moment, and EVERY later
// literal-word upload of that identity (430D40 replacement, device-loss
// rebind) reuses it. So a replacement always gets the same GPU format and the
// same upscale limit as its original; a mid-session settings change reaches a
// texture only at its next full load (a new identity).
struct PolygonTextureProfile
{
    bool high_precision{}; // B8G8R8A8: R28 8-bit expansion, gradient deband, 8-bit mips
    bool edge_fix{};       // R27 colour fill of alpha-0 texels
    bool mipmaps{};        // R23 mip chain (skipped only if the format lacks MIP support)
    // R28 sharp HUD: the largest 2D upscale factor (1, 2 or 4) for this identity's
    // content; 1 = never upscaled. 2D-classified content is scaled by the largest
    // of 2/4 not above it within 16384 texels, other content stays literal.
    std::uint8_t upscale{1};
    bool operator==(const PolygonTextureProfile &) const = default;
};
// NEW HOST (GL preparation): neutral texture formats of the polygon bank. The
// numeric values are fixed here; each backend maps them to its own enums
// (DXGI_FORMAT in polygon_d3d12.hpp, GL internal formats in sgn::gl).
enum class PolygonTextureFormat : std::uint32_t
{
    b5g5r5a1 = 1, // literal A1R5G5B5 words, 16 bits per texel
    b5g6r5 = 2,   // generated opaque 16-bit surfaces
    b4g4r4a4 = 3, // literal A4R4G4B4 words
    b8g8r8a8 = 4, // R28 high-precision 8-bit expansion
    r8g8b8a8 = 5  // generated 8-bit surfaces (D3D12 inspection lights)
};
constexpr PolygonTextureFormat polygon_profile_texture_format(const PolygonTextureProfile &profile) noexcept
{
    return profile.high_precision ? PolygonTextureFormat::b8g8r8a8 : PolygonTextureFormat::b5g5r5a1;
}
// NEW HOST (R23) image-quality policy of the polygon rasterizer. Not recovered
// behaviour: the default value is the exact pre-R23 path (original D3D7 stage
// filters, single-level uploads, hard alpha-test discard). The Renderer maps
// sgn::host_graphics::Settings onto it; no simulation or source-visible value
// depends on it.
struct PolygonRasterQuality
{
    enum class Filter : std::uint8_t
    {
        original = 0,
        trilinear = 1,
        anisotropic = 2
    };
    // original: the exact D3D7 MAG/MIN/MIPFILTER mapping. trilinear/anisotropic
    // upgrade only stages whose game state requests LINEAR min AND mag; POINT
    // requests (HUD/text) keep their exact point descriptor.
    Filter filter{Filter::original};
    std::uint32_t anisotropy{1}; // 1..16, used by Filter::anisotropic
    // Full CPU-built mip chains for A1R5G5B5 uploads (linear-light box filter,
    // coverage-preserving 1-bit alpha). Generated (unspecified-content)
    // textures always keep one level. Default ON: the D3D12 settings default
    // generates chains too, and the FFP samplers of the world stages request
    // them (an unchained texture under a mipmap filter samples black).
    bool generate_mipmaps{true};
    // Alpha-tested, non-blended draws use AlphaToCoverage with a sharpened
    // coverage alpha instead of discard. Effective only with >1 samples.
    bool alpha_to_coverage{};
    // NEW HOST (R27): before upload (and before mip generation) the colour of
    // every alpha-0 A1R5G5B5 texel is filled from its nearest opaque texels by
    // iterative 8-neighbour dilation; alpha bits are unchanged. Bilinear and
    // mip filtering then no longer pull the (black) key colour into cut-out
    // edges. The literal words stay the recovery source (same result on rebind).
    bool texture_edge_fix{};
    // NEW HOST (R28): A1R5G5B5 uploads become B8G8R8A8 (exact bit replication,
    // smooth 5-bit gradients debanded, 8-bit mips) when the device samples it.
    bool high_precision_textures{};
    // NEW HOST (R28): -3..3, higher = sharper; MipLODBias = -0.25 * value on the
    // upgraded (trilinear/anisotropic) samplers only.
    std::int32_t texture_sharpness{};
    // NEW HOST (R28): Catmull-Rom reconstruction of magnified LINEAR-sampled
    // world textures (perspective draws only; never point-sampled or screen-flat 2D).
    bool smooth_magnification{};
    bool operator==(const PolygonRasterQuality &) const = default;
};
// NEW HOST canvas for explicit retained-image restoration only. Values are
// captured projection dimensions, never a replacement source viewport/state.
struct PolygonLogicalRasterExtent
{
    std::uint32_t width{}, height{};
    bool operator==(const PolygonLogicalRasterExtent &) const = default;
};
} // namespace sgn
