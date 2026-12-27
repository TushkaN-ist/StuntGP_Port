#include "gxm/device.hpp"
#include "gxm/memory.hpp"
#include "vita_render_statistics.hpp"
extern "C" void sgn_vita_log(const char *, ...);
#include <psp2/display.h>
#include <psp2/common_dialog.h>
#include "../vita_net_link.hpp"
#include <psp2/kernel/sysmem.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <list>
#include <memory>
#include <mutex>
#include <stdexcept>

namespace sgn::gxm
{
namespace device_detail
{
constexpr unsigned width = 960, height = 544, pitch = 960;
constexpr unsigned frame_count = 3;
constexpr unsigned KiB = 1024, MiB = 1024 * KiB;
static_assert(width % SCE_GXM_TILE_SIZEX == 0 && height % SCE_GXM_TILE_SIZEY == 0);

void check(int result, const char *operation)
{
    if (result < 0)
    {
        char message[128];
        std::snprintf(message, sizeof(message), "GXM %s failed (0x%08x)", operation, unsigned(result));
        throw std::runtime_error(message);
    }
}

std::size_t rounded(std::size_t n, unsigned alignment)
{
    if (!n || !alignment || (alignment & (alignment - 1)) || n > SIZE_MAX - (alignment - 1))
        throw std::invalid_argument("GXM allocation size or alignment");
    return (n + alignment - 1) & ~(alignment - 1);
}

enum class Mapping { data, vertex_code, fragment_code };

// A mapping and its kernel allocation are released together, even on a failed
// device setup. Main memory is uncached, so CPU writes require no cache flush.
struct Block
{
    SceUID id{-1};
    void *base{};
    unsigned size{}, offset{};
    Mapping type{};
    Block() = default;
    Block(const Block &) = delete;
    Block &operator=(const Block &) = delete;
    ~Block()
    {
        if (id < 0)
            return;
        switch (type)
        {
        case Mapping::data: sceGxmUnmapMemory(base); break;
        case Mapping::vertex_code: sceGxmUnmapVertexUsseMemory(base); break;
        case Mapping::fragment_code: sceGxmUnmapFragmentUsseMemory(base); break;
        }
        sceKernelFreeMemBlock(id);
    }
    int create(const char *name, unsigned bytes, bool vram, Mapping mapping = Mapping::data)
    {
        size = rounded(bytes, vram ? 256 * KiB : 4 * KiB);
        type = mapping;
        const auto memory = vram ? SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW : SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_NC_RW;
        const auto uid = sceKernelAllocMemBlock(name, memory, size, nullptr);
        if (uid < 0)
            return uid;
        int result = sceKernelGetMemBlockBase(uid, &base);
        if (result >= 0)
        {
            switch (type)
            {
            case Mapping::data: result = sceGxmMapMemory(base, size, SCE_GXM_MEMORY_ATTRIB_RW); break;
            case Mapping::vertex_code: result = sceGxmMapVertexUsseMemory(base, size, &offset); break;
            case Mapping::fragment_code: result = sceGxmMapFragmentUsseMemory(base, size, &offset); break;
            }
        }
        if (result < 0)
        {
            sceKernelFreeMemBlock(uid);
            base = nullptr;
            return result;
        }
        id = uid;
        return 0;
    }
    void *at(unsigned start) const { return static_cast<unsigned char *>(base) + start; }
};

// Each display buffer owns a stream. Grow by whole blocks so no allocation
// ever moves the vertices of a previously submitted draw.
struct Stream
{
    std::list<Block> blocks;
    std::list<Block>::iterator current{blocks.end()};
    unsigned used{};
    void rewind() noexcept
    {
        current = blocks.begin();
        used = 0;
    }
    void *take(unsigned bytes, unsigned alignment)
    {
        for (;;)
        {
            if (current == blocks.end())
            {
                auto &block = blocks.emplace_back();
                try
                {
                    // A MAIN_NC block is page aligned. Reserve larger uploads
                    // by MiB so a few extra vertices don't remap every frame.
                    const auto reserve = bytes + (alignment > 4096 ? alignment - 1 : 0);
                    check(block.create("sgp-stream", rounded(reserve, MiB), false), "stream block");
                }
                catch (...)
                {
                    blocks.pop_back();
                    throw;
                }
                current = std::prev(blocks.end());
            }
            const auto address = reinterpret_cast<std::uintptr_t>(current->at(used));
            const unsigned pad = (0u - address) & (alignment - 1);
            const auto left = current->size - used;
            if (pad <= left && bytes <= left - pad)
            {
                used += pad + bytes;
                return current->at(used - bytes);
            }
            // After rewind, a page with no allocations this frame can be
            // retired. Keeping every former high-water mark leaks GPU space.
            if (used == 0)
                current = blocks.erase(current);
            else
                ++current;
            used = 0;
        }
    }
};

// Texture memory is independent of the context's frame stream. Suballocate
// small images instead of paying a full 256 KiB CDRAM page for each one.
struct Pool
{
    struct Range { unsigned start, size; bool free; };
    Block block;
    const bool prefer_vram;
    std::list<Range> ranges;
    Pool(unsigned bytes, bool prefer) : prefer_vram(prefer)
    {
        const auto size = std::max(2 * MiB, bytes);
        if (block.create("sgp-textures", size, prefer) < 0)
            check(block.create("sgp-textures", size, !prefer), "texture pool");
        ranges.push_back({0, block.size, true});
    }
    void *take(unsigned bytes)
    {
        for (auto it = ranges.begin(); it != ranges.end(); ++it)
        {
            if (!it->free || it->size < bytes)
                continue;
            if (it->size > bytes)
                ranges.insert(std::next(it), {it->start + bytes, it->size - bytes, true});
            it->size = bytes;
            it->free = false;
            return block.at(it->start);
        }
        return nullptr;
    }
    bool give_back(void *pointer) noexcept
    {
        const auto start = reinterpret_cast<std::uintptr_t>(pointer) - reinterpret_cast<std::uintptr_t>(block.base);
        if (start >= block.size)
            return false;
        for (auto it = ranges.begin(); it != ranges.end(); ++it)
        {
            if (it->start != start || it->free)
                continue;
            it->free = true;
            auto next = std::next(it);
            if (next != ranges.end() && next->free)
            {
                it->size += next->size;
                ranges.erase(next);
            }
            if (it != ranges.begin() && std::prev(it)->free)
            {
                std::prev(it)->size += it->size;
                ranges.erase(it);
            }
            return true;
        }
        return false;
    }
};

struct Color
{
    Block pixels;
    SceGxmColorSurface color{};
    void create()
    {
        check(pixels.create("sgp-color", pitch * height * 4, true), "color buffer");
        std::memset(pixels.base, 0, pixels.size);
        check(sceGxmColorSurfaceInit(&color, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                     SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                     width, height, pitch, pixels.base), "color surface");
    }
};

struct Frame : Color
{
    SceGxmSyncObject *sync{};
    Stream upload;
    std::atomic<bool> ready{true};
    ~Frame()
    {
        if (sync)
            sceGxmSyncObjectDestroy(sync);
    }
};

struct Flip
{
    Frame *frame;
    std::atomic<int> *error;
    unsigned vsync;
};

void display_callback(const void *payload)
{
    const auto flip = *static_cast<const Flip *>(payload);
    SceDisplayFrameBuf fb{};
    fb.size = sizeof(fb);
    fb.base = flip.frame->pixels.base;
    fb.pitch = pitch;
    fb.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
    fb.width = width;
    fb.height = height;
    // The new buffer's fragment sync has completed. Its vertex/index inputs
    // are free, even while the display is waiting to latch the color buffer.
    flip.frame->ready.store(true, std::memory_order_release);
    int status = sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
    if (status >= 0 && flip.vsync)
        status = sceDisplayWaitVblankStart();
    if (status < 0)
        flip.error->store(status, std::memory_order_release);
}

struct Runtime
{
    Runtime()
    {
        SceGxmInitializeParams params{};
        params.flags = SCE_GXM_INITIALIZE_FLAG_DEFAULT;
        params.displayQueueMaxPendingCount = frame_count - 1;
        params.displayQueueCallback = display_callback;
        params.displayQueueCallbackDataSize = sizeof(Flip);
        params.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
        check(sceGxmInitialize(&params), "initialize");
    }
    ~Runtime() { sceGxmTerminate(); }
};
} // namespace device_detail

struct Surface : device_detail::Color
{
    SceGxmTexture texture{};
    bool retired{};
};

namespace device_detail
{
struct Device
{
    Runtime runtime; // terminated last, after all mappings and sync objects
    alignas(8) std::array<unsigned char, SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE> host{};
    Block vdm, vertex, fragment, fragment_code;
    Block patch, patch_vertex, patch_fragment;
    Block depth;
    SceGxmDepthStencilSurface depth_surface{};
    SceGxmContext *ctx{};
    SceGxmRenderTarget *target{};
    SceGxmShaderPatcher *shaders{};
    std::array<Frame, frame_count> frames;
    unsigned front{frame_count - 1}, back{};
    std::atomic<int> display_error{};
    bool in_scene{}, displayed{}, pending_retirement{};
    std::list<Surface> surfaces;
    std::list<Pool> pools;
    std::mutex pool_mutex;

    void create()
    {
        check(vdm.create("sgp-vdm", MiB, false), "VDM ring");
        check(vertex.create("sgp-vertex", 8 * MiB, false), "vertex ring");
        check(fragment.create("sgp-frag", 2 * MiB, false), "fragment ring");
        check(fragment_code.create("sgp-usse", 256 * KiB, false, Mapping::fragment_code), "fragment code ring");
        SceGxmContextParams c{};
        c.hostMem = host.data();
        c.hostMemSize = host.size();
        c.vdmRingBufferMem = vdm.base;
        c.vdmRingBufferMemSize = vdm.size;
        c.vertexRingBufferMem = vertex.base;
        c.vertexRingBufferMemSize = vertex.size;
        c.fragmentRingBufferMem = fragment.base;
        c.fragmentRingBufferMemSize = fragment.size;
        c.fragmentUsseRingBufferMem = fragment_code.base;
        c.fragmentUsseRingBufferMemSize = fragment_code.size;
        c.fragmentUsseRingBufferOffset = fragment_code.offset;
        check(sceGxmCreateContext(&c, &ctx), "create context");

        SceGxmRenderTargetParams rt{};
        rt.width = width;
        rt.height = height;
        rt.scenesPerFrame = 2;
        rt.multisampleMode = SCE_GXM_MULTISAMPLE_NONE;
        rt.driverMemBlock = -1;
        check(sceGxmCreateRenderTarget(&rt, &target), "render target");
        for (auto &frame : frames)
        {
            frame.create();
            check(sceGxmSyncObjectCreate(&frame.sync), "display sync");
        }
        check(depth.create("sgp-depth", width * height * 4, true), "depth buffer");
        check(sceGxmDepthStencilSurfaceInit(&depth_surface, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
                                            SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, width, depth.base, nullptr),
              "depth surface");
        sceGxmDepthStencilSurfaceSetBackgroundDepth(&depth_surface, 1.0f);

        check(patch.create("sgp-patch", 256 * KiB, false), "patcher buffer");
        check(patch_vertex.create("sgp-patch-v", 128 * KiB, false, Mapping::vertex_code), "vertex programs");
        check(patch_fragment.create("sgp-patch-f", 256 * KiB, false, Mapping::fragment_code), "fragment programs");
        SceGxmShaderPatcherParams p{};
        p.hostAllocCallback = [](void *, SceSize size) { return std::malloc(size); };
        p.hostFreeCallback = [](void *, void *data) { std::free(data); };
        p.bufferMem = patch.base;
        p.bufferMemSize = patch.size;
        p.vertexUsseMem = patch_vertex.base;
        p.vertexUsseMemSize = patch_vertex.size;
        p.vertexUsseOffset = patch_vertex.offset;
        p.fragmentUsseMem = patch_fragment.base;
        p.fragmentUsseMemSize = patch_fragment.size;
        p.fragmentUsseOffset = patch_fragment.offset;
        check(sceGxmShaderPatcherCreate(&p, &shaders), "shader patcher");
    }

    ~Device()
    {
        if (in_scene)
            sceGxmEndScene(ctx, nullptr, nullptr);
        if (ctx)
            sceGxmFinish(ctx);
        if (displayed)
        {
            sceGxmDisplayQueueFinish();
            if (sceDisplaySetFrameBuf(nullptr, SCE_DISPLAY_SETBUF_NEXTFRAME) >= 0)
                sceDisplayWaitVblankStart();
        }
        if (shaders)
            sceGxmShaderPatcherDestroy(shaders);
        if (target)
            sceGxmDestroyRenderTarget(target);
        if (ctx)
            sceGxmDestroyContext(ctx);
    }
};

std::unique_ptr<Device> current;
Device &device()
{
    if (!current)
        throw std::logic_error("GXM device not initialized");
    return *current;
}
} // namespace device_detail

using namespace device_detail;

void init_device()
{
    if (current)
        throw std::logic_error("GXM device already initialized");
    auto next = std::make_unique<Device>();
    next->create();
    current = std::move(next);
}
void log_memory(unsigned scene)
{
    if (!current) return;
    auto &d = *current;
    std::lock_guard lock(d.pool_mutex);
    unsigned textures = 0, reserved = 0, streams = 0, surfaces = 0;
    for (const auto &pool : d.pools)
    {
        reserved += pool.block.size;
        for (const auto &r : pool.ranges)
            if (!r.free) textures += r.size;
    }
    for (const auto &frame : d.frames)
        for (const auto &b : frame.upload.blocks)
            streams += b.size;
    for (const auto &s : d.surfaces) surfaces += s.pixels.size;
    SceKernelFreeMemorySizeInfo mem{};
    mem.size = sizeof mem;
    if (sceKernelGetFreeMemorySize(&mem) < 0) mem.size_cdram = mem.size_user = -1;
    sgn_vita_log("vita-gxm: next=%u textures=%u pools=%u streams=%u surfaces=%u free_cdram=%d free_user=%d\n",
                     scene, textures, reserved, streams, surfaces, mem.size_cdram, mem.size_user);
}
void shutdown_device() noexcept { current.reset(); }
SceGxmContext *context() noexcept { return current ? current->ctx : nullptr; }
SceGxmShaderPatcher *patcher() noexcept { return current ? current->shaders : nullptr; }
unsigned display_pitch() noexcept { return pitch; }
const std::uint32_t *display_pixels() noexcept
{
    return current && current->displayed
        ? static_cast<const std::uint32_t *>(current->frames[current->front].pixels.base) : nullptr;
}

Surface *create_surface()
{
    auto &list = device().surfaces;
    auto &surface = list.emplace_back();
    try
    {
        surface.create();
        check(sceGxmTextureInitLinear(&surface.texture, surface.pixels.base, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8,
                                      width, height, 1), "surface texture");
        check(sceGxmTextureSetUAddrMode(&surface.texture, SCE_GXM_TEXTURE_ADDR_CLAMP), "surface clamp U");
        check(sceGxmTextureSetVAddrMode(&surface.texture, SCE_GXM_TEXTURE_ADDR_CLAMP), "surface clamp V");
        check(sceGxmTextureSetMinFilter(&surface.texture, SCE_GXM_TEXTURE_FILTER_POINT), "surface min filter");
        check(sceGxmTextureSetMagFilter(&surface.texture, SCE_GXM_TEXTURE_FILTER_POINT), "surface mag filter");
    }
    catch (...)
    {
        list.pop_back();
        throw;
    }
    return &surface;
}
void destroy_surface(Surface *surface) noexcept
{
    if (!surface || !current)
        return;
    surface->retired = true;
    current->pending_retirement = true;
    if (!current->in_scene)
        finish();
}
const SceGxmTexture *surface_texture(const Surface *surface)
{
    if (!surface || surface->retired)
        throw std::logic_error("GXM surface is not live");
    return &surface->texture;
}
void viewport(unsigned x, unsigned y, unsigned w, unsigned h)
{
    auto &d = device();
    if (!d.in_scene || !w || !h || x > width || y > height || w > width - x || h > height - y)
        throw std::invalid_argument("GXM viewport outside render target");
    const float half_x = 0.5f * w, half_y = 0.5f * h;
    sceGxmSetViewport(d.ctx, x + half_x, half_x, y + half_y, -half_y, 0.5f, 0.5f);
}
void begin_scene(Surface *surface)
{
    auto &d = device();
    if (d.in_scene || (surface && surface->retired))
        throw std::logic_error("invalid GXM scene begin");
    auto &frame = d.frames[d.back];
    const auto *color = surface ? &surface->color : &frame.color;
    check(sceGxmBeginScene(d.ctx, 0, d.target, nullptr, nullptr, surface ? nullptr : frame.sync, color,
                           &d.depth_surface), "begin scene");
    d.in_scene = true;
    sceGxmSetViewportEnable(d.ctx, SCE_GXM_VIEWPORT_ENABLED);
    sceGxmSetRegionClip(d.ctx, SCE_GXM_REGION_CLIP_NONE, 0, 0, width - 1, height - 1);
    viewport(0, 0, width, height);
}
void end_scene()
{
    auto &d = device();
    if (!d.in_scene)
        throw std::logic_error("GXM scene not started");
    check(sceGxmEndScene(d.ctx, nullptr, nullptr), "end scene");
    d.in_scene = false;
    if (d.pending_retirement)
        finish();
}
void present(bool vsync)
{
    auto &d = device();
    if (d.in_scene)
        throw std::logic_error("GXM present during scene");
    check(d.display_error.exchange(0, std::memory_order_acq_rel), "display callback");
    auto &frame = d.frames[d.back];
    const Flip flip{&frame, &d.display_error, unsigned(vsync)};
    const auto t0 = sceKernelGetProcessTimeWide();
    // The PSP-compatible group connection uses the system NetCheck UI.
    // Composite it on the actual backbuffer before submitting this flip.
    if (sgplink::dialog_active())
    {
        SceCommonDialogUpdateParam param{};
        param.renderTarget.depthSurfaceData = d.depth.base;
        param.renderTarget.colorSurfaceData = frame.pixels.base;
        param.renderTarget.surfaceType = SCE_GXM_COLOR_SURFACE_LINEAR;
        param.renderTarget.colorFormat = SCE_GXM_COLOR_FORMAT_A8B8G8R8;
        param.renderTarget.width = width;
        param.renderTarget.height = height;
        param.renderTarget.strideInPixels = pitch;
        param.displaySyncObject = frame.sync;
        sceCommonDialogUpdate(&param);
    }
    sceGxmPadHeartbeat(&frame.color, frame.sync);
    frame.ready.store(false, std::memory_order_release);
    const auto t1 = sceKernelGetProcessTimeWide();
    check(sceGxmDisplayQueueAddEntry(d.frames[d.front].sync, frame.sync, &flip), "queue display");
    const auto t2 = sceKernelGetProcessTimeWide();
    auto &timing = vita::render_statistics;
    timing.heartbeat_us.fetch_add(t1-t0,std::memory_order_relaxed);
    timing.queue_us.fetch_add(t2-t1,std::memory_order_relaxed);
    d.displayed = true;
    d.front = d.back;
    d.back = (d.back + 1) % frame_count;
    auto &next = d.frames[d.back];
    if (!next.ready.load(std::memory_order_acquire))
    {
        vita::RenderTimer wait(timing.retire_us);
        check(sceGxmDisplayQueueFinish(), "retire frame stream");
    }
    next.upload.rewind();
}
void finish()
{
    auto &d = device();
    // The main thread also drains the device after an aborted draw. Submit
    // any partial scene before the owner tears down textures and programs.
    if (d.in_scene)
    {
        check(sceGxmEndScene(d.ctx, nullptr, nullptr), "end unfinished scene");
        d.in_scene = false;
    }
    sceGxmFinish(d.ctx);
    if (d.pending_retirement)
    {
        d.surfaces.remove_if([](const Surface &surface) { return surface.retired; });
        d.pending_retirement = false;
    }
}
void *stream(std::size_t bytes, unsigned alignment)
{
    (void)rounded(bytes, alignment);
    auto &d = device();
    return d.frames[d.back].upload.take(bytes, alignment);
}
void *allocate(std::size_t bytes, bool prefer_vram)
{
    const unsigned size = rounded(bytes, 64);
    auto &d = device();
    std::lock_guard lock(d.pool_mutex);
    for (auto &pool : d.pools)
        if (pool.prefer_vram == prefer_vram)
            if (auto *result = pool.take(size))
                return result;
    auto &fresh = d.pools.emplace_back(size, prefer_vram);
    try
    {
        return fresh.take(size);
    }
    catch (...)
    {
        d.pools.pop_back();
        throw;
    }
}
void release(void *pointer) noexcept
{
    if (!pointer || !current)
        return;
    auto &d = *current;
    std::lock_guard lock(d.pool_mutex);
    for (auto it = d.pools.begin(); it != d.pools.end(); ++it)
        if (it->give_back(pointer))
        {
            if (it->ranges.size() == 1)
                d.pools.erase(it);
            return;
        }
}
} // namespace sgn::gxm

