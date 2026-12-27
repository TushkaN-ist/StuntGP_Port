#pragma once
// Backend-neutral serialization of one captured polygon submission
// ("SGNCAP01"). The file is the interchange contract for the parity players:
// a capture dumped by any runtime (GL today, D3D12 or the Vita build later)
// must render identically through both live backends. Only neutral types are
// used here; resource handles (GL names, D3D12 resources) are rebuilt by each
// player through its own upload path.
#include "sgn/polygon_gpu_types.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <vector>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include "sgn/format_require.hpp"

using sgn::format_check::require;

namespace sgn::capture_io
{
struct TextureEntry
{
    std::uint32_t token{};
    std::uint32_t width{}, height{};
    PolygonTextureFormat format{PolygonTextureFormat::b5g5r5a1};
    PolygonTextureProfile profile{};
    std::uint8_t scale{1};
    std::vector<std::uint16_t> words; // level 0 (A1R5G5B5 or B8G8R8A8 words)
};

struct RenderStateCommand
{
    std::uint32_t state{}, value{};
};
struct TextureCommand
{
    std::uint32_t stage{}, token{};
};
struct TextureStageStateCommand
{
    std::uint32_t stage{}, state{}, value{};
};
struct DrawCommand
{
    std::uint32_t type{}, fvf{}, flags{};
    bool indexed{};
    std::int32_t viewport_width{}, viewport_height{};
    std::vector<std::array<std::uint32_t, 10>> vertices;
    std::vector<std::uint16_t> indices;
};
struct Command
{
    std::uint8_t kind{}; // 0 render_state, 1 texture, 2 texture_stage_state, 3 draw
    RenderStateCommand render_state;
    TextureCommand texture;
    TextureStageStateCommand texture_stage_state;
    DrawCommand draw;
};

struct StateSnapshot
{
    // render/stage/texture optionals (the plan consumes exactly these)
    std::array<std::optional<std::uint32_t>, 256> render;
    std::array<std::array<std::optional<std::uint32_t>, 32>, 2> stage;
    std::array<std::optional<std::uint32_t>, 2> texture;
};

struct Frame
{
    std::uint64_t source_tick{}, resource_epoch{};
    std::vector<Command> commands;
    StateSnapshot initial;
    std::vector<TextureEntry> textures;
};

struct Submission
{
    std::uint64_t source_tick{};
    std::vector<Frame> frames;
};

void write_capture_file(const Submission &, const std::filesystem::path &);
Submission read_capture_file(const std::filesystem::path &);
} // namespace sgn::capture_io

namespace sgn::capture_io
{
namespace
{
void u8(std::ofstream &out, std::uint8_t v) { out.put(static_cast<char>(v)); }
void u32(std::ofstream &out, std::uint32_t v)
{
    for (int i = 0; i < 4; ++i)
        out.put(static_cast<char>((v >> (8 * i)) & 0xFF));
}
void u64(std::ofstream &out, std::uint64_t v)
{
    for (int i = 0; i < 8; ++i)
        out.put(static_cast<char>((v >> (8 * i)) & 0xFF));
}
void i32(std::ofstream &out, std::int32_t v) { u32(out, static_cast<std::uint32_t>(v)); }
void u16(std::ofstream &out, std::uint16_t v)
{
    out.put(static_cast<char>(v & 0xFF));
    out.put(static_cast<char>((v >> 8) & 0xFF));
}
std::uint8_t ru8(std::ifstream &in)
{
    int c = in.get();
    require(c >= 0, "capture file truncated (u8)");
    return static_cast<std::uint8_t>(c);
}
std::uint32_t ru32(std::ifstream &in)
{
    std::uint32_t v = 0;
    for (int i = 0; i < 4; ++i)
        v |= std::uint32_t(ru8(in)) << (8 * i);
    return v;
}
std::uint64_t ru64(std::ifstream &in)
{
    std::uint64_t v = 0;
    for (int i = 0; i < 8; ++i)
        v |= std::uint64_t(ru8(in)) << (8 * i);
    return v;
}
std::int32_t ri32(std::ifstream &in) { return static_cast<std::int32_t>(ru32(in)); }
std::uint16_t ru16(std::ifstream &in)
{
    std::uint16_t lo = ru8(in);
    return std::uint16_t(lo | (std::uint16_t(ru8(in)) << 8));
}

void write_optional_u32(std::ofstream &out, const std::optional<std::uint32_t> &v)
{
    u8(out, v.has_value() ? 1 : 0);
    if (v)
        u32(out, *v);
}
std::optional<std::uint32_t> read_optional_u32(std::ifstream &in)
{
    if (!ru8(in))
        return std::nullopt;
    return ru32(in);
}

void write_snapshot(std::ofstream &out, const StateSnapshot &s)
{
    for (const auto &v : s.render)
        write_optional_u32(out, v);
    for (const auto &stage : s.stage)
        for (const auto &v : stage)
            write_optional_u32(out, v);
    for (const auto &v : s.texture)
        write_optional_u32(out, v);
}
StateSnapshot read_snapshot(std::ifstream &in)
{
    StateSnapshot s;
    for (auto &v : s.render)
        v = read_optional_u32(in);
    for (auto &stage : s.stage)
        for (auto &v : stage)
            v = read_optional_u32(in);
    for (auto &v : s.texture)
        v = read_optional_u32(in);
    return s;
}

void write_texture(std::ofstream &out, const TextureEntry &e)
{
    u32(out, e.token);
    u32(out, e.width);
    u32(out, e.height);
    u32(out, static_cast<std::uint32_t>(e.format));
    u8(out, e.profile.high_precision ? 1 : 0);
    u8(out, e.profile.edge_fix ? 1 : 0);
    u8(out, e.profile.mipmaps ? 1 : 0);
    u8(out, e.profile.upscale);
    u8(out, e.scale);
    u64(out, e.words.size());
    for (auto word : e.words)
        u16(out, word);
}
TextureEntry read_texture(std::ifstream &in)
{
    TextureEntry e;
    e.token = ru32(in);
    e.width = ru32(in);
    e.height = ru32(in);
    e.format = static_cast<PolygonTextureFormat>(ru32(in));
    e.profile.high_precision = ru8(in) != 0;
    e.profile.edge_fix = ru8(in) != 0;
    e.profile.mipmaps = ru8(in) != 0;
    e.profile.upscale = ru8(in);
    e.scale = ru8(in);
    const auto count = ru64(in);
    e.words.resize(count);
    for (auto &word : e.words)
        e.words[&word - e.words.data()] = ru16(in);
    return e;
}

void write_command(std::ofstream &out, const Command &c)
{
    u8(out, c.kind);
    switch (c.kind)
    {
    case 0:
        u32(out, c.render_state.state);
        u32(out, c.render_state.value);
        break;
    case 1:
        u32(out, c.texture.stage);
        u32(out, c.texture.token);
        break;
    case 2:
        u32(out, c.texture_stage_state.stage);
        u32(out, c.texture_stage_state.state);
        u32(out, c.texture_stage_state.value);
        break;
    default:
        u32(out, c.draw.type);
        u32(out, c.draw.fvf);
        u32(out, c.draw.flags);
        u8(out, c.draw.indexed ? 1 : 0);
        i32(out, c.draw.viewport_width);
        i32(out, c.draw.viewport_height);
        u64(out, c.draw.vertices.size());
        for (const auto &v : c.draw.vertices)
            for (auto word : v)
                u32(out, word);
        u64(out, c.draw.indices.size());
        for (auto index : c.draw.indices)
            u16(out, index);
        break;
    }
}
Command read_command(std::ifstream &in)
{
    Command c;
    c.kind = ru8(in);
    switch (c.kind)
    {
    case 0:
        c.render_state.state = ru32(in);
        c.render_state.value = ru32(in);
        break;
    case 1:
        c.texture.stage = ru32(in);
        c.texture.token = ru32(in);
        break;
    case 2:
        c.texture_stage_state.stage = ru32(in);
        c.texture_stage_state.state = ru32(in);
        c.texture_stage_state.value = ru32(in);
        break;
    default:
        c.kind = 3;
        c.draw.type = ru32(in);
        c.draw.fvf = ru32(in);
        c.draw.flags = ru32(in);
        c.draw.indexed = ru8(in) != 0;
        c.draw.viewport_width = ri32(in);
        c.draw.viewport_height = ri32(in);
        const auto count = ru64(in);
        c.draw.vertices.resize(count);
        for (auto &v : c.draw.vertices)
            for (auto &word : v)
                word = ru32(in);
        const auto ic = ru64(in);
        c.draw.indices.resize(ic);
        for (auto &index : c.draw.indices)
            index = ru16(in);
        break;
    }
    return c;
}
} // namespace

inline void write_capture_file(const Submission &data, const std::filesystem::path &path)
{
    std::ofstream out(path, std::ios::binary);
    require(bool(out), "capture file open for write");
    out.write("SGNCAP01", 8);
    u32(out, 1); // version
    u64(out, data.source_tick);
    u32(out, static_cast<std::uint32_t>(data.frames.size()));
    for (const auto &frame : data.frames)
    {
        u64(out, frame.source_tick);
        u64(out, frame.resource_epoch);
        u64(out, frame.commands.size());
        for (const auto &command : frame.commands)
            write_command(out, command);
        write_snapshot(out, frame.initial);
        u32(out, static_cast<std::uint32_t>(frame.textures.size()));
        for (const auto &t : frame.textures)
            write_texture(out, t);
    }
}

inline Submission read_capture_file(const std::filesystem::path &path)
{
    std::ifstream in(path, std::ios::binary);
    require(bool(in), "capture file open for read");
    char magic[8] = {};
    in.read(magic, 8);
    require(in.gcount() == 8 && std::memcmp(magic, "SGNCAP01", 8) == 0, "capture file magic differs");
    require(ru32(in) == 1, "capture file version differs");
    Submission data;
    data.source_tick = ru64(in);
    const auto frames = ru32(in);
    data.frames.resize(frames);
    for (auto &frame : data.frames)
    {
        frame.source_tick = ru64(in);
        frame.resource_epoch = ru64(in);
        const auto commands = ru64(in);
        frame.commands.resize(commands);
        for (auto &command : frame.commands)
            command = read_command(in);
        frame.initial = read_snapshot(in);
        const auto textures = ru32(in);
        frame.textures.resize(textures);
        for (auto &t : frame.textures)
            t = read_texture(in);
    }
    return data;
}
} // namespace sgn::capture_io
