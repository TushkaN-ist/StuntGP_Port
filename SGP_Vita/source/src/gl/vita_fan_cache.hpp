#pragma once
#include <array>
#include <cstdint>
#include <cstring>

namespace sgn::vita
{
// A PMD attribute refers to a position plus its own colour and UV. Matching
// only the position would weld UV seams. Keep a direct-mapped table local to
// this synchronous list. Collisions cost a duplicate vertex, never a lookup
// into the wrong row. Every material or row-pair change starts a new epoch.
class FanCache
{
    std::array<std::uint32_t,128> keys_{};
    std::array<std::uint16_t,128> slots_;
    std::uint32_t attrs_{}, positions_{}, epoch_{};
  public:
    void invalidate() noexcept { attrs_ = positions_ = 0; }

    template<class Emit>
    unsigned encode(const std::uint8_t *input, unsigned count, unsigned first, std::uint16_t *out,
                    std::uint32_t attrs, std::uint32_t positions, Emit emit)
    {
        if (attrs != attrs_ || positions != positions_ || !attrs || !positions) {
            attrs_ = attrs;
            positions_ = positions;
            epoch_ += 0x10000u;
            if (!epoch_) {
                keys_.fill(0);
                epoch_ = 0x10000u;
            }
        }
        unsigned next = first;
        std::uint16_t root{}, previous{};
        for (unsigned i=0; i<count; ++i) {
            std::uint16_t a;
            std::memcpy(&a,input+i*2,sizeof(a));
            const auto idx = a & (keys_.size()-1);
            const auto key = epoch_ | a;
            if (keys_[idx] != key) {
                if (!emit(a,next-first)) {
                    invalidate();
                    return ~0u; // retry the entire fan through the checked field reader
                }
                slots_[idx] = static_cast<std::uint16_t>(next++);
                keys_[idx] = key;
            }
            const auto vertex = slots_[idx];
            if (i==0) root = vertex;
            if (i>=2) {
                *out++ = root;
                *out++ = previous;
                *out++ = vertex;
            }
            previous = vertex;
        }
        return next-first;
    }
};
}
