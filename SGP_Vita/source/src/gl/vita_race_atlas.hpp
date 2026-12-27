#pragma once
#include "vita_draw_list.hpp"
#include "sgn/gl/polygon_gl.hpp"
#include "vita_render_statistics.hpp"
#include <algorithm>
#include <array>
#include <memory>
#include <new>
#include <stdexcept>
#include <unordered_map>
#include <vector>
#include "gxm/textures.hpp"

extern "C" void sgn_vita_log(const char *, ...);

namespace sgn::gl {
// One atlas per race renderer. Standalone textures remain valid for older
// material snapshots, mip filtering, and assets which do not fit the atlas.
class RaceAtlas {
  struct Tile {
    unsigned x{}, y{}, width{}, height{};
    bool opaque{};
    std::weak_ptr<const PolygonTexturePixels> pixels;
    float half_u{}, half_v{};
  };
  std::unordered_map<unsigned, Tile> tiles_;
  bool built_{};
  unsigned scene_{}, samples_{}, first_draws_{}, best_draws_{};
  using TextureUses = std::unordered_map<std::uint32_t, unsigned>;
  TextureUses best_uses_, sample_uses_;

public:
  GpuTexture texture;
  void prepare(const GpuTextureBindings &bank, const CapturedPolygonFrame &frame,
               const PolygonDeviceState &initial) {
    const auto scene = vita::render_statistics.scene.load(std::memory_order_relaxed);
    if (scene != scene_) {
      if (texture.name) gxm::retire_texture(texture.name);
      texture = {};
      tiles_.clear();
      built_ = false;
      scene_ = scene;
      samples_ = best_draws_ = 0;
      best_uses_.clear();
      sample_uses_.clear();
    }
    // Wait for gameplay geometry. A loading quad can see the entire bank,
    // including menu art and alternate materials the track never binds.
    if (built_ || bank.entries.size() < 2 || frame.payload_bytes < 64 * 1024)
      return;
    constexpr unsigned width = 2048, height = 1024;
    try {
      // An early camera or loading transition can show a fraction of the grid.
      // Prefer a populated view. Small scenes use the busiest sample in the
      // first 24 eligible submissions and continue using their ordinary
      // textures throughout the sample period.
      // Reuse token slots across the introductory camera samples. Counts
      // still describe only this frame, including any newly uploaded token.
      for (auto &item : sample_uses_) item.second = 0;
      const unsigned draws = count_uses(frame, initial, sample_uses_);
      if (++samples_ == 1) first_draws_ = draws;
      if (draws > best_draws_) {
        best_draws_ = draws;
        best_uses_.swap(sample_uses_);
      }
      if (best_draws_ < 512 && samples_ < 24)
        return;
      built_ = true;
      sample_uses_.clear();
      build(bank, best_uses_, width, height);
      best_uses_.clear();
    } catch (const std::bad_alloc &) {
      // This optional batch must not prevent a level from using its existing
      // GPU textures.
      built_ = true;
      tiles_.clear();
      best_uses_.clear();
      sample_uses_.clear();
    }
  }

private:
  // A 32x32 GXM tile keeps the nearby texels of inclined road surfaces
  // adjacent in memory. The texture owner copies the final packed rows.
  static void tile_rows(std::vector<std::uint16_t> &pixels, std::uint16_t *scratch,
                        unsigned width, unsigned height, bool to_tiles) {
    for (unsigned y = 0; y < height; y += 32) {
      auto *band = pixels.data() + y * width;
      std::copy_n(band, width * 32, scratch);
      for (unsigned x = 0; x < width; x += 32)
        for (unsigned row = 0; row < 32; ++row) {
          const unsigned linear = row * width + x, tiled = x * 32 + row * 32;
          std::copy_n(scratch + (to_tiles ? linear : tiled), 32, band + (to_tiles ? tiled : linear));
        }
    }
  }

  static unsigned count_uses(const CapturedPolygonFrame &frame, const PolygonDeviceState &initial,
                             TextureUses &uses) {
    unsigned draws = 0;
    if (const auto &list = frame.native) {
      for (const auto &range : list->ranges)
        if (range.texture) { ++uses[range.texture]; ++draws; }
      return draws;
    }
    auto current = initial.texture[0].value_or(0);
    for (const auto &command : frame.commands) {
      if (const auto *texture = std::get_if<CapturedTexture>(&command)) {
        if (texture->stage == 0) current = texture->token;
      } else if (std::holds_alternative<CapturedPolygonDraw>(command) && current) {
        ++uses[current];
        ++draws;
      }
    }
    return draws;
  }

  void build(const GpuTextureBindings &bank, const TextureUses &uses, unsigned width, unsigned height) {
    const auto frequency = [&](const GpuTexture *texture) {
      const auto it = uses.find(texture->token);
      return it == uses.end() ? 0u : it->second;
    };
    std::vector<const GpuTexture *> entries;
    entries.reserve(bank.entries.size());
    for (const auto &e : bank.entries)
      if (e.format == PolygonTextureFormat::b5g5r5a1 && e.recovery &&
          e.scale == 1 && !e.profile.edge_fix && e.width && e.height &&
          e.width <= 512 && e.height <= 512 && e.recovery->width == e.width &&
          e.recovery->height == e.height &&
          e.recovery->words.size() == std::size_t(e.width) * e.height)
        entries.push_back(&e);
    std::stable_sort(
        entries.begin(), entries.end(),
        [&](const auto *a, const auto *b) {
          const auto first = frequency(a), second = frequency(b);
          if (bool(first) != bool(second)) return first != 0;
          if (a->height != b->height) return a->height > b->height;
          return first > second;
        });
    if (entries.empty())
      return;
    std::vector<std::uint16_t> pixels(width * height);
    // Keep the top of each occupied column. Narrow textures can fill the
    // gaps above shorter neighbours in a row of large road textures.
    std::vector<unsigned> skyline(width, 0);
    // The primary and alternate surfaces of a material can refer to
    // exactly the same recovered image. They only need one padded tile.
    // These identities are borrowed from the bank for this build only.
    std::unordered_map<const PolygonTexturePixels *, unsigned> packed;
    packed.reserve(entries.size());
    tiles_.reserve(entries.size());
    for (const auto *entry : entries) {
      if (const auto other = packed.find(entry->recovery.get()); other != packed.end()) {
        const auto &prior = tiles_.at(other->second);
        tiles_.emplace(entry->name, Tile{prior.x, prior.y, prior.width, prior.height,
                                         prior.opaque, entry->recovery, prior.half_u, prior.half_v});
        continue;
      }
      const auto w = entry->width, h = entry->height;
      unsigned x = 0, y = height;
      for (unsigned left = 0; left + w + 2 <= width; ++left) {
        if (skyline[left] >= y || (left && skyline[left] == skyline[left - 1]))
          continue;
        const auto first = skyline.begin() + left;
        const unsigned top = *std::max_element(first, first + w + 2);
        if (top < y) {
          x = left;
          y = top;
          if (!y) break; // no lower placement; preserve leftmost tie break
        }
      }
      if (y + h + 2 > height)
        continue;
      std::fill_n(skyline.begin() + x, w + 2, y + h + 2);
      // Opposite-edge gutters reproduce bilinear wrapping across a tile seam.
      unsigned common = 0x8000u;
      for (unsigned dy = 0; dy < h + 2; ++dy) {
        const auto *row = &entry->recovery->words[(dy == 0       ? h - 1
                                                   : dy == h + 1 ? 0
                                                                 : dy - 1) *
                                                  w];
        auto *dst = &pixels[(y + dy) * width + x];
        for (unsigned dx = 0; dx < w; ++dx) {
          common &= row[dx];
          dst[dx + 1] =
              static_cast<std::uint16_t>((row[dx] << 1) | (row[dx] >> 15));
        }
        dst[0] = dst[w];
        dst[w + 1] = dst[1];
      }
      if (tiles_.emplace(entry->name, Tile{x + 1, y + 1, w, h, common != 0, entry->recovery,
                                            0.5f / w, 0.5f / h}).second)
        packed.emplace(entry->recovery.get(), entry->name);
    }
    if (tiles_.empty())
      return;
    std::unique_ptr<std::uint16_t[]> scratch(new (std::nothrow) std::uint16_t[width * 32]);
    if (scratch)
      tile_rows(pixels, scratch.get(), width, height, true);
    const auto upload = [&](bool tiled) -> unsigned {
      try {
        return gxm::upload_atlas(pixels.data(), width, height, tiled);
      } catch (const std::runtime_error &error) {
        // The native uploader releases a failed allocation. Preserve all
        // original material bindings if neither layout is available.
        sgn_vita_log("vita-atlas: tiled=%u upload failed: %s\n", unsigned(tiled), error.what());
        return 0;
      }
    };
    texture.name = upload(bool(scratch));
    if (!texture.name && scratch) {
      // A linear texture preserves the same texel centres and gutters.
      tile_rows(pixels, scratch.get(), width, height, false);
      texture.name = upload(false);
    }
    if (!texture.name)
      tiles_.clear();
    unsigned seed_draws = 0, covered_draws = 0;
    for (const auto &[token, count] : uses)
      seed_draws += count;
    for (const auto *entry : entries)
      if (tiles_.find(entry->name) != tiles_.end())
        covered_draws += frequency(entry);
    sgn_vita_log("vita-atlas: scene=%u bank=%u eligible=%u packed=%u samples=%u first_draws=%u seed_draws=%u covered=%u\n",
                     scene_, unsigned(bank.entries.size()), unsigned(entries.size()), unsigned(tiles_.size()),
                     samples_, first_draws_, seed_draws, covered_draws);
  }

public:
  struct Binding {
    std::array<float, 2> region{};
    float min_u{}, min_v{}, max_u{}, max_v{};
    bool opaque{}, repeat{};
  };
  // Only copied into the current render's material plan. Never retain a
  // pointer into a queued frame across a material replacement or scene load.
  Binding locate(const GpuTexture &entry, const FfpSampler &sampler) const {
    const auto wrap = [](std::uint32_t a) {
      return a == gl_repeat || a == gl_clamp_to_edge;
    };
    if (!texture.name || sampler.mipmaps || !wrap(sampler.address_u) ||
        !wrap(sampler.address_v))
      return {};
    const auto it = tiles_.find(entry.name);
    if (it == tiles_.end() || !entry.recovery || it->second.width != entry.width ||
        it->second.height != entry.height || it->second.pixels.owner_before(entry.recovery) ||
        entry.recovery.owner_before(it->second.pixels))
      return {};
    const auto &r = it->second;
    const bool repeat_u = sampler.address_u == gl_repeat, repeat_v = sampler.address_v == gl_repeat;
    const float u = repeat_u ? 0.f : r.half_u;
    const float v = repeat_v ? 0.f : r.half_v;
    return {{float(r.x + 2048 * r.width) * (repeat_u ? 1.f : -1.f),
             float(r.y + 2048 * r.height) * (repeat_v ? 1.f : -1.f)},
            u, v, 1.f - u, 1.f - v, r.opaque, repeat_u && repeat_v};
  }
  ~RaceAtlas() {
    if (texture.name)
      gxm::retire_texture(texture.name);
  }
};
} // namespace sgn::gl
