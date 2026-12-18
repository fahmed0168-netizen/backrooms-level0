#pragma once

// GLSL 3.30 core. Kept in code so a build can never lose its shaders when the
// exe is copied to another folder.

inline const char* kMeshVertexSrc = R"GLSL(
#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;

uniform mat4 uViewProj;
uniform mat4 uModel;
uniform vec2 uUVScale;

out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vUV;

void main() {
    vec4 world = uModel * vec4(aPos, 1.0);
    vWorldPos = world.xyz;
    vNormal = mat3(uModel) * aNormal;
    vUV = aUV * uUVScale;
    gl_Position = uViewProj * world;
}
)GLSL";

inline const char* kMeshFragmentSrc = R"GLSL(
#version 330 core
in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vUV;

uniform sampler2D uAlbedo;
uniform sampler2D uNormalMap;
uniform sampler2D uRoughness;
uniform float uUseNormalMap;
uniform vec3 uTint;
uniform float uEmissive;

uniform vec3 uCameraPos;
uniform vec3 uLightPos[8];
uniform vec3 uLightColor[8];
uniform float uLightRange[8];
uniform int uLightCount;

uniform vec3 uFlashPos;
uniform vec3 uFlashDir;
uniform vec2 uFlashCone;      // x = cos(inner), y = cos(outer)
uniform float uFlashIntensity;
uniform float uFlashRange;

uniform vec3 uFogColor;
uniform float uFogDensity;
uniform float uAmbient;
uniform float uExposure;
uniform vec2 uResolution;

out vec4 fragColor;

vec3 acesFilm(vec3 x) {
    const float a = 2.51, b = 0.03, c = 2.43, d = 0.59, e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

void main() {
    vec3 albedo = pow(texture(uAlbedo, vUV).rgb, vec3(2.2)) * uTint;
    vec3 N = normalize(vNormal);
    if (uUseNormalMap > 0.5) {
        vec3 dpdx = dFdx(vWorldPos);
        vec3 dpdy = dFdy(vWorldPos);
        vec2 duvx = dFdx(vUV);
        vec2 duvy = dFdy(vUV);
        vec3 T = normalize(dpdx * duvy.y - dpdy * duvx.y);
        vec3 B = normalize(cross(N, T));
        vec3 nTex = texture(uNormalMap, vUV).rgb * 2.0 - 1.0;
        N = normalize(mat3(T, B, N) * nTex);
    }
    vec3 V = normalize(uCameraPos - vWorldPos);
    float rough = clamp(texture(uRoughness, vUV).r, 0.05, 1.0);
    float shininess = mix(96.0, 6.0, rough);

    vec3 color = albedo * uAmbient;

    for (int i = 0; i < uLightCount; ++i) {
        vec3 toLight = uLightPos[i] - vWorldPos;
        float dist = length(toLight);
        vec3 L = toLight / max(dist, 0.0001);
        float atten = clamp(1.0 - dist / uLightRange[i], 0.0, 1.0);
        atten *= atten;
        if (atten <= 0.001) continue;
        float ndl = max(dot(N, L), 0.0);
        float wrapped = max((dot(N, L) + 0.25) / 1.25, 0.0);
        vec3 H = normalize(L + V);
        float spec = pow(max(dot(N, H), 0.0), shininess) * (1.0 - rough) * 0.6;
        color += uLightColor[i] * atten * (albedo * mix(ndl, wrapped, 0.65) + spec);
    }

    // Handheld flashlight: a real cone with a soft edge and inverse-square
    // falloff, so it lights the carpet ahead and not the walls behind you.
    if (uFlashIntensity > 0.001) {
        vec3 toL = uFlashPos - vWorldPos;
        float d = length(toL);
        vec3 L = toL / max(d, 0.0001);
        float spot = dot(-L, normalize(uFlashDir));
        float cone = smoothstep(uFlashCone.y, uFlashCone.x, spot);
        if (cone > 0.001 && d < uFlashRange) {
            float atten = 1.0 - d / uFlashRange;
            atten *= atten;
            float ndl = max(dot(N, L), 0.0);
            vec3 H2 = normalize(L + V);
            float spec = pow(max(dot(N, H2), 0.0), shininess) * (1.0 - rough) * 0.5;
            color += vec3(1.0, 0.97, 0.90) * uFlashIntensity * cone * atten *
                     (albedo * ndl + spec);
        }
    }

    color += albedo * uEmissive;

    // Cheap contact shading: vertical surfaces darken towards the floor and the
    // ceiling line, which reads as ambient occlusion at the room corners.
    if (abs(N.y) < 0.6) {
        float h = clamp(vWorldPos.y / 2.72, 0.0, 1.0);
        float floorAO = mix(0.58, 1.0, smoothstep(0.0, 0.30, h));
        float ceilAO = mix(0.86, 1.0, smoothstep(1.0, 0.80, h));
        color *= floorAO * ceilAO;
    }

    float dist = length(uCameraPos - vWorldPos);
    float fog = 1.0 - exp(-uFogDensity * uFogDensity * dist * dist);
    fog = clamp(fog, 0.0, 1.0);
    color = mix(color, uFogColor, fog);

    color = acesFilm(color * uExposure);
    color = pow(color, vec3(1.0 / 2.2));

    // One-LSB dither: kills banding in the fog gradients on 8-bit output.
    float dither = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453) - 0.5;
    color += dither / 255.0;

    // Subtle vignette keeps the eye in the corridor.
    vec2 ndc = gl_FragCoord.xy / uResolution * 2.0 - 1.0;
    float vig = 1.0 - 0.04 * dot(ndc, ndc) * 0.5;
    fragColor = vec4(color * vig, 1.0);
}
)GLSL";

inline const char* kUIVertexSrc = R"GLSL(
#version 330 core
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUV;
layout(location = 2) in vec4 aColor;
uniform vec2 uScreen;
out vec2 vUV;
out vec4 vColor;
void main() {
    vUV = aUV;
    vColor = aColor;
    // UI space has the origin at the top-left; clip space has it at the bottom.
    vec2 ndc = vec2((aPos.x / uScreen.x) * 2.0 - 1.0, 1.0 - (aPos.y / uScreen.y) * 2.0);
    gl_Position = vec4(ndc, 0.0, 1.0);
}
)GLSL";

inline const char* kUIFragmentSrc = R"GLSL(
#version 330 core
in vec2 vUV;
in vec4 vColor;
uniform sampler2D uTex;
uniform int uUseTexture;
out vec4 fragColor;
void main() {
    vec4 tex = (uUseTexture == 1) ? texture(uTex, vUV) : vec4(1.0);
    fragColor = tex * vColor;
    if (fragColor.a < 0.004) discard;
}
)GLSL";
