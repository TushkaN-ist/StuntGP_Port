#pragma once
#include "sgn/detail/world_vertex_kernels.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace sgn::retail::detail::model_lighting
{
using Word = std::uint32_t;
using Color = std::array<Word, 3>;
using Gamma = std::array<Word, 256>;
using Bytes = std::span<const std::uint8_t>;

inline bool overlap(Bytes a, Bytes b) noexcept
{
    const auto x = reinterpret_cast<std::uintptr_t>(a.data());
    const auto y = reinterpret_cast<std::uintptr_t>(b.data());
    return x <= y ? y - x < a.size() : x - y < b.size();
}

struct Directional
{
    const std::uint8_t *vectors;
    Color rgb;
};

// On Cortex-A9 this avoids three short out-of-line newlib memcmp calls
// per equation and one per normal. memcpy also admits unaligned PMD rows.
inline Color words(const std::uint8_t *p) noexcept
{
    Color result;
    std::memcpy(result.data(), p, 12);
    return result;
}
inline bool same(const Color &a, const Color &b) noexcept
{
    return !((a[0] ^ b[0]) | (a[1] ^ b[1]) | (a[2] ^ b[2]));
}

// For parts without highlights only. The result is independent of the
// camera and its half vectors. No PMD address survives the call. A tag
// is issued only for a bit-identical set of lights and ambient RGB in
// the current frame.
struct FrameLighting
{
    struct Sample
    {
        Word tag;
        Color normal;
        Word diffuse;
    };
    struct Input
    {
        Color direction, rgb;
    };
    struct Equation
    {
        Word tag, active;
        Color ambient;
        Input input[3];
    };
    Equation equations[128]{};
    Sample samples[2048]{};
    Word serial{}, boundary{};

    void begin_frame() noexcept { boundary = serial; }

    Word admit(const Directional *lights, Word active, Color ambient, const void *rows) noexcept
    {
        // The address is only a hash hint. The payload can change in
        // place even within one frame. Check all active input words.
        const Word hash = Word(reinterpret_cast<std::uintptr_t>(rows) >> 4) * 2654435761u;
        auto &eq = equations[hash >> 25];
        if (eq.tag > boundary && eq.active == active && same(eq.ambient, ambient))
        {
            Word i = 0;
            for (; i < active; ++i)
                if (!same(eq.input[i].rgb, lights[i].rgb) ||
                    !same(eq.input[i].direction, words(lights[i].vectors)))
                    break;
            if (i == active)
                return eq.tag;
        }
        if (!++serial)
        {
            // Invalidate all issued tags before allowing serial 1 again.
            for (auto &entry : equations) entry.tag = 0;
            for (auto &entry : samples) entry.tag = 0;
            boundary = 0;
            serial = 1;
        }
        eq.tag = serial;
        eq.active = active;
        eq.ambient = ambient;
        for (Word i = 0; i < active; ++i)
        {
            eq.input[i].rgb = lights[i].rgb;
            std::memcpy(eq.input[i].direction.data(), lights[i].vectors, 12);
        }
        return eq.tag;
    }
};

inline Word alpha(Word highlight, Word shift, const Gamma &gamma) noexcept
{
    const auto shifted = std::bit_cast<std::int32_t>(highlight) >> shift;
    return (gamma[shifted < 0 ? 0u : shifted > 255 ? 255u : Word(shifted)] & 0xffffff00u) << 16;
}

// 42A320/42A570. A directional light depends on the normal alone, including
// the half vector prepared for this part. Keep the two binary32 spills, sign
// tests (including -0), modulo-32-bit products, and the original light order.
template <bool Specular>
inline Word shade(const std::uint8_t *normal, const Directional *lights, Word count, Color rgb,
                  Word shift, const Gamma &gamma) noexcept
{
    Word highlight = 0;
    for (Word i = 0; i < count; ++i)
    {
        const auto &light = lights[i];
        const auto incidence = world_light_dot(light.vectors, normal);
        if (!(incidence & 0x80000000u))
            continue;
        const auto intensity = world_light_ftol(incidence);
        for (unsigned c = 0; c < 3; ++c)
            rgb[c] -= light.rgb[c] * intensity;
        if constexpr (Specular)
        {
            const auto reflected = world_light_dot(light.vectors + 16, normal);
            if (reflected & 0x80000000u)
                highlight -= world_light_ftol(reflected);
        }
    }
    const Word a = Specular ? alpha(highlight, shift, gamma) : 0x01000000u;
    for (auto &value : rgb)
        if (value > 0xff00u)
            value = 0xff00u;
    const auto diffuse = (rgb[2] << 8 & 0xff0000u) | (rgb[1] & 0xff00u) | (rgb[0] >> 8);
    return a | diffuse;
}

inline Word shade_view(FrameLighting::Sample &sample, Word tag, const std::uint8_t *normal,
                       const Directional *lights, Word active, Color ambient, const Gamma &gamma) noexcept
{
    const Color bits = words(normal);
    if (sample.tag != tag || !same(sample.normal, bits))
    {
        sample.tag = tag;
        sample.normal = bits;
        sample.diffuse = shade<false>(normal, lights, active, ambient, 0, gamma);
    }
    return sample.diffuse;
}

// Only accessed during one synchronous call on the producer thread.
// LOD0 bodies frequently exceed 64 distinct normals. Retire all results
// with one increment instead of zeroing a tag array on every part.
struct NormalScratch
{
    struct Sample { Word tag, color; };
    Sample slots[256]{};
    Word epoch{};
    Word next_part() noexcept
    {
        epoch += 0x10000u;
        if (!epoch)
        {
            for (auto &slot : slots) slot.tag = 0;
            epoch = 0x10000u;
        }
        return epoch;
    }
};

// Returns the first row still owed to the checked reader. Before accessing
// a normal check all 12 bytes for extent and disjointness from every store.
template <bool Specular, class Lights>
Word directional_rows(std::span<std::uint8_t> rows, Bytes normals, Word first, Word stride,
                      const Lights &sources, Word active, Color ambient, Word shift,
                      const Gamma &gamma, NormalScratch &scratch, FrameLighting *frame = nullptr) noexcept
{
    const auto count = Word(rows.size() / 16);
    if (first >= count || (stride != 1 && stride != 4) || active > 3 || (active && normals.empty()))
        return first;
    if (!active)
    {
        const auto packed = shade<Specular>(nullptr, nullptr, 0, ambient, shift, gamma);
        for (; first < count; first += stride)
            std::memcpy(rows.data() + first * 16u + 12, &packed, 4);
        return first;
    }
    Directional lights[3];
    for (Word j = 0; j < active; ++j)
    {
        const auto &source = sources[j];
        if (source.prepared.size() < 36 || source.record.size() < 0x84 ||
            overlap(rows, source.prepared) || overlap(rows, source.record))
            return first;
        Word token, kind;
        std::memcpy(&token, source.prepared.data() + 32, 4);
        std::memcpy(&kind, source.record.data() + 4, 4);
        if (token != source.token || kind != 0)
            return first; // point lighting also depends on the vertex position
        lights[j].vectors = source.prepared.data();
        std::memcpy(lights[j].rgb.data(), source.record.data() + 0x78, 12);
    }

    // Specular parts would still need a per-view half-vector dot product.
    // Keeping an additional mask for those is more work even at four views.
    const Word tag = !Specular && frame && stride == 1 && count >= 32
                         ? frame->admit(lights, active, ambient, rows.data()) : 0;
    const Word start = (tag * 2654435761u) >> 21;
    const auto epoch = scratch.next_part();
    for (; first < count; first += stride)
    {
        auto *row = rows.data() + first * 16u;
        std::uint16_t key;
        std::memcpy(&key, row + 10, 2);
        auto &slot = scratch.slots[key & 255u];
        if (slot.tag != (epoch | key))
        {
            const Word offset = Word(key) * 16u;
            if (offset + 12 > normals.size() || overlap(rows, normals.subspan(offset, 12)))
                break;
            const auto *normal = normals.data() + offset;
            slot.color = tag ? shade_view(frame->samples[(start + key) & 2047u], tag, normal, lights,
                                           active, ambient, gamma)
                               : shade<Specular>(normal, lights, active, ambient, shift, gamma);
            slot.tag = epoch | key;
        }
        std::memcpy(row + 12, &slot.color, 4);
    }
    return first;
}
} // namespace sgn::retail::detail::model_lighting
