#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace sgn::retail { class RaceSession; }
namespace sgpgu {
using Session = sgn::retail::RaceSession;
struct Vertex {
    float u{},v{};                  // normalized, repeat at 1
    std::uint32_t color{0xffffffff}; // ABGR
    float x{},y{},z{};
};
enum class Blend : std::uint8_t { opaque, alpha, add, alpha_add, multiply };
struct Batch {
    std::string texture;            // canonical asset key, "" for untextured
    unsigned first{},count{};       // triangle-list vertex range
    bool alpha_test{},blend{};
    int texture_id{-1};             // resolved once by renderer
    Blend mode{Blend::opaque};
    float cx{},cy{},cz{},radius{}; // static track submesh, for coarse clipping
};
struct alignas(16) Matrix {
    float m[16]{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}; // column major
};
struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<Batch> batches;
    Matrix model;                   // local to original game world
    int car{-1};                    // -1 static track, 0..5 car slot
    float cx{},cy{},cz{},radius{};  // local bounds, computed by renderer
    bool visible{true};
    bool clip{};
    bool recovering{};
    // Opaque car polygons in batch order. Corner count and PMD two-sided bit.
    std::vector<std::uint8_t> recovery_faces;
};
using Meshes = std::vector<Mesh>;
void load_track(Session&, Meshes&);
void load_cars(Session&, Meshes&);
void update_cars(Session&, Meshes&); // transforms, visibility and brake alpha in place
struct Texture {
    unsigned width{},height{};     // power of two
    int format{};                  // GU_PSM_*
    std::vector<std::uint8_t> pixels;
    bool swizzled{},alpha_test{},blend{};
    unsigned offset{};              // use pixels.data()+offset, aligned to 16 B for the GE
    unsigned repeats{1};            // panorama periods per full turn
};
bool load_texture(Session&,const std::string& key,Texture& out);
bool load_sky(Session&,Texture& out); // PMD horizon resampled to 512 x 128
} // namespace sgpgu
