#pragma once
#include "gl/vita_world_state.hpp"
#include "vita_vertex_packet.hpp"
#include <cstdint>
#include <span>
#include <cstring>
#include <array>
#include <cmath>
#include <stdexcept>

namespace sgn::vita
{
// Only the synchronous game-thread producer can own a pass. Raw PMD views
// expire before the next camera can animate a mesh or move the light basis.
using GpuBytes = std::span<const std::uint8_t>;
struct ModelInput
{
    const void *target{};
    GpuBytes xyz;
    std::array<float,12> matrix;
    bool track{};
};
struct LightInput
{
    const void *target{};
    GpuBytes normals;
    unsigned rows{};
    std::array<float,40> data;
};

template<class T> struct PassTable
{
    struct Slot { unsigned epoch; T value; };
    std::array<Slot,512> slots{};
    unsigned epoch{};
    void begin() noexcept
    {
        if (++epoch == 0) { for (auto &s : slots) s.epoch = 0; ++epoch; }
    }
    T *lookup(const void *p, bool insert = false) noexcept
    {
        const auto key = (std::uint32_t(reinterpret_cast<std::uintptr_t>(p)) * 2654435761u) >> 23;
        for (unsigned i = 0; i != 6; ++i)
        {
            auto &slot = slots[(key+i) & 511u];
            if (slot.epoch != epoch)
            {
                if (!insert) return nullptr;
                slot.epoch = epoch;
                slot.value.target = p;
                return &slot.value;
            }
            if (slot.value.target == p) return &slot.value;
        }
        return nullptr;
    }
};
struct WorldPass
{
    PassTable<ModelInput> models;
    PassTable<LightInput> lamps;
    std::array<float,4> view;
    unsigned projected{}, spatial{}, objects{}, lit{};
};
inline WorldPass *gpu_pass{};
struct WorldScope
{
    WorldPass *saved;
    explicit WorldScope(bool enabled) : saved(gpu_pass)
    {
        static WorldPass storage{};
        gpu_pass = enabled && !saved ? &storage : nullptr;
        if (gpu_pass)
        {
            storage.models.begin();
            storage.lamps.begin();
            storage.projected = storage.spatial = storage.objects = storage.lit = 0;
        }
    }
    ~WorldScope() { gpu_pass = saved; }
    WorldScope(const WorldScope &) = delete;
};

inline bool defer_model(GpuBytes input, GpuBytes output, const float *mat, float px, float py,
                        bool track=false) noexcept
{
    if (!gpu_pass || output.empty() || output.size()%32 || input.size()<output.size()/2-4)
        return false;
    auto *model = gpu_pass->models.lookup(output.data(),true);
    if (!model) return false;
    model->xyz = input;
    model->track = track;
    for (unsigned i=0; i<4; ++i)
    {
        model->matrix[i] = mat[4*i]*px;
        model->matrix[4+i] = mat[4*i+1]*py;
        model->matrix[8+i] = mat[4*i+2];
    }
    return true;
}

template<class Lights> inline void record_lighting(GpuBytes rows, GpuBytes normals, unsigned stride,
                        const Lights &sources, unsigned count, const std::array<std::uint32_t,3> &ambient,
                        bool specular, unsigned shift)
{
    if (!gpu_pass) return;
    auto *light = gpu_pass->lamps.lookup(rows.data(),true);
    if (!light) return;
    light->rows = 0; // a later CPU-only write invalidates an earlier description
    if (stride != 1 || !count || count > 3 || normals.empty() || shift > 11) return;
    auto &data = light->data;
    data.fill(0.f);
    for (unsigned i=0;i<3;i++) data[i] = float(ambient[i]);
    data[3] = specular ? 1.f / float(1u << shift) : 0.f;
    for (unsigned i = 0; i<count; ++i)
    {
        const auto &s = sources[i];
        if (s.prepared.size()<36 || s.record.size()<0x84) return;
        std::uint32_t token, type, rgb[3];
        std::memcpy(&token,s.prepared.data()+32,4);
        std::memcpy(&type,s.record.data()+4,4);
        if (type || token != s.token) return;
        auto *d = data.data()+4+12*i;
        std::memcpy(d,s.prepared.data(),12);
        std::memcpy(rgb,s.record.data()+0x78,12);
        if (specular) std::memcpy(d+8,s.prepared.data()+16,12);
        for (unsigned j=0;j<3;j++)
        {
            if (rgb[j]>65535u || !std::isfinite(d[j]) || !std::isfinite(d[8+j])) return;
            d[4+j] = float(rgb[j]);
        }
    }
    light->normals = normals;
    light->rows = unsigned(rows.size()/16);
}

struct GeometryInput
{
    const ModelInput *mesh{};
    const LightInput *light{};
    bool operator==(const GeometryInput &) const = default;
    // The checked vertex reader has already admitted the output slot and
    // attribute. Only inside lists replace that slot with an authored XYZ.
    template<auto route>
    void write(std::uint32_t *dst, const void *attribute, const void *vertex, unsigned index,
               const void *motion, std::uint32_t mode=0, std::uint32_t alpha=0) const
    {
        if (mesh)
        {
            if (index >= (mesh->xyz.size()+4)/16)
                throw std::runtime_error("PMD vertex outside GXM input");
            std::memcpy(dst, mesh->xyz.data()+index*16,12);
        }
        else
        {
            dst[0] = packet::word(vertex,0);
            dst[1] = packet::word(vertex,4);
            dst[2] = packet::word(vertex,28);
        }
        if (light)
        {
            const auto *a = static_cast<const std::uint8_t *>(attribute);
            std::uint16_t normal;
            std::memcpy(&normal,a+10,2);
            if (std::size_t(normal)*16+12 > light->normals.size())
                throw std::runtime_error("PMD normal outside GXM input");
            std::memcpy(dst+3, light->normals.data()+normal*16,12);
        }
        else
        {
            dst[3] = mesh ? 0x3f800000u : dst[2];
            packet::write_color<route>(dst,attribute,mode,alpha);
        }
        packet::write_uv<route>(dst,attribute,vertex,motion);
    }
};
}
