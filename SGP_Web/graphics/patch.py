"""Retain the Vita scene, capture, planning, atlas and batching paths.
Only device-specific draw submission and the threaded queue are replaced."""
from pathlib import Path


def transform(path: Path, text: str) -> str:
    path = Path(path)
    if path.parent.name != "gl":
        return text
    if path.name == "vita_race_presenter.hpp":
        # gl_runtime_adapter already has a synchronous fallback: submit() can
        # decline the handoff and the caller will draw on the current thread.
        begin = text.index("  private:")
        return text[:begin] + """  private:
    inline static unsigned presents_{};
    DrivingIntervals intervals_{};
  public:
    explicit VitaRacePresenter(RendererGL &) {}
    static void on_present() { ++presents_; }
    static unsigned present_count() { return presents_; }
    static bool enabled() { return false; }
    static void wait() noexcept {}
    bool can_submit() { return true; }
    static bool on_worker_thread() noexcept { return false; }
    static bool submit(CapturedSubmissionGL &&, const SdrGammaRamp &, bool = false) { return false; }
    void set_driving(bool) noexcept {}
    const DrivingIntervals &driving_intervals() const noexcept { return intervals_; }
};
}
"""
    if path.name == "material_gl.cpp":
        text = '#include "sgn/host_texture_upscale.hpp"\n' + text
        text = text.replace("    const auto token = backend_.upload_font_primary(pixels);",
                            """    const host_texture_upscale::ScopedTextureSource glyphs(
        host_texture_upscale::TextureClass::glyph);
    const auto token = backend_.upload_font_primary(pixels);""")
    if path.name == "renderer_gl.cpp":
        text = text.replace('#include "gxm/textures.inl"', '#include "webgl.hpp"')
        text = text.replace("PowerVR SGX543MP4+ (SceGxm)", "WebGL 2 (Vita renderer)")
        text = text.replace("    PolygonRasterQuality quality;", """    PolygonRasterQuality quality{
        .filter=PolygonRasterQuality::Filter::anisotropic, .anisotropy=16,
        .generate_mipmaps=true, .texture_edge_fix=true, .high_precision_textures=true};""")
        a = text.index("    // Desktop GL samples")
        b = text.index("    return profile;", a)
        text = text[:a] + """    profile.high_precision = impl.quality.high_precision_textures;
    profile.upscale = gxm::hud_factor();
""" + text[b:]
        # Restrict the optional 2x scaler to the small HUD and glyph atlases.
        # Menu page replacements and all 3D assets keep their source size.
        text = text.replace("    if (!decision)\n        return literal;", """    if (!decision ||
        (decision->texture_class != host_texture_upscale::TextureClass::glyph &&
         decision->texture_class != host_texture_upscale::TextureClass::hud))
        return literal;""")
        # Vita defaults to narrow uploads. Use its existing gradient and
        # linear-light mip processor for high-precision WebGL materials.
        text = text.replace("profile.edge_fix, false, profile.mipmaps",
                            "profile.edge_fix, profile.high_precision, profile.mipmaps")
        # An Image (as opposed to a game material) still has literal RGBA.
        # Keep packed words for recovery, sampling the full RGBA on the GPU.
        text = text.replace("pixels, const PolygonTextureProfile &profile)",
                            "pixels, const PolygonTextureProfile &profile, const void *rgba = nullptr)")
        text = text.replace("polygon_texture_profile());\n    const auto slot",
                            "polygon_texture_profile(), image.rgba.data());\n    const auto slot")
        text = text.replace("words, found->second.profile);", "words, found->second.profile, image.rgba.data());")
        text = text.replace("pixels, profile.upscale);", "pixels, rgba ? 1u : profile.upscale);")
        text = text.replace("const auto levels = host_texture_processing::prepare",
                            "const auto levels = rgba ? nullptr : host_texture_processing::prepare")
        a = text.index("            const auto level_count = levels ?")
        b = text.index("            stats.uploaded_texture_bytes", a)
        text = text[:a] + """            const auto level_count = request.levels;
            if (rgba)
                name = gxm::upload_image(rgba, image.width, image.height, level_count);
            else if (profile.high_precision)
                name = gxm::upload_words(image.width, image.height, level_count,
                    [&](unsigned i) { return std::span<const std::uint32_t>(levels->wide.at(i)); });
            else
                name = gxm::upload_words(image.width, image.height, level_count, level_words);
""" + text[b:]
        text = text.replace("texture.format = PolygonTextureFormat::b5g5r5a1;",
                            "texture.format = polygon_profile_texture_format(profile);")
        text = text.replace("            texture.profile.high_precision = false;\n", "")
    if path.name == "polygon_gl.cpp":
        text = text.replace('#include "gxm/device.hpp"', '#include "webgl.hpp"')
        a = text.index("constexpr SceGxmDepthFunc")
        b = text.index("} // namespace",a)
        text = text[:a] + text[b:]
        a = text.index("    RasterState active{")
        b = text.index("#if defined(SGN_VITA_PHASE_PROFILE)",a)
        text = text[:a] + """    gxm::upload_segment(stream, vertex_bytes, indices, index_cursor);
    for (std::size_t i = 0; i < batches; ++i)
    {
        const auto &draw = planned[i];
        const auto &raster = raster_plans[draw.plan_index];
        const bool atlas = raster.textures[0] == &impl.atlas.texture;
        const int variant = (draw.atlas_direct ? 4 : draw.atlas_repeat ? 2 : 0) +
                            int(draw.atlas_opaque) + (raster.specular_enable ? 6 : 0);
        const int shader = !race_modulation(raster) ? -2 : atlas ? variant : -1;
        gxm::draw_batch(raster, shader, canvas, draw.geometry, draw.type, draw.vertex_base,
                        draw.index_offset, draw.index_count);
        ++draws;
        atlas_draws += atlas;
    }
""" + text[b:]
    if path.name == "vita_race_atlas.hpp":
        # The GPU driver owns tiling. Keep the CPU-created gutter texels linear.
        text = text.replace("scratch(new (std::nothrow) std::uint16_t[width * 32]);","scratch;")
    return text
