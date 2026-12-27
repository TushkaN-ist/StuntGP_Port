#include "sgn/gl/vita_overlay.hpp"
#include "gxm/utilities.hpp"
#include <cstring>

namespace sgn::vita
{
namespace
{
// 7 rows x 5 bits per glyph; bit 0x10 is the left pixel of a row.
struct Glyph
{
    char ch;
    unsigned char rows[7];
};
constexpr Glyph glyphs[] = {
    {'A', {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}},
    {'B', {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}},
    {'C', {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}},
    {'D', {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C}},
    {'E', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}},
    {'F', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}},
    {'G', {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0E}},
    {'H', {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}},
    {'I', {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}},
    {'J', {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C}},
    {'K', {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}},
    {'L', {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}},
    {'M', {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}},
    {'N', {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}},
    {'O', {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}},
    {'P', {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}},
    {'Q', {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}},
    {'R', {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}},
    {'S', {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}},
    {'T', {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}},
    {'U', {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}},
    {'V', {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}},
    {'W', {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11}},
    {'X', {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}},
    {'Y', {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04}},
    {'Z', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}},
    {'0', {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}},
    {'1', {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}},
    {'2', {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}},
    {'3', {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E}},
    {'4', {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}},
    {'5', {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}},
    {'6', {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}},
    {'7', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}},
    {'8', {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}},
    {'9', {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}},
    {' ', {0, 0, 0, 0, 0, 0, 0}},
    {':', {0x00, 0x04, 0x00, 0x00, 0x04, 0x00, 0x00}},
    {'.', {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C}},
    {'-', {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}},
    {'/', {0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10}},
    {'(', {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02}},
    {')', {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08}},
    {'_', {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F}},
    {'+', {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00}},
    {',', {0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x08}},
    {'%', {0x19, 0x1A, 0x02, 0x04, 0x08, 0x0B, 0x13}},
};
constexpr unsigned atlas_cells = 128; // glyph slots (direct ASCII index)

constexpr unsigned atlas_columns = 16, cell_pixels = 8;
constexpr unsigned atlas_rows = atlas_cells / atlas_columns;
constexpr unsigned atlas_width = atlas_columns * cell_pixels, atlas_height = atlas_rows * cell_pixels;

} // namespace

bool Overlay::init(unsigned screen_width, unsigned screen_height)
{
    width_ = screen_width;
    height_ = screen_height;
    // RGBA atlas: 128 cells of 8x8, glyph bitmap inside each cell margin.
    static unsigned char pixels[atlas_width * atlas_height * 4];
    std::memset(pixels, 0, sizeof pixels);
    for (const auto &g : glyphs)
    {
        const unsigned char index = static_cast<unsigned char>(g.ch) & (atlas_cells - 1);
        // cell origin: column (index%16)*8, row (index/16)*8
        unsigned char *origin = pixels + ((index / atlas_columns) * cell_pixels * atlas_width + (index % atlas_columns) * cell_pixels) * 4;
        for (unsigned row = 0; row < 7; ++row)
            for (unsigned col = 0; col < 5; ++col)
                if (g.rows[row] & (0x10u >> col))
                {
                    unsigned char *texel = origin + ((row + 1) * atlas_width + col + 1) * 4;
                    texel[0] = texel[1] = texel[2] = texel[3] = 255;
                }
    }
    texture_ = gxm::upload_rgba(pixels, atlas_width, atlas_height);
    return texture_ != 0;
}

unsigned Overlay::text_width(const char *text) const noexcept
{
    return static_cast<unsigned>(std::strlen(text)) * 8u;
}

void Overlay::add_text(unsigned x, unsigned y_top, const char *text, float r, float g, float b) noexcept
{
    if (batch_used_ && (color_[0] != r || color_[1] != g || color_[2] != b))
        flush();
    color_[0] = r;
    color_[1] = g;
    color_[2] = b;
    color_[3] = 1.f;
    float x0 = static_cast<float>(x);
    const float y0 = static_cast<float>(y_top);
    for (const char *p = text; *p; ++p)
    {
        if (batch_used_ + 6 > batch_vertices_max)
            flush();
        const char ch = *p >= 'a' && *p <= 'z' ? char(*p - 'a' + 'A') : *p;
        const unsigned index = static_cast<unsigned char>(ch) & (atlas_cells - 1);
        const float u0 = static_cast<float>(index % atlas_columns) / atlas_columns;
        const float v0 = static_cast<float>(index / atlas_columns) / atlas_rows;
        const float cell_u = 1.f / atlas_columns;
        const float cell_v = 1.f / atlas_rows;
        // map pixel space to clip space (y grows downward)
        const auto push = [&](float px, float py, float u, float v) {
            float *out = batch_ + batch_used_ * 4;
            out[0] = px / width_ * 2.f - 1.f;
            out[1] = 1.f - py / height_ * 2.f;
            out[2] = u;
            out[3] = v;
            ++batch_used_;
        };
        const float x1 = x0 + 8.f;
        const float y1 = y0 + 8.f;
        push(x0, y0, u0, v0);
        push(x1, y0, u0 + cell_u, v0);
        push(x1, y1, u0 + cell_u, v0 + cell_v);
        push(x0, y0, u0, v0);
        push(x1, y1, u0 + cell_u, v0 + cell_v);
        push(x0, y1, u0, v0 + cell_v);
        x0 += 8.f;
    }
}

void Overlay::flush() noexcept
{
    if (batch_used_ && texture_)
    {
        try { gxm::draw_text(texture_, batch_, batch_used_, color_); }
        catch (...) {} // Logging an error must not recursively trigger another failure screen.
    }
    batch_used_ = 0;
}

void Overlay::shutdown() noexcept
{
    gxm::retire_texture(texture_);
    texture_ = 0;
}
} // namespace sgn::vita
