#pragma once
#include "sgn/source_pmd_model.hpp"

namespace sgn::retail
{
struct ViewMatrixArena;
namespace detail
{
// One synchronous draw operation on one PMD. The allocation has a fixed
// address and extent until release. Keep the model view to check its lifetime
// and generation again after a virtual stack callback. No pointer escapes.
class VehiclePmd
{
    using W = std::uint32_t;
    SourcePmdByteView file_;
    std::span<std::uint8_t> bytes_;

  public:
    VehiclePmd(const SourcePmdModelView &model, SourceAllocationBank *bank) : file_(model.bytes())
    {
#if !SGN_SOURCE_PROVENANCE
        if (bank)
            bytes_ = bank->bytes(file_.access_->allocation); // model.bytes() already admitted the full file
#else
        (void)bank;
#endif
    }
    VehiclePmd(const VehiclePmd &) = delete;
    VehiclePmd &operator=(const VehiclePmd &) = delete;

    bool borrowed() const noexcept { return !bytes_.empty(); }
    void after_callback() const
    {
        if (borrowed())
            (void)file_.size();
    }
    W size() const { return borrowed() ? static_cast<W>(bytes_.size()) : file_.size(); }

    // Same root projection as SourcePmdModelView::descriptor. Validate
    // all 0x68 bytes before the first field, even when only one is used.
    // Relative offsets are constants or selected from the four LOD slots.
    struct Descriptor
    {
        const VehiclePmd &file;
        W base;

        template <SourcePmdValue T = W> T read(W at) const
        {
            pmd_extent(0x68, at, sizeof(T));
            return file.read<T>(base + at, 0x42efb0);
        }
        template <SourcePmdValue T> void write(W at, T value) const
        {
            pmd_extent(0x68, at, sizeof(T));
            file.write(base + at, value);
        }
    };
    Descriptor descriptor() const &
    {
        const W base = pmd_add(0x148, read<W>(0x4c, 0x42efb0));
        pmd_extent(size(), base, 0x68);
        return {*this, base};
    }
    Descriptor descriptor() const && = delete;

    // 42ECA0 admits complete contiguous 64-byte records. The relocation
    // metadata cannot be edited by a model write. Report only the run at
    // the reached address, so an invalid later record still fails in order.
    W relocated_run(W at) const
    {
        for (const auto range : file_.access_->relocated_parts)
        {
            const W delta = at - range.offset;
            if (at >= range.offset && !(delta & 63) && delta < range.bytes)
                return (range.bytes - delta) / 64;
        }
        throw_pmd_format("PMD part was not relocated in this allocation");
    }

    template <SourcePmdValue T> T read(W at, W site) const
    {
        if (!borrowed())
            return file_.field<T>(at).value(site);
        pmd_extent(bytes_.size(), at, sizeof(T));
        T value;
        std::memcpy(&value, bytes_.data() + at, sizeof(T));
        return value;
    }
    template <SourcePmdValue T> void write(W at, const T &value) const
    {
        if (!borrowed())
            return file_.field<T>(at).set(value);
        pmd_extent(bytes_.size(), at, sizeof(T));
        std::memcpy(bytes_.data() + at, &value, sizeof(T));
    }
    SourceTransportWord load_transport_word(W at, W site) const
    {
        if (!borrowed())
            return file_.load_transport_word(at, site);
        return SourceTransportWord::known(read<W>(at, site));
    }
    void store_transport_word(W at, const SourceTransportWord &value, W site) const
    {
        if (!borrowed())
            return file_.store_transport_word(at, value, site);
        write(at, value.numeric(site));
    }
};

void allocate_vehicle_part_matrices_450150(const SourcePmdModelView &, ViewMatrixArena &, SourceAllocationBank *);
} // namespace detail
} // namespace sgn::retail
