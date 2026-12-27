#pragma once

// GLSL ES 3 equivalents of the Vita's GXM programs. Inputs still use the
// native 40-byte submission vertex. The object-space path aliases the RHW,
// diffuse and specular words as a three-component normal.
namespace sgn::gxm::glsl {
inline constexpr char polygon_vertex[] = R"glsl(#version 300 es
precision highp float;
layout(location=0) in vec4 aPos;
layout(location=1) in vec4 aDiffuse;
layout(location=2) in vec4 aSpecular;
layout(location=3) in vec4 aUV;
layout(location=4) in vec3 aNormal;
uniform int uMode;
uniform vec4 uWorld[14];
out vec4 vDiffuse, vSpecular, vUV;
out float vW;

vec4 lightTerm(vec3 n, vec3 direction, vec3 rgb, vec3 halfway) {
    float incidence = -dot(n, direction);
    float h = incidence > 0.0 ? max(-dot(n, halfway), 0.0) : 0.0;
    return vec4(floor(max(incidence, 0.0)) * rgb, floor(h));
}
void main() {
    vec4 canvas = uWorld[0];
    float w;
    if (uMode == 0) {
        w = 1.0 / aPos.w;
        vec2 mapped = ((aPos.xy + canvas.zw + 0.5) / canvas.xy * 2.0 - 1.0) * vec2(1.0,-1.0);
        gl_Position = vec4(mapped * w, aPos.z * w, w);
    } else {
        vec4 point = vec4(aPos.xyz, 1.0);
        w = (dot(point, uWorld[3]) + 1.0) / 32.0;
        vec2 xy = vec2(dot(point, uWorld[1]),dot(point, uWorld[2]));
        gl_Position = vec4(xy * canvas.xy + canvas.zw * w, 1.0, w);
    }
    // Preserve screen-linear Gouraud colours alongside perspective UVs.
    if (uMode == 2) {
        vec4 sum = lightTerm(aNormal, uWorld[5].xyz, uWorld[6].xyz, uWorld[7].xyz)
                 + lightTerm(aNormal, uWorld[8].xyz, uWorld[9].xyz, uWorld[10].xyz)
                 + lightTerm(aNormal, uWorld[11].xyz, uWorld[12].xyz, uWorld[13].xyz);
        vec3 c = floor(clamp((sum.xyz + uWorld[4].xyz) / 256.0, 0.0, 255.0));
        float n = min(floor(sum.w * uWorld[4].w), 255.0) + 1.0;
        float spec = uWorld[4].w > 0.0 ? max(8.0, floor(n*n * (255.0/65536.0))) : 1.0;
        vDiffuse = vec4(c.zyx, spec) * (w / 255.0);
        vSpecular = vec4(spec, spec, spec, 0.0) * (w / 255.0);
    } else {
        vDiffuse = aDiffuse.bgra * w;
        vSpecular = aSpecular.bgra * w;
    }
    vW = w;
    vUV = aUV;
}
)glsl";

inline constexpr char polygon_fragment[] = R"glsl(#version 300 es
precision highp float;
precision highp sampler2D;
in vec4 vDiffuse, vSpecular, vUV;
in float vW;
uniform sampler2D uTex0, uTex1;
uniform vec4 uState[6];
out vec4 fragColor;

vec4 argument(float arg, vec4 diffuse, vec4 current, vec4 texel) {
    return arg < 0.5 ? diffuse : (arg < 1.5 ? current : texel);
}
vec4 operation(float op, vec4 a, vec4 b) {
    if (op < 2.5) return a;
    if (op < 3.5) return b;
    if (op < 4.5) return a * b;
    if (op < 5.5) return min(a * b * 2.0, 1.0);
    if (op < 6.5) return min(a * b * 4.0, 1.0);
    return min(a + b, 1.0);
}
vec4 stageOp(vec4 color, vec4 alpha, vec4 diffuse, vec4 current, vec4 texel) {
    vec4 rgb = operation(color.x, argument(color.y, diffuse, current, texel),
                                  argument(color.z, diffuse, current, texel));
    vec4 a = operation(alpha.x, argument(alpha.y, diffuse, current, texel),
                                argument(alpha.z, diffuse, current, texel));
    return min(vec4(rgb.rgb, a.a), 1.0);
}
bool compareAlpha(float a, float ref, float func) {
    if (func < 1.5) return false;
    if (func < 2.5) return a < ref - 0.5;
    if (func < 3.5) return abs(a - ref) < 0.5;
    if (func < 4.5) return a < ref + 0.5;
    if (func < 5.5) return a >= ref + 0.5;
    if (func < 6.5) return abs(a - ref) >= 0.5;
    if (func < 7.5) return a >= ref - 0.5;
    return true;
}
void main() {
    vec4 diffuse = vDiffuse / vW;
    vec4 state = uState[0], stages = uState[1];
    vec4 c;
    if (stages.z < -1.5) {
        vec4 t0 = texture(uTex0, uState[2].w < 0.5 ? vUV.xy : vUV.zw);
        vec4 t1 = texture(uTex1, uState[4].w < 0.5 ? vUV.xy : vUV.zw);
        vec4 first = stageOp(uState[2], uState[3], diffuse, diffuse, t0);
        vec4 second = stageOp(uState[4], uState[5], diffuse, first, t1);
        c = stages.x < 0.5 ? diffuse : (stages.y < 0.5 ? first : second);
    } else {
        vec2 uv = vUV.xy;
        if (stages.z >= 0.0) {
            // Packed tile words are constant per primitive. Recover integral
            // values before decoding the high bits after interpolation.
            vec2 encoded = round(abs(vUV.zw));
            vec2 extent = floor(encoded / 2048.0);
            vec2 origin = encoded - extent * 2048.0;
            vec2 offset = uv * extent;
            if (stages.z < 1.5) {
                vec2 edge = clamp(offset, vec2(0.5), extent - 0.5);
                offset = fract(uv) * extent;
                if (stages.z < 0.5) offset = mix(offset, edge, lessThan(vUV.zw,vec2(0.0)));
            }
            uv = (origin + offset) / vec2(2048.0,1024.0);
        }
        c = texture(uTex0, uv) * diffuse;
    }
    float alpha = clamp(c.a, 0.0, 1.0) * 255.0;
    if (stages.w > 0.5) {
        // A single screen-space gradient around the original integer test,
        // matching the native high-quality alpha-to-coverage path.
        float threshold = state.y + ((state.z == 4.0 || state.z == 5.0) ? 0.5 : -0.5);
        float d = state.z >= 5.0 ? alpha - threshold : threshold - alpha;
        c.a = clamp(0.5 + d / max(fwidth(alpha), 0.0625), 0.0, 1.0);
    } else if (state.x > 0.5 && !compareAlpha(alpha, state.y, state.z)) discard;
    fragColor = vec4(min(c.rgb + vSpecular.rgb * (state.w / vW), 1.0), c.a);
}
)glsl";

inline constexpr char quad_vertex[] = R"glsl(#version 300 es
layout(location=0) in vec4 aPos;
out vec2 vUV;
void main() {
    gl_Position = vec4(aPos.xy, -1.0, 1.0);
    vUV = aPos.zw;
}
)glsl";

inline constexpr char quad_fragment[] = R"glsl(#version 300 es
precision highp float;
precision highp sampler2D;
in vec2 vUV;
uniform sampler2D uTex0, uTex1;
uniform vec4 uColor;
uniform int uQuad;
out vec4 fragColor;
void main() {
    vec4 c = texture(uTex0, vUV);
    if (uQuad == 2) {
        fragColor = vec4(texture(uTex1, vec2(c.r, 1.0/6.0)).r,
                         texture(uTex1, vec2(c.g, 3.0/6.0)).r,
                         texture(uTex1, vec2(c.b, 5.0/6.0)).r, c.a);
    } else if (uQuad == 3) {
        fragColor = vec4(vec3(1.0/255.0), 0.0);
    } else if (uQuad == 4) {
        fragColor = uColor * c;
    } else {
        fragColor = c;
    }
}
)glsl";
}
