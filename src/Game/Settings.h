#pragma once
#include <cstdio>
#include <cstring>
#include <string>

struct Settings {
    int width = 1280;
    int height = 720;
    bool fullscreen = false;
    bool vsync = true;
    int preset = 0;               // 0 LOW, 1 MEDIUM, 2 HIGH
    float renderScale = 1.0f;
    float sensitivity = 2.2f;     // 0.5 .. 8.0, scaled to radians per pixel
    float fov = 74.0f;
    bool invertY = false;
    float masterVolume = 0.8f;
    bool showDebug = false;

    int textureSize() const { return preset == 0 ? 256 : (preset == 1 ? 512 : 1024); }
    // Presets change real work per frame, not just a label: LOW renders at a
    // reduced internal resolution, drops the normal maps and draws less of the
    // level ahead of the player.
    float presetRenderScale() const { return preset == 0 ? 0.72f : (preset == 1 ? 0.90f : 1.0f); }
    bool normalMaps() const { return preset > 0; }
    float streamRadius() const { return preset == 0 ? 52.0f : (preset == 1 ? 66.0f : 80.0f); }
    float ambient() const { return preset == 0 ? 0.175f : (preset == 1 ? 0.135f : 0.105f); }
    float fogDensity() const { return preset == 0 ? 0.050f : (preset == 1 ? 0.045f : 0.040f); }
    float mouseRadiansPerPixel() const { return sensitivity * 0.001f; }
    const char* presetName() const { return preset == 0 ? "LOW" : (preset == 1 ? "MEDIUM" : "HIGH"); }

    void save(const char* path) const {
        FILE* f = std::fopen(path, "w");
        if (!f) return;
        std::fprintf(f, "# THE BACKROOMS: LEVEL 0 - settings\n");
        std::fprintf(f, "width=%d\nheight=%d\nfullscreen=%d\nvsync=%d\npreset=%d\n",
                     width, height, fullscreen ? 1 : 0, vsync ? 1 : 0, preset);
        std::fprintf(f, "render_scale=%.3f\nsensitivity=%.2f\nfov=%.1f\ninvert_y=%d\nmaster_volume=%.2f\n",
                     renderScale, sensitivity, fov, invertY ? 1 : 0, masterVolume);
        std::fclose(f);
    }

    void load(const char* path) {
        FILE* f = std::fopen(path, "r");
        if (!f) return;
        char line[256];
        while (std::fgets(line, sizeof(line), f)) {
            char key[64];
            float value = 0.0f;
            if (std::sscanf(line, "%63[^=]=%f", key, &value) != 2) continue;
            if (!std::strcmp(key, "width")) width = (int)value;
            else if (!std::strcmp(key, "height")) height = (int)value;
            else if (!std::strcmp(key, "fullscreen")) fullscreen = value > 0.5f;
            else if (!std::strcmp(key, "vsync")) vsync = value > 0.5f;
            else if (!std::strcmp(key, "preset")) preset = (int)value;
            else if (!std::strcmp(key, "render_scale")) renderScale = value;
            else if (!std::strcmp(key, "sensitivity")) sensitivity = value;
            else if (!std::strcmp(key, "fov")) fov = value;
            else if (!std::strcmp(key, "invert_y")) invertY = value > 0.5f;
            else if (!std::strcmp(key, "master_volume")) masterVolume = value;
        }
        std::fclose(f);
    }
};
