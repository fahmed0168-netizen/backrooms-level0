#pragma once
#include "../Renderer/Texture.h"
#include "../Renderer/Renderer.h"
#include <memory>
#include <vector>

// A material and the three maps that drive it.
struct MaterialSet {
    Texture albedo;
    Texture normal;
    Texture roughness;
    Material material;

    void bindMaterialPointers() {
        material.albedo = &albedo;
        material.normal = &normal;
        material.roughness = &roughness;
    }
};

// Every surface in the level is built here at startup: wallpaper, carpet,
// ceiling panels, fixtures, trim, doors. No external files, so a build can
// never arrive with missing textures.
class MaterialLibrary {
public:
    bool build(int textureSize, int qualityPreset);   // preset: 0 LOW, 1 MEDIUM, 2 HIGH
    void destroy();

    MaterialSet wallpaperA;
    MaterialSet wallpaperB;
    MaterialSet wallpaperC;
    MaterialSet carpet;
    MaterialSet carpetB;
    MaterialSet carpetC;
    MaterialSet ceiling;
    MaterialSet ceilingB;
    MaterialSet trim;
    MaterialSet door;
    MaterialSet diffuser;
    MaterialSet metal;
    MaterialSet hatch;
    MaterialSet paper;
    MaterialSet sign;
    MaterialSet concrete;

private:
    std::vector<std::unique_ptr<Texture>> owned_;
};
