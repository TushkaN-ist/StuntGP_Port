#pragma once
#include "camera_model_basis.hpp"
#include <cstddef>
#include <cstring>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

namespace sgn::retail::detail
{
// One synchronous split-screen frame. Cache just the part and outer
// products. Never retain camera state, a PMD pointer or a matrix reference.
class VitaModelBasis
{
    using Word = std::uint32_t;
    static_assert(sizeof(CameraModelTransform) == 28 * sizeof(float));
    static constexpr auto skip = offsetof(CameraModelTransform, scale);
    static_assert(skip == sizeof(CameraVector)); // position enters only in for_camera()
    struct Slot
    {
        Word epoch;
        bool multipart;
        alignas(float) unsigned char outer[sizeof(CameraModelTransform) - skip], part[sizeof(CameraModelTransform)];
        CameraMatrix basis;
    };
    Slot slots_[256]{};

    // Compare the entire key as opaque bits. This also handles +/-0
    // and denormals on NEON, unlike a floating-point vector comparison.
    template<std::size_t N>
    static bool equal(const unsigned char (&previous)[N], const unsigned char *live) noexcept
    {
#if defined(__ARM_NEON)
        static_assert(N % 16 == 0);
        auto diff = veorq_u8(vld1q_u8(previous), vld1q_u8(live));
        for (std::size_t i = 16; i < N; i += 16)
            diff = vorrq_u8(diff, veorq_u8(vld1q_u8(previous + i), vld1q_u8(live + i)));
        const auto both = vorr_u8(vget_low_u8(diff), vget_high_u8(diff));
        return vget_lane_u64(vreinterpret_u64_u8(both), 0) == 0;
#else
        return std::memcmp(previous, live, N) == 0;
#endif
    }

    template<std::size_t N>
    static void copy(unsigned char (&dest)[N], const unsigned char *live) noexcept
    {
#if defined(__ARM_NEON)
        static_assert(N % 16 == 0);
        for (std::size_t i = 0; i < N; i += 16)
            vst1q_u8(dest + i, vld1q_u8(live + i));
#else
        std::memcpy(dest, live, N);
#endif
    }

  public:
    void reset() noexcept
    {
        for (auto &slot : slots_) slot.epoch = 0;
    }

    CameraMatrix view(Word epoch, Word hash, const CameraModelTransform &model, const CameraModelTransform *part,
                      CameraVector eye, const CameraMatrix &rotation) noexcept
    {
        auto &slot = slots_[hash & 255u];
        const auto *outer = reinterpret_cast<const unsigned char *>(&model) + skip;
        const auto *inner = reinterpret_cast<const unsigned char *>(part);
        // Exact operands, including negative zero, are mandatory even
        // when an arena slot or the same PMD part is used by another car.
        if (slot.epoch != epoch || slot.multipart != (part != nullptr) ||
            !equal(slot.outer, outer) ||
            (part && !equal(slot.part, inner)))
        {
            slot.basis = camera_transform::model_basis(model, part);
            slot.epoch = epoch;
            slot.multipart = part != nullptr;
            copy(slot.outer, outer);
            if (part) copy(slot.part, inner);
        }
        return camera_transform::for_camera(slot.basis, model.position, eye, rotation);
    }
};
} // namespace sgn::retail::detail
