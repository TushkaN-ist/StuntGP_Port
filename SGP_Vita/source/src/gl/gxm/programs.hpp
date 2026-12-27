#pragma once
namespace sgn::vita { struct WorldState; }
namespace sgn::gl { struct FfpPlan; }
namespace sgn::gxm {
// Requires an initialized device. Lifetime extends through last GXM draw.
void init_programs();
void shutdown_programs() noexcept;
// Vertex layout xyzw (float4), diffuse and specular (U8N4 BGRA), uv01 (float4).
// shader: -2 = generic (specializes the exact two-map ADD state), -1 = simple
// modulation (unmodified UV0), 0..11 = race atlas variant as in 01.57.
// Configures vertex + fragment programs including blending and all uniforms.
void bind_polygon(const gl::FfpPlan &plan, int shader, const float *canvas, const vita::WorldState *world = nullptr);
enum class Quad { clear, copy, gamma, neutral, overlay };
// All use interleaved {x,y,u,v} float4, x,y NDC (up positive), u,v top-left UV.
// clear=color, z=-1, no blend. copy=image(s0). gamma=image(s0), ramp(s1 RGB rows, sample red).
// neutral=reverse subtract (1/255,1/255,1/255,0) from target; overlay=color * RGBA(s0) with src alpha blend.
// The first quad of every scene resets the cached GXM program bindings.
// Other than clear, depth is disabled by the caller. color is always a float[4].
void bind_quad(Quad kind, const float *color);
} // namespace sgn::gxm
