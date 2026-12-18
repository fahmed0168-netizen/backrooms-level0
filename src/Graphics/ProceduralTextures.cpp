#include "ProceduralTextures.h"
#include "../Core/Log.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace {

inline uint32_t hashU(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

inline float hash2f(int x, int y, int seed) {
    uint32_t h = hashU((uint32_t)(x * 374761393) + (uint32_t)(y * 668265263) + (uint32_t)seed * 2246822519u);
    return (float)(h & 0xffffff) / (float)0xffffff;
}

inline float smoothf(float t) { return t * t * (3.0f - 2.0f * t); }

// Tileable value noise: the lattice wraps every `period` cells.
float valueNoise(float x, float y, int period, int seed) {
    int xi = (int)std::floor(x), yi = (int)std::floor(y);
    float fx = x - xi, fy = y - yi;
    int x0 = ((xi % period) + period) % period;
    int y0 = ((yi % period) + period) % period;
    int x1 = (x0 + 1) % period;
    int y1 = (y0 + 1) % period;
    float v00 = hash2f(x0, y0, seed), v10 = hash2f(x1, y0, seed);
    float v01 = hash2f(x0, y1, seed), v11 = hash2f(x1, y1, seed);
    float sx = smoothf(fx), sy = smoothf(fy);
    return (v00 * (1 - sx) + v10 * sx) * (1 - sy) + (v01 * (1 - sx) + v11 * sx) * sy;
}

float fbm(float u, float v, int basePeriod, int octaves, int seed) {
    float sum = 0.0f, amp = 0.5f, norm = 0.0f;
    int period = basePeriod;
    float x = u * period, y = v * period;
    for (int o = 0; o < octaves; o++) {
        sum += amp * valueNoise(x, y, period, seed + o * 131);
        norm += amp;
        amp *= 0.5f;
        period *= 2;
        x *= 2.0f; y *= 2.0f;
    }
    return sum / std::max(norm, 1e-5f);
}

inline float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
inline float smoothstepf(float a, float b, float x) {
    float t = clamp01((x - a) / (b - a));
    return t * t * (3.0f - 2.0f * t);
}
inline uint8_t to8(float v) { return (uint8_t)(clamp01(v) * 255.0f + 0.5f); }

struct Surface {
    Image albedo;
    Image height;
    Image rough;
};

void allocSurface(Surface& s, int size) {
    s.albedo.width = s.height.width = s.rough.width = size;
    s.albedo.height = s.height.height = s.rough.height = size;
    s.albedo.pixels.assign((size_t)size * size * 4, 255);
    s.height.pixels.assign((size_t)size * size * 4, 255);
    s.rough.pixels.assign((size_t)size * size * 4, 255);
}

inline void putPixel(Image& img, int x, int y, float r, float g, float b) {
    size_t i = ((size_t)y * img.width + x) * 4;
    img.pixels[i + 0] = to8(r);
    img.pixels[i + 1] = to8(g);
    img.pixels[i + 2] = to8(b);
    img.pixels[i + 3] = 255;
}

// ---------------------------------------------------------------- wallpaper
// One tile covers 2.4 m x 2.4 m of wall with a seam every 0.6 m. The palette is
// a pale aged mustard; all variation stays inside a few percent so the wall
// reads as paper, not camouflage.
Surface makeWallpaper(int S, int seed, float hueShift) {
    Surface s;
    allocSurface(s, S);
    const int seamCount = 4;
    for (int y = 0; y < S; y++) {
        float v = (float)y / S;
        for (int x = 0; x < S; x++) {
            float u = (float)x / S;

            int roll = (int)std::floor(u * seamCount);
            float rollTone = (hash2f(roll, 7, seed) - 0.5f) * 0.035f;

            // Paper fibre, an embossed vertical stripe and very slow mottling.
            float fibre = fbm(u * 90.0f, v * 90.0f, 360, 2, seed + 23);
            float stripe = 0.5f + 0.5f * std::sin(u * 3.14159265f * 2.0f * 33.0f);
            float mottle = fbm(u * 2.0f, v * 2.0f, 8, 4, seed + 11);

            float shade = 1.0f + rollTone + (mottle - 0.5f) * 0.045f +
                          (fibre - 0.5f) * 0.075f + (stripe - 0.5f) * 0.018f;

            // Canonical Level 0 yellow: one mono-yellow, leaning green, and the
            // same tone everywhere. Not beige, not cream.
            float r = (0.792f + hueShift) * shade;
            float g = (0.762f) * shade;
            float b = (0.395f) * shade;

            // Grime creeping up from the carpet, plus a little at the top.
            float damp = smoothstepf(0.16f, 0.0f, v) * (0.45f + 0.35f * fbm(u * 3.0f, v * 3.0f, 12, 3, seed + 31));
            float ceilingGrime = smoothstepf(0.93f, 1.0f, v) * 0.35f;
            float grime = clamp01(damp + ceilingGrime);
            r *= (1.0f - 0.16f * grime);
            g *= (1.0f - 0.18f * grime);
            b *= (1.0f - 0.22f * grime);

            // Sparse water marks: small, low contrast, slightly brown.
            float stainField = fbm(u * 3.4f + 3.1f, v * 3.4f + 7.7f, 11, 4, seed + 41);
            float stain = smoothstepf(0.70f, 0.80f, stainField) * 0.5f;
            r = r * (1.0f - 0.10f * stain) + 0.30f * stain * 0.25f;
            g = g * (1.0f - 0.12f * stain) + 0.24f * stain * 0.25f;
            b = b * (1.0f - 0.16f * stain) + 0.14f * stain * 0.25f;

            // Seam: a hairline groove with a soft shadow on one side.
            float seamPhase = u * seamCount;
            float dSeam = std::fabs(seamPhase - std::round(seamPhase)) / seamCount;
            float seamLine = 1.0f - smoothstepf(0.0f, 0.0016f, dSeam);
            float seamShadow = (1.0f - smoothstepf(0.0f, 0.0055f, dSeam)) * 0.5f;
            float seamDark = 0.10f * seamLine + 0.035f * seamShadow;
            r *= (1.0f - seamDark);
            g *= (1.0f - seamDark * 1.05f);
            b *= (1.0f - seamDark * 1.15f);

            putPixel(s.albedo, x, y, r, g, b);
            float h = 0.55f + 0.10f * (fibre - 0.5f) + 0.04f * (mottle - 0.5f) - 0.35f * seamLine +
                      0.01f * (stripe - 0.5f);
            putPixel(s.height, x, y, h, h, h);
            float rough = 0.87f + 0.05f * (fibre - 0.5f) - 0.04f * stain + 0.04f * grime;
            putPixel(s.rough, x, y, rough, rough, rough);
        }
    }
    return s;
}

// ------------------------------------------------------------------- carpet
Surface makeCarpet(int S, int seed) {
    Surface s;
    allocSurface(s, S);
    for (int y = 0; y < S; y++) {
        float v = (float)y / S;
        for (int x = 0; x < S; x++) {
            float u = (float)x / S;
            // Pile: fine noise stretched across the weave, plus clumping.
            float pile = fbm(u * 55.0f, v * 30.0f, 220, 3, seed + 3);
            float clump = fbm(u * 8.0f, v * 8.0f, 32, 3, seed + 9);
            float wear = fbm(u * 1.6f, v * 1.6f, 6, 4, seed + 17);
            float stainField = fbm(u * 2.6f + 11.0f, v * 2.6f + 5.0f, 9, 4, seed + 29);
            float stain = smoothstepf(0.74f, 0.86f, stainField) * 0.6f;

            float shade = 0.93f + 0.14f * (pile - 0.5f) + 0.10f * (clump - 0.5f) + 0.09f * (wear - 0.5f);
            // Damp, blotchy, worn: mustard carpet, not brown.
            float r = 0.455f * shade, g = 0.418f * shade, b = 0.205f * shade;

            r *= (1.0f - 0.22f * stain);
            g *= (1.0f - 0.21f * stain);
            b *= (1.0f - 0.18f * stain);

            // Worn traffic paths lose a little colour and pick up dust.
            float worn = smoothstepf(0.62f, 0.88f, wear);
            r += 0.035f * worn; g += 0.030f * worn; b += 0.018f * worn;

            putPixel(s.albedo, x, y, r, g, b);
            float h = 0.5f + 0.35f * (pile - 0.5f) + 0.12f * (clump - 0.5f);
            putPixel(s.height, x, y, h, h, h);
            float rough = 0.96f - 0.03f * stain;
            putPixel(s.rough, x, y, rough, rough, rough);
        }
    }
    return s;
}

// ------------------------------------------------------------ ceiling panels
// One tile is a single 0.6 m panel: fine stipple, slight yellowing, a recessed
// border and the occasional water ring.
Surface makeCeiling(int S, int seed) {
    Surface s;
    allocSurface(s, S);
    for (int y = 0; y < S; y++) {
        float v = (float)y / S;
        for (int x = 0; x < S; x++) {
            float u = (float)x / S;
            float border = std::min(std::min(u, 1.0f - u), std::min(v, 1.0f - v));
            float groove = 1.0f - smoothstepf(0.004f, 0.013f, border);
            float edgeGrime = 1.0f - smoothstepf(0.0f, 0.07f, border);

            float stipple = fbm(u * 140.0f, v * 140.0f, 560, 2, seed + 5);
            float discolour = fbm(u * 2.5f, v * 2.5f, 10, 4, seed + 13);
            float ringField = fbm(u * 2.0f + 4.0f, v * 2.0f + 9.0f, 8, 4, seed + 19);
            float ring = smoothstepf(0.72f, 0.76f, ringField) * (1.0f - smoothstepf(0.77f, 0.84f, ringField));
            float stainCore = smoothstepf(0.78f, 0.86f, ringField) * 0.5f;

            float shade = 0.97f + 0.05f * (stipple - 0.5f) + 0.07f * (discolour - 0.5f);
            // The tiles pick up the yellow of the room around them.
            float r = 0.742f * shade, g = 0.722f * shade, b = 0.548f * shade;
            r = r * (1.0f - 0.06f * ring) + 0.10f * ring;
            g = g * (1.0f - 0.08f * ring) + 0.07f * ring;
            b = b * (1.0f - 0.12f * ring) + 0.04f * ring;
            r *= (1.0f - 0.06f * stainCore); g *= (1.0f - 0.07f * stainCore); b *= (1.0f - 0.09f * stainCore);
            r *= (1.0f - 0.14f * edgeGrime); g *= (1.0f - 0.15f * edgeGrime); b *= (1.0f - 0.17f * edgeGrime);
            r *= (1.0f - 0.46f * groove); g *= (1.0f - 0.46f * groove); b *= (1.0f - 0.46f * groove);

            putPixel(s.albedo, x, y, r, g, b);
            float h = 0.5f + 0.06f * (stipple - 0.5f) - 0.35f * groove;
            putPixel(s.height, x, y, h, h, h);
            float rough = 0.82f + 0.06f * (stipple - 0.5f) + 0.05f * stainCore;
            putPixel(s.rough, x, y, rough, rough, rough);
        }
    }
    return s;
}

// --------------------------------------------------------------- flat paint
Surface makePaint(int S, int seed, float r0, float g0, float b0, float roughBase, float grime) {
    Surface s;
    allocSurface(s, S);
    for (int y = 0; y < S; y++) {
        float v = (float)y / S;
        for (int x = 0; x < S; x++) {
            float u = (float)x / S;
            float fine = fbm(u * 45.0f, v * 45.0f, 180, 3, seed + 2);
            float dirt = fbm(u * 2.5f, v * 2.5f, 8, 4, seed + 8);
            float scratch = smoothstepf(0.84f, 0.94f, fbm(u * 60.0f, v * 3.0f, 240, 2, seed + 15));
            float shade = 0.96f + 0.06f * (fine - 0.5f) + 0.06f * (dirt - 0.5f);
            float r = r0 * shade, g = g0 * shade, b = b0 * shade;
            float dirtAmount = grime * smoothstepf(0.60f, 0.90f, dirt);
            r *= (1.0f - dirtAmount);
            g *= (1.0f - dirtAmount);
            b *= (1.0f - dirtAmount * 1.05f);
            r += 0.05f * scratch; g += 0.05f * scratch; b += 0.04f * scratch;
            putPixel(s.albedo, x, y, r, g, b);
            float h = 0.5f + 0.05f * (fine - 0.5f) - 0.04f * scratch;
            putPixel(s.height, x, y, h, h, h);
            float rough = roughBase + 0.05f * (fine - 0.5f) - 0.04f * scratch;
            putPixel(s.rough, x, y, rough, rough, rough);
        }
    }
    return s;
}

// -------------------------------------------------------------- painted door
// Vertical brushed paint, scuffs low on the leaf, grime gathering at the
// bottom edge and around the frame rebate.
Surface makeDoor(int S, int seed) {
    Surface s;
    allocSurface(s, S);
    for (int y = 0; y < S; y++) {
        float v = (float)y / S;
        for (int x = 0; x < S; x++) {
            float u = (float)x / S;
            float brush = fbm(u * 200.0f, v * 8.0f, 800, 2, seed + 4);
            float broad = fbm(u * 3.0f, v * 3.0f, 12, 3, seed + 12);
            float bottom = smoothstepf(0.18f, 0.0f, v);
            float edge = 1.0f - smoothstepf(0.0f, 0.06f, std::min(std::min(u, 1.0f - u), std::min(v, 1.0f - v)));
            float scuff = smoothstepf(0.80f, 0.93f, fbm(u * 26.0f, v * 4.0f, 100, 3, seed + 21)) *
                          smoothstepf(0.45f, 0.05f, v);

            float shade = 0.96f + 0.035f * (brush - 0.5f) + 0.04f * (broad - 0.5f);
            float r = 0.560f * shade, g = 0.520f * shade, b = 0.420f * shade;
            float grime = 0.30f * bottom + 0.22f * edge;
            r *= (1.0f - grime); g *= (1.0f - grime * 1.05f); b *= (1.0f - grime * 1.12f);
            r += 0.055f * scuff; g += 0.050f * scuff; b += 0.042f * scuff;

            putPixel(s.albedo, x, y, r, g, b);
            float h = 0.5f + 0.03f * (brush - 0.5f) - 0.02f * scuff;
            putPixel(s.height, x, y, h, h, h);
            float rough = 0.52f + 0.06f * (brush - 0.5f) + 0.10f * grime - 0.05f * scuff;
            putPixel(s.rough, x, y, rough, rough, rough);
        }
    }
    return s;
}

// ------------------------------------------------------------- light diffuser
Surface makeDiffuser(int S, int seed) {
    Surface s;
    allocSurface(s, S);
    for (int y = 0; y < S; y++) {
        float v = (float)y / S;
        for (int x = 0; x < S; x++) {
            float u = (float)x / S;
            float gx = std::fabs(std::sin(u * 3.14159265f * 40.0f));
            float gy = std::fabs(std::sin(v * 3.14159265f * 12.0f));
            float prism = 0.94f + 0.06f * (gx * gy);
            float dust = 1.0f - smoothstepf(0.0f, 0.14f, std::min(std::min(u, 1.0f - u), std::min(v, 1.0f - v)));
            float tone = 0.98f + 0.02f * fbm(u * 5.0f, v * 5.0f, 20, 2, seed);
            float r = 1.00f * prism * tone * (1.0f - 0.12f * dust);
            float g = 0.985f * prism * tone * (1.0f - 0.14f * dust);
            float b = 0.925f * prism * tone * (1.0f - 0.20f * dust);
            putPixel(s.albedo, x, y, r, g, b);
            float h = 0.5f + 0.08f * (gx * gy);
            putPixel(s.height, x, y, h, h, h);
            float rough = 0.38f + 0.08f * dust;
            putPixel(s.rough, x, y, rough, rough, rough);
        }
    }
    return s;
}

bool buildSet(MaterialSet& set, const Surface& s, float normalStrength, glm::vec2 uvScale,
              glm::vec3 tint, float emissive, bool repeat = true) {
    if (!set.albedo.create(s.albedo, repeat, true, "albedo")) return false;
    Image n = imageops::normalFromHeight(s.height, normalStrength);
    if (!set.normal.create(n, repeat, true, "normal")) return false;
    if (!set.roughness.create(s.rough, repeat, true, "rough")) return false;
    set.material.uvScale = uvScale;
    set.material.tint = tint;
    set.material.emissive = emissive;
    set.material.useNormalMap = true;
    set.bindMaterialPointers();
    return true;
}

} // namespace

bool MaterialLibrary::build(int S, int qualityPreset) {
    bool ok = true;

    Surface wallA = makeWallpaper(S, 1001, 0.000f);
    Surface wallB = makeWallpaper(S, 2002, 0.014f);
    Surface wallC = makeWallpaper(S, 3403, -0.016f);
    Surface carpetS = makeCarpet(S, 3003);
    Surface ceilingS = makeCeiling(S, 4004);
    Surface ceilingBS = makeCeiling(S, 4804);
    Surface carpetBS = makeCarpet(S, 3803);
    Surface carpetCS = makeCarpet(S, 5203);
    Surface trimS = makePaint(S / 2, 5005, 0.425f, 0.385f, 0.215f, 0.72f, 0.30f);
    Surface doorS = makeDoor(S / 2, 6006);
    Surface diffuserS = makeDiffuser(S / 2, 7007);
    Surface metalS = makePaint(S / 2, 8008, 0.315f, 0.310f, 0.295f, 0.48f, 0.45f);
    Surface hatchS = makePaint(S / 2, 9009, 0.255f, 0.255f, 0.245f, 0.62f, 0.35f);
    Surface paperS = makePaint(S / 4, 10010, 0.870f, 0.860f, 0.815f, 0.88f, 0.10f);
    Surface concreteS = makePaint(S, 12012, 0.455f, 0.450f, 0.432f, 0.86f, 0.22f);
    Surface signS = makePaint(S / 4, 11011, 0.36f, 0.85f, 0.46f, 0.45f, 0.05f);

    // LOW drops the normal maps: one less texture fetch per pixel on hardware
    // that has no room for it.
    auto applyPreset = [&](Material& m) {
        if (qualityPreset <= 0) {
            m.useNormalMap = false;
            m.normal = nullptr;
        }
    };
    ok &= buildSet(wallpaperA, wallA, 1.8f, glm::vec2(1.0f), glm::vec3(1.0f), 0.0f);
    ok &= buildSet(wallpaperB, wallB, 1.8f, glm::vec2(1.0f), glm::vec3(1.0f), 0.0f);
    ok &= buildSet(wallpaperC, wallC, 1.8f, glm::vec2(1.0f), glm::vec3(1.0f), 0.0f);
    ok &= buildSet(carpet, carpetS, 1.8f, glm::vec2(1.0f), glm::vec3(1.0f), 0.0f);
    ok &= buildSet(carpetB, carpetBS, 1.8f, glm::vec2(1.0f), glm::vec3(1.0f), 0.0f);
    ok &= buildSet(carpetC, carpetCS, 1.8f, glm::vec2(1.0f), glm::vec3(1.0f), 0.0f);
    ok &= buildSet(ceiling, ceilingS, 1.85f, glm::vec2(1.0f), glm::vec3(1.0f), 0.0f);
    ok &= buildSet(ceilingB, ceilingBS, 1.85f, glm::vec2(1.0f), glm::vec3(1.0f), 0.0f);
    ok &= buildSet(trim, trimS, 0.8f, glm::vec2(1.0f), glm::vec3(1.0f), 0.0f);
    ok &= buildSet(door, doorS, 1.0f, glm::vec2(1.0f), glm::vec3(1.0f), 0.0f);
    ok &= buildSet(diffuser, diffuserS, 0.4f, glm::vec2(1.0f), glm::vec3(1.0f), 1.6f);
    ok &= buildSet(metal, metalS, 0.8f, glm::vec2(1.0f), glm::vec3(1.0f), 0.0f);
    ok &= buildSet(hatch, hatchS, 0.8f, glm::vec2(1.0f), glm::vec3(1.0f), 0.0f);
    ok &= buildSet(paper, paperS, 0.5f, glm::vec2(1.0f), glm::vec3(1.0f), 0.0f);
    ok &= buildSet(concrete, concreteS, 2.6f, glm::vec2(1.0f), glm::vec3(1.0f), 0.0f);
    ok &= buildSet(sign, signS, 0.5f, glm::vec2(1.0f), glm::vec3(1.0f), 1.25f);

    if (qualityPreset <= 0) {
        Material* all[] = {&wallpaperA.material, &wallpaperB.material, &wallpaperC.material,
                           &carpet.material,     &carpetB.material,    &carpetC.material,
                           &ceiling.material,    &ceilingB.material,   &trim.material,
                           &door.material,       &diffuser.material,   &metal.material,
                           &hatch.material,      &paper.material,      &concrete.material,
                           &sign.material};
        for (Material* m : all) applyPreset(*m);
    }

    if (!ok) LOG_ERROR("material library: one or more textures failed to upload");
    else LOG_INFO("material library ready (%d px sources)", S);
    return ok;
}

void MaterialLibrary::destroy() {
    wallpaperA.albedo.destroy(); wallpaperA.normal.destroy(); wallpaperA.roughness.destroy();
    wallpaperB.albedo.destroy(); wallpaperB.normal.destroy(); wallpaperB.roughness.destroy();
    wallpaperC.albedo.destroy(); wallpaperC.normal.destroy(); wallpaperC.roughness.destroy();
    carpet.albedo.destroy(); carpet.normal.destroy(); carpet.roughness.destroy();
    carpetB.albedo.destroy(); carpetB.normal.destroy(); carpetB.roughness.destroy();
    carpetC.albedo.destroy(); carpetC.normal.destroy(); carpetC.roughness.destroy();
    ceiling.albedo.destroy(); ceiling.normal.destroy(); ceiling.roughness.destroy();
    ceilingB.albedo.destroy(); ceilingB.normal.destroy(); ceilingB.roughness.destroy();
    trim.albedo.destroy(); trim.normal.destroy(); trim.roughness.destroy();
    door.albedo.destroy(); door.normal.destroy(); door.roughness.destroy();
    diffuser.albedo.destroy(); diffuser.normal.destroy(); diffuser.roughness.destroy();
    metal.albedo.destroy(); metal.normal.destroy(); metal.roughness.destroy();
    hatch.albedo.destroy(); hatch.normal.destroy(); hatch.roughness.destroy();
    paper.albedo.destroy(); paper.normal.destroy(); paper.roughness.destroy();
    sign.albedo.destroy(); sign.normal.destroy(); sign.roughness.destroy();
    concrete.albedo.destroy(); concrete.normal.destroy(); concrete.roughness.destroy();
}
