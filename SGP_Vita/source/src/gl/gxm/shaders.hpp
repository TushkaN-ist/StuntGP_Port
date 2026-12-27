#pragma once

namespace sgn::gxm::cg
{
// The two colours are unorm BGRA. Carry colour * w and w through
// perspective interpolation to recover the original screen-linear colour.
inline constexpr char polygon_vertex[] = R"cg(
#ifdef LIGHTING
// 42A320/42A570 directional light. The engine's vectors are already
// transformed to object space, with the original 255 and 765 factors.
float4 lightTerm(float3 n, float3 direction, float3 rgb, float3 halfway)
{
    float incidence = -dot(n, direction);
    float h = incidence > 0.0 ? max(-dot(n, halfway), 0.0) : 0.0;
    return float4(floor(max(incidence, 0.0)) * rgb, floor(h));
}
#endif
void main(
#ifdef LIGHTING
          float3 aPos : POSITION, float3 aNormal : NORMAL,
          uniform float4 uWorld[14],
#else
          float4 aPos : POSITION, float4 aDiffuse : COLOR0,
#ifndef DIFFUSE_ONLY
          float4 aSpecular : COLOR1,
#endif
#endif
#if !defined(WORLD)
          uniform float4 uCanvas,
#elif !defined(LIGHTING)
          uniform float4 uWorld[4],
#endif
          float4 aUV : TEXCOORD0,
          out float4 position : POSITION, out float4 vDiffuse : TEXCOORD0,
#ifndef DIFFUSE_ONLY
          out float4 vSpecular : TEXCOORD1,
#endif
          out float4 vUV : TEXCOORD2, out float vW : TEXCOORD3
#if defined(ATLAS) && !defined(DIRECT)
          , out float4 vRegion : TEXCOORD4
#endif
          )
{
#ifdef WORLD
    // 429A40 supplies 32/(eye.z+1) as *both* depth and RHW.
    // Stay in homogeneous space through rasterization, even for four views.
    // One GXM uniform upload: viewport, 3 transform rows, optional lights.
    float4 uCanvas = uWorld[0];
    float4 point = float4(aPos.xyz, 1.0);
    float w = (dot(point, uWorld[3]) + 1.0) * (1.0 / 32.0);
    float2 xy = float2(dot(point, uWorld[1]), dot(point, uWorld[2]));
    position = float4(xy * uCanvas.xy + uCanvas.zw * w, 1.0, w);
#else
    float w = 1.0 / aPos.w;
    float2 mapped = ((aPos.xy + uCanvas.zw + 0.5) / uCanvas.xy * 2.0 - 1.0) * float2(1.0, -1.0) * w;
    position = float4(mapped, aPos.z * w, w);
#endif
#ifdef LIGHTING
    float4 sum = lightTerm(aNormal, uWorld[5].xyz, uWorld[6].xyz, uWorld[7].xyz)
               + lightTerm(aNormal, uWorld[8].xyz, uWorld[9].xyz, uWorld[10].xyz)
               + lightTerm(aNormal, uWorld[11].xyz, uWorld[12].xyz, uWorld[13].xyz);
    float3 c = floor(clamp((sum.xyz + uWorld[4].xyz) * (1.0 / 256.0), 0.0, 255.0));
    // Raster table 4223BD at integer index k uses (k+1)^2 * 255 / 65536.
    float n = min(floor(sum.w * uWorld[4].w), 255.0) + 1.0;
    float spec = uWorld[4].w > 0.0 ? max(8.0, floor(n*n * (255.0/65536.0))) : 1.0;
    vDiffuse = float4(c.zyx, spec) * (w / 255.0);
#ifndef DIFFUSE_ONLY
    vSpecular = float4(spec, spec, spec, 0.0) * (w / 255.0);
#endif
#else
    vDiffuse = aDiffuse.bgra * w;
#ifndef DIFFUSE_ONLY
    vSpecular = aSpecular.bgra * w;
#endif
#endif
    vW = w;
    vUV = aUV;
#ifdef ATLAS
    float2 encoded = abs(aUV.zw);
    float2 extent = floor(encoded * (1.0 / 2048.0));
    float2 origin = encoded - extent * 2048.0;
#ifdef DIRECT
    vUV.xy = (origin + extent * aUV.xy) * float2(1.0 / 2048.0, 1.0 / 1024.0);
#elif defined(REPEAT)
    vRegion = float4(origin, extent) * float4(1.0 / 2048.0, 1.0 / 1024.0, 1.0 / 2048.0, 1.0 / 1024.0);
#else
    vRegion = float4(origin, extent * sign(aUV.zw));
#endif
#endif
}
)cg";

inline constexpr char polygon_fragment[] = R"cg(
float4 argument(float arg, float4 diffuse, float4 current, float4 texel)
{
    return arg < 0.5 ? diffuse : (arg < 1.5 ? current : texel);
}
float4 operation(float op, float4 a, float4 b)
{
    if (op < 2.5) return a;
    if (op < 3.5) return b;
    if (op < 4.5) return a * b;
    if (op < 5.5) return min(a * b * 2.0, 1.0);
    if (op < 6.5) return min(a * b * 4.0, 1.0);
    return min(a + b, 1.0);
}
float4 stage_op(float4 c, float4 a, float4 diffuse, float4 current, float4 texel)
{
    float3 rgb = operation(c.x, argument(c.y, diffuse, current, texel), argument(c.z, diffuse, current, texel)).rgb;
    float al = operation(a.x, argument(a.y, diffuse, current, texel), argument(a.z, diffuse, current, texel)).a;
    return float4(min(rgb, 1.0), min(al, 1.0));
}
bool compare_alpha(float ab, float threshold, float func)
{
    if (func < 1.5) return false;
    if (func < 2.5) return ab < threshold - 0.5;
    if (func < 3.5) return abs(ab - threshold) < 0.5;
    if (func < 4.5) return ab < threshold + 0.5;
    if (func < 5.5) return ab >= threshold + 0.5;
    if (func < 6.5) return abs(ab - threshold) >= 0.5;
    if (func < 7.5) return ab >= threshold - 0.5;
    return true;
}
float4 main(float4 vDiffuse : TEXCOORD0, float4 vSpecular : TEXCOORD1,
            float4 vUV : TEXCOORD2, float vW : TEXCOORD3,
            uniform sampler2D uTex0 : TEXUNIT0, uniform sampler2D uTex1 : TEXUNIT1,
            uniform float4 uState, uniform float4 uStages, uniform float4 uColor0,
            uniform float4 uAlpha0, uniform float4 uColor1, uniform float4 uAlpha1) : COLOR
{
    float4 diffuse = vDiffuse / vW;
    float4 specular = vSpecular / vW;
    // Both samples must be computed outside branches to retain derivatives.
    float4 tex0 = tex2D(uTex0, uColor0.w < 0.5 ? vUV.xy : vUV.zw);
    float4 tex1 = tex2D(uTex1, uColor1.w < 0.5 ? vUV.xy : vUV.zw);
    float4 first = stage_op(uColor0, uAlpha0, diffuse, diffuse, tex0);
    float4 second = stage_op(uColor1, uAlpha1, diffuse, first, tex1);
    float4 c = uStages.x < 0.5 ? diffuse : (uStages.y < 0.5 ? first : second);
    if (uState.x > 0.5 && !compare_alpha(saturate(c.a) * 255.0, uState.y, uState.z)) discard;
    float3 shaded = min(c.rgb + (uState.w > 0.5 ? specular.rgb : float3(0.0, 0.0, 0.0)), 1.0);
    return float4(shaded, c.a);
}
)cg";

// The source's second stage adds the reflection sampled at UV1. Clamp once
// per stage, carry the first alpha through, then apply specular as above.
inline constexpr char dual_fragment[] = R"cg(
float4 main(float4 vDiffuse : TEXCOORD0, float4 vSpecular : TEXCOORD1,
            float4 vUV : TEXCOORD2, float vW : TEXCOORD3,
            uniform sampler2D uTex0 : TEXUNIT0, uniform sampler2D uTex1 : TEXUNIT1,
            uniform float4 uState) : COLOR
{
    float4 diffuse = vDiffuse / vW;
    float4 specular = vSpecular / vW;
    float4 first = min(tex2D(uTex0, vUV.xy) * diffuse, 1.0);
    float3 second = min(tex2D(uTex1, vUV.zw).rgb + first.rgb, 1.0);
#ifndef OPAQUE
    if (!(saturate(first.a) * 255.0 >= uState.y - 0.5)) discard;
#endif
    float3 lit = min(second + (uState.w > 0.5 ? specular.rgb : float3(0.0, 0.0, 0.0)), 1.0);
    return float4(lit, first.a);
}
)cg";

inline constexpr char race_fragment[] = R"cg(
float4 main(float4 vDiffuse : TEXCOORD0,
#ifndef DIFFUSE_ONLY
            float4 vSpecular : TEXCOORD1,
#endif
            float4 vUV : TEXCOORD2, float vW : TEXCOORD3,
#if defined(ATLAS) && !defined(DIRECT)
            float4 vRegion : TEXCOORD4,
#endif
#if !defined(OPAQUE) || !defined(DIFFUSE_ONLY)
            uniform float4 uRace,
#endif
            uniform sampler2D uTex0 : TEXUNIT0) : COLOR
{
    float4 lighting = vDiffuse / vW;
#if defined(REPEAT)
    float4 c = tex2D(uTex0, vRegion.xy + frac(vUV.xy) * vRegion.zw) * lighting;
#elif defined(ATLAS) && !defined(DIRECT)
    float2 extent = abs(vRegion.zw);
    float2 tiled = frac(vUV.xy) * extent;
    float2 edge = clamp(vUV.xy * extent, float2(0.5, 0.5), extent - 0.5);
    float2 uv = float2(vRegion.z < 0.0 ? edge.x : tiled.x, vRegion.w < 0.0 ? edge.y : tiled.y);
    float4 c = tex2D(uTex0, (vRegion.xy + uv) * float2(1.0 / 2048.0, 1.0 / 1024.0)) * lighting;
#else
    float4 c = tex2D(uTex0, vUV.xy) * lighting;
#endif
#ifndef OPAQUE
    if (c.a < uRace.x) discard;
#endif
#ifdef DIFFUSE_ONLY
    return float4(min(c.rgb, 1.0), c.a);
#else
    return float4(min(c.rgb + vSpecular.rgb * (uRace.y / vW), 1.0), c.a);
#endif
}
)cg";

// z = -1 maps through the device viewport to the original clear depth of 0.
inline constexpr char quad_vertex[] = R"cg(
void main(float4 aPos : POSITION, out float4 position : POSITION, out float2 vUV : TEXCOORD0)
{
    position = float4(aPos.xy, -1.0, 1.0);
    vUV = aPos.zw;
}
)cg";
inline constexpr const char *quad_fragments[] = {
    R"cg(float4 main(uniform float4 uColor) : COLOR { return uColor; })cg",
    R"cg(float4 main(float2 vUV : TEXCOORD0, uniform sampler2D uTex0 : TEXUNIT0) : COLOR
         {
             return tex2D(uTex0, vUV);
         })cg",
    R"cg(float4 main(float2 vUV : TEXCOORD0, uniform sampler2D uTex0 : TEXUNIT0,
                     uniform sampler2D uTex1 : TEXUNIT1) : COLOR
         {
             float4 c = tex2D(uTex0, vUV);
             return float4(tex2D(uTex1, float2(c.r, 1.0 / 6.0)).r,
                           tex2D(uTex1, float2(c.g, 3.0 / 6.0)).r,
                           tex2D(uTex1, float2(c.b, 5.0 / 6.0)).r, c.a);
         })cg",
    R"cg(float4 main() : COLOR { return float4(1.0 / 255.0, 1.0 / 255.0, 1.0 / 255.0, 0.0); })cg",
    R"cg(float4 main(float2 vUV : TEXCOORD0, uniform sampler2D uTex0 : TEXUNIT0,
                     uniform float4 uColor) : COLOR
         {
             return uColor * tex2D(uTex0, vUV);
         })cg"
};
} // namespace sgn::gxm::cg
