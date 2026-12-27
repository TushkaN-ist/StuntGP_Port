#pragma once

#include <psp2/gxm.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/shacccg.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

extern "C" void sgn_vita_log(const char *fmt, ...);
extern "C" void sgn_vita_commit_scene_log();

namespace sgn::gxm::cg
{
[[noreturn]] inline void fail(const char *operation, int code)
{
    sgn_vita_log("gxm-cg: %s failed (%08x)\n", operation, unsigned(code));
    sgn_vita_commit_scene_log();
    throw std::runtime_error(operation);
}
inline void check(int result, const char *operation)
{
    if (result < 0)
        fail(operation, result);
}

// Each program stays alive, aligned and at a stable address until unregister.
struct Binary
{
    static constexpr unsigned max_bytes = 128 * 1024;
    std::vector<std::uint64_t> words;
    std::uint32_t bytes{};

    const SceGxmProgram *program() const
    {
        return reinterpret_cast<const SceGxmProgram *>(words.data());
    }
    bool resize(std::uint32_t size)
    {
        if (size < 64 || size > max_bytes)
            return false;
        bytes = size;
        words.resize((size + 7) / 8);
        return true;
    }
    bool valid(SceShaccCgTargetProfile profile) const
    {
        auto *p = program();
        return sceGxmProgramCheck(p) == 0 && sceGxmProgramGetSize(p) <= bytes &&
               sceGxmProgramGetType(p) == (profile == SCE_SHACCCG_PROFILE_VP ? SCE_GXM_VERTEX_PROGRAM
                                                                            : SCE_GXM_FRAGMENT_PROGRAM);
    }
};

struct Compiler
{
    SceUID module{-1};

    Compiler()
    {
        module = sceKernelLoadStartModule("ur0:/data/libshacccg.suprx", 0, nullptr, 0, nullptr, nullptr);
        if (module < 0)
            module = sceKernelLoadStartModule("ur0:/data/external/libshacccg.suprx", 0, nullptr, 0, nullptr, nullptr);
        check(module, "load libshacccg.suprx");
    }
    ~Compiler()
    {
        sceShaccCgReleaseCompiler();
        sceKernelStopUnloadModule(module, 0, nullptr, 0, nullptr, nullptr);
    }

    // Compilation is synchronous, exclusively on the GXM owner during init.
    static inline SceShaccCgSourceFile input{};
    static SceShaccCgSourceFile *open(const char *, const SceShaccCgSourceLocation *,
                                      const SceShaccCgCompileOptions *, const char **)
    {
        return &input;
    }

    void compile(Binary &dest, SceShaccCgTargetProfile profile, unsigned index, const std::string &text)
    {
        const char *kind = profile == SCE_SHACCCG_PROFILE_VP ? "vp" : "fp";
        char name[32];
        std::snprintf(name, sizeof name, "%s%u.cg", kind, index);
        input = {name, text.c_str(), static_cast<unsigned>(text.size())};
        SceShaccCgCallbackList callbacks{};
        sceShaccCgInitializeCallbackList(&callbacks, SCE_SHACCCG_TRIVIAL);
        callbacks.openFile = open;
        SceShaccCgCompileOptions options{};
        check(sceShaccCgInitializeCompileOptions(&options), "initialize Cg options");
        options.mainSourceFile = name;
        options.entryFunctionName = "main";
        options.targetProfile = profile;
        options.locale = SCE_SHACCCG_ENGLISH;
        options.useFx = 1;
        options.optimizationLevel = 2;
        options.useFastmath = options.useFastprecision = options.useFastint = 0;
        using Output = std::unique_ptr<const SceShaccCgCompileOutput, decltype(&sceShaccCgDestroyCompileOutput)>;
        Output out(sceShaccCgCompileProgram(&options, &callbacks, 0), sceShaccCgDestroyCompileOutput);
        if (!out)
            fail(name, -1);
        bool errors = false;
        for (int i = 0; i < out->diagnosticCount; ++i)
        {
            const auto &d = out->diagnostics[i];
            errors |= d.level == SCE_SHACCCG_DIAGNOSTIC_LEVEL_ERROR;
            sgn_vita_log("gxm-cg: %s:%u C%u %s\n", name, d.location ? d.location->lineNumber : 0u,
                             d.code, d.message ? d.message : "");
        }
        if (errors || !out->programData || !dest.resize(out->programSize))
            fail(name, -2);
        std::memcpy(dest.words.data(), out->programData, dest.bytes);
        if (!dest.valid(profile))
            fail(name, -3);
    }
};

// Cache the unpatched GXP only. Its source hash includes the variant defines.
// Changing compiler options or the disk layout requires a version bump.
inline constexpr char cache_path[] = "ux0:/data/StuntGP/sgn-gxm.bin";
struct CacheHeader
{
    std::uint32_t magic, version, count;
};
struct CacheEntry
{
    std::uint32_t source, size, checksum;
};
inline std::uint32_t checksum(const void *data, std::size_t count)
{
    auto *p = static_cast<const std::uint8_t *>(data);
    std::uint32_t h = 2166136261u;
    for (std::size_t i = 0; i < count; ++i)
        h = (h ^ p[i]) * 16777619u;
    return h;
}

struct Source
{
    std::string text;
    Binary *binary;
    SceShaccCgTargetProfile profile;
    unsigned index;
};

template <std::size_t N>
bool read_cache(const Source (&sources)[N])
{
    const std::unique_ptr<std::FILE, decltype(&std::fclose)> f(std::fopen(cache_path, "rb"), std::fclose);
    CacheHeader h{};
    if (!f || std::fread(&h, sizeof h, 1, f.get()) != 1 || h.magic != 0x4d584753 || h.version != 1 || h.count != N)
        return false;
    for (auto &src : sources)
    {
        CacheEntry e{};
        auto &bin = *src.binary;
        if (std::fread(&e, sizeof e, 1, f.get()) != 1 || e.source != checksum(src.text.data(), src.text.size()) ||
            !bin.resize(e.size) || std::fread(bin.words.data(), e.size, 1, f.get()) != 1 ||
            checksum(bin.words.data(), e.size) != e.checksum || !bin.valid(src.profile))
            return false;
    }
    return std::fgetc(f.get()) == EOF && std::feof(f.get());
}

template <std::size_t N>
void load(const Source (&sources)[N])
{
    if (read_cache(sources))
    {
        sgn_vita_log("gxm-cg: loaded %u programs from cache\n", unsigned(N));
        return;
    }
    {
        sgn_vita_log("gxm-cg: compiling %u programs\n", unsigned(N));
        sgn_vita_commit_scene_log();
        Compiler compiler;
        check(sceShaccCgSetDefaultAllocator([](unsigned n) { return std::malloc(n); }, std::free), "Cg allocator");
        for (auto &src : sources)
            compiler.compile(*src.binary, src.profile, src.index, src.text);
    }
    auto *f = std::fopen(cache_path, "wb");
    if (!f)
        return;
    const CacheHeader h{0x4d584753, 1, N};
    bool ok = std::fwrite(&h, sizeof h, 1, f) == 1;
    for (auto &src : sources)
    {
        auto &bin = *src.binary;
        const CacheEntry e{checksum(src.text.data(), src.text.size()), bin.bytes, checksum(bin.words.data(), bin.bytes)};
        ok = ok && std::fwrite(&e, sizeof e, 1, f) == 1 && std::fwrite(bin.words.data(), bin.bytes, 1, f) == 1;
    }
    if (std::fclose(f) != 0 || !ok)
        sgn_vita_log("gxm-cg: cache write failed\n");
}
} // namespace sgn::gxm::cg
