#pragma once
#include <cstdint>
// Diagnostic glyphs for the native Vita display.
namespace sgn::vita
{
class Overlay
{
  public:
    bool init(unsigned screen_width, unsigned screen_height);
    // Glyph cell is 8x8 device pixels; every drawn glyph is one cell.
    unsigned text_width(const char *text) const noexcept;
    unsigned line_height() const noexcept { return 8u; }
    // Appends a run to the frame's batch. Set the color per run.
    void add_text(unsigned x, unsigned y_top, const char *text, float r, float g, float b) noexcept;
    // Draws every appended run, then clears the batch.
    void flush() noexcept;
    void shutdown() noexcept;

  private:
    unsigned width_{}, height_{};
    unsigned texture_{};
    // Batch grows by runs; 4 KiB vertices is far above any boot message.
    static constexpr unsigned batch_vertices_max = 4096;
    float batch_[batch_vertices_max * 4]{}; // x y u v
    unsigned batch_used_{};
    float color_[4]{1.f, 1.f, 1.f, 1.f};
};
} // namespace sgn::vita
