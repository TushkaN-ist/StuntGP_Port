#pragma once
#include "sgn/vehicle_math.hpp"
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>

namespace sgn::retail
{
struct ModelTransform;
struct ViewMatrixArena;
}

namespace sgn::retail::detail
{
// The lifetime of the validity bits is one 442640 call. Store only numeric
// intermediates, never an address, PMD record, visibility or camera result.
// The scratch space can be reused without clearing the large arrays.
struct VehicleFrameSlot
{
    using Word = std::uint32_t;
    using Axes = std::array<VehicleVector, 2>;
    using MatrixPair = std::array<VehicleMatrix, 2>;
    struct Segments
    {
        std::array<VehicleVector, 7> positions;
        std::array<VehicleVector, 6> directions;
    };
    template <std::size_t N, class Value> struct Entry
    {
        std::array<Word, N> key;
        Value value;
    };
    Entry<2, Axes> body;
    Entry<8, Axes> basis;
    Entry<1, VehicleMatrix> steering;
    std::array<Entry<7, VehicleMatrix>, 2> wheels;
    Entry<38, Segments> segments;
    std::array<Entry<13, VehicleVector>, 2> anchors;
    std::array<Entry<9, MatrixPair>, 2> outer;

    enum Item : unsigned { Body, Basis, Steering, WheelL, WheelR, Rail, AnchorL, AnchorR, Vehicle, Shadow };
    unsigned valid{};

    template <std::size_t N, class Value>
    bool matches(unsigned item, const Entry<N, Value> &entry, const std::array<Word, N> &key) const
    {
        return (valid & (1u << item)) && entry.key == key;
    }

    template <std::size_t N, class Value>
    void remember(unsigned item, Entry<N, Value> &entry, const std::array<Word, N> &key, const Value &value)
    {
        entry.key = key;
        entry.value = value;
        valid |= 1u << item;
    }
};

class VehicleFrameScope
{
    // Both the producer and consumers run on the owning simulation thread.
    // A re-entrant draw uses the original uncached path for its whole scope.
    static inline thread_local VehicleFrameScope *active_{};
    VehicleFrameScope *previous_;
    VehicleFrameSlot *slots_{};

  public:
    explicit VehicleFrameScope(std::uint32_t split) noexcept : previous_(active_)
    {
        active_ = this;
        if (!previous_ && split >= 1 && split <= 4)
        {
            static thread_local VehicleFrameSlot slots[6]{};
            for (auto &slot : slots)
                slot.valid = 0;
            slots_ = slots;
        }
    }
    ~VehicleFrameScope() { active_ = previous_; }
    VehicleFrameScope(const VehicleFrameScope &) = delete;
    VehicleFrameScope &operator=(const VehicleFrameScope &) = delete;

    static VehicleFrameSlot *slot(unsigned index) noexcept
    {
        return active_ && active_->slots_ && index < 6 ? active_->slots_ + index : nullptr;
    }
};

// 44FDB0 still publishes a fresh pair into each view's arena.
void vehicle_outer_matrices_44fdb0(ModelTransform &, ViewMatrixArena &, unsigned slot, bool shadow);
} // namespace sgn::retail::detail
