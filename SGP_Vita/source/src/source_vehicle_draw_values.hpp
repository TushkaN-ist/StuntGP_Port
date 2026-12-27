#pragma once
#include "source_vehicle_draw_frame.hpp"
#include "source_vehicle_draw_wheels.hpp"
#include "sgn/vehicle_segments.hpp"

extern "C"
{
void sgn_vdp_normalize_44ed40(void *) noexcept;
void sgn_vdp_steering_44f800(void *, std::uint32_t, const std::uint32_t *) noexcept;
void sgn_vdp_cross_413b60(void *, const void *) noexcept;
void sgn_vdp_segment_start(void *, const void *const *) noexcept;
void sgn_vdp_segment_step(void *, const void *const *) noexcept;
void sgn_vdp_anchor(void *, const void *const *) noexcept;
}

namespace sgn::retail::detail::vehicle_draw
{
using Slot = VehicleFrameSlot;
using W = Slot::Word;

inline void body_axes(Slot *cache, VehicleVector &up, VehicleVector &forward)
{
    const std::array key{std::bit_cast<W>(up.x), std::bit_cast<W>(forward.y)};
    if (cache && cache->matches(Slot::Body, cache->body, key))
    {
        up = cache->body.value[0];
        forward = cache->body.value[1];
        return;
    }
    sgn_vdp_normalize_44ed40(&up);
    sgn_vdp_normalize_44ed40(&forward);
    if (cache)
        cache->remember(Slot::Body, cache->body, key, {up, forward});
}

inline void basis_axes(Slot *cache, const std::array<W, 8> &operands, Slot::Axes &axes)
{
    if (cache && cache->matches(Slot::Basis, cache->basis, operands))
    {
        axes = cache->basis.value;
        return;
    }
    sgn_vdp_cross_413b60(axes.data(), operands.data());
    sgn_vdp_normalize_44ed40(&axes[0]);
    sgn_vdp_normalize_44ed40(&axes[1]);
    if (cache)
        cache->remember(Slot::Basis, cache->basis, operands, axes);
}

inline void turn(Slot *cache, W angle, VehicleMatrix &steering)
{
    if (cache && cache->matches(Slot::Steering, cache->steering, std::array{angle}))
        steering = cache->steering.value;
    else
    {
        sgn_vdp_steering_44f800(steering.data(), angle, vehicle_tables::sine_bits.data());
        if (cache)
            cache->remember(Slot::Steering, cache->steering, std::array{angle}, steering);
    }
}

// 413AE5 calls out between the two wheels. Take the second rotation only
// after this call, while retaining the original steering for both.
inline void wheel(Slot *cache, unsigned side, VehicleMatrix &product, const VehicleMatrix &rotation,
                  const VehicleMatrix &steering, W angle)
{
    if (!cache)
        return wheel_axes_4139f0(product, rotation, steering);
    std::array<W, 7> key;
    key[0] = angle;
    std::memcpy(key.data() + 1, rotation.data() + 4, 12);
    std::memcpy(key.data() + 4, rotation.data() + 8, 12);
    auto &entry = cache->wheels[side];
    if (cache->matches(Slot::WheelL + side, entry, key))
        product = entry.value;
    else
    {
        wheel_axes_4139f0(product, rotation, steering);
        cache->remember(Slot::WheelL + side, entry, key, product);
    }
}

// Model-basis W lanes are transport words. Only the XYZ lanes participate
// in the local geometry, and the source stack words are always read anew.
inline void key_xyz(W *out, const VehicleVector &v, const float *basis, float heave)
{
    std::memcpy(out, &v, 12);
    for (unsigned i = 0; i != 3; ++i)
        std::memcpy(out + 3 + i * 3, basis + i * 4, 12);
    out[12] = std::bit_cast<W>(heave);
}

inline void anchor(Slot *cache, unsigned side, VehicleVector &local, const VehicleVector &v,
                   const float *basis, float heave)
{
    std::array<W, 13> key;
    if (cache)
    {
        key_xyz(key.data(), v, basis, heave);
        const auto &entry = cache->anchors[side];
        if (cache->matches(Slot::AnchorL + side, entry, key))
        {
            local = entry.value;
            return;
        }
    }
    const std::array<const void *, 3> inputs{&v, basis, &heave};
    sgn_vdp_anchor(&local, inputs.data());
    if (cache)
        cache->remember(Slot::AnchorL + side, cache->anchors[side], key, local);
}

// The six linked directions form a recurrence. Reuse its prefix outputs,
// while the caller still publishes each record at the reached PMD pointer.
class SegmentPass
{
    Slot *cache_;
    bool reuse_{};
    std::array<VehicleVector, 3> local_{};

  public:
    SegmentPass(Slot *cache, const VehicleAnchorState &anchor, const VehicleSegments &segments,
                const float *basis, float heave) : cache_(cache)
    {
        if (cache)
        {
            std::array<W, 38> key;
            key_xyz(key.data(), anchor.position, basis, heave);
            key[13] = std::bit_cast<W>(anchor.extent);
            for (unsigned i = 0; i != 6; ++i)
                std::memcpy(key.data() + 14 + i * 4, &segments.items[i].direction, 16);
            auto &entry = cache->segments;
            reuse_ = cache->matches(Slot::Rail, entry, key);
            if (reuse_)
            {
                local_[0] = entry.value.positions[0];
                return;
            }
            // A bad PMD can terminate the pass between any two stores.
            cache->valid &= ~(1u << Slot::Rail);
            entry.key = key;
        }
        const std::array<const void *, 3> initial{&anchor.position, basis, &heave};
        sgn_vdp_segment_start(local_.data(), initial.data());
        if (cache)
            cache->segments.value.positions[0] = local_[0];
    }
    const VehicleVector &position() const { return local_[0]; }
    const VehicleVector &step(unsigned i, const VehicleVector &direction, const float *basis, float extent)
    {
        if (reuse_)
        {
            const auto &result = cache_->segments.value;
            local_[0] = result.positions[i + 1];
            return result.directions[i];
        }
        const std::array<const void *, 3> inputs{&direction, basis, &extent};
        sgn_vdp_segment_step(local_.data(), inputs.data());
        if (cache_)
        {
            auto &result = cache_->segments.value;
            result.positions[i + 1] = local_[0];
            result.directions[i] = local_[1]; // includes the actual direction.W
            if (i == 5)
                cache_->valid |= 1u << Slot::Rail;
        }
        return local_[1];
    }
};
} // namespace sgn::retail::detail::vehicle_draw
