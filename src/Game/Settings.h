#pragma once
#include <cstdio>
#include <cstring>
#include <string>

// Rebindable actions. The rest of the game keeps reading the canonical key for
// each action, so a binding is just a redirect applied once per frame.
enum BindingAction {
    BIND_FORWARD = 0, BIND_BACK, BIND_LEFT, BIND_RIGHT, BIND_SPRINT, BIND_CROUCH,
    BIND_SLOW, BIND_INTERACT, BIND_FLASHLIGHT, BIND_INVENTORY, BIND_PAUSE, BIND_COUNT
};

inline const char* bindingKeyName(int action) {
    static const char* names[BIND_COUNT] = {"bind_forward", "bind_back",   "bind_left",
                                            "bind_right",   "bind_sprint", "bind_crouch",
                                            "bind_slow",    "bind_interact", "bind_flashlight",
                                            "bind_inventory", "bind_pause"};
    return (action >= 0 && action < BIND_COUNT) ? names[action] : "bind_unknown";
}

inline const char* bindingLabel(int action) {
    static const char* labels[BIND_COUNT] = {"MOVE FORWARD", "MOVE BACK", "STRAFE LEFT",
                                             "STRAFE RIGHT", "SPRINT",      "CROUCH",
                                             "SLOW WALK",    "INTERACT",    "FLASHLIGHT",
                                             "INVENTORY",    "PAUSE"};
    return (action >= 0 && action < BIND_COUNT) ? labels[action] : "?";
}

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
    float ambientVolume = 0.8f;
    float effectsVolume = 0.85f;
    float footstepsVolume = 0.9f;
    bool showDebug = false;
    // GLFW key codes, one per BindingAction. These are the defaults: WASD,
    // shift, ctrl, alt, E, F, tab, esc.
    int bind[BIND_COUNT] = {87, 83, 65, 68, 340, 341, 342, 69, 70, 258, 256};

    void resetBindings() {
        const int defaults[BIND_COUNT] = {87, 83, 65, 68, 340, 341, 342, 69, 70, 258, 256};
        for (int i = 0; i < BIND_COUNT; i++) bind[i] = defaults[i];
    }
    // Which other action already owns this key, or -1 when it is free.
    int bindingConflict(int action, int key) const {
        for (int i = 0; i < BIND_COUNT; i++)
            if (i != action && bind[i] == key) return i;
        return -1;
    }

    int textureSize() const { return preset == 0 ? 256 : (preset == 1 ? 512 : 1024); }
    // Presets change real work per frame, not just a label: LOW renders at a
    // reduced internal resolution, drops the normal maps and draws less of the
    // level ahead of the player.
    // His GT 210 benchmark: p95 53 ms at 0.72 scale. LOW now renders at 0.58,
    // which is about 65% of those pixels, and drops to five lights per pixel.
    float presetRenderScale() const { return preset == 0 ? 0.52f : (preset == 1 ? 0.80f : 1.0f); }
    int maxLights() const { return preset == 0 ? 4 : 8; }
    bool normalMaps() const { return preset > 0; }
    float streamRadius() const { return preset == 0 ? 52.0f : (preset == 1 ? 66.0f : 80.0f); }
    // Canonical Level 0 is evenly, unpleasantly bright: high ambient, long
    // sight lines, very little falloff. Not a horror-lit room.
    float ambient() const { return preset == 0 ? 0.30f : (preset == 1 ? 0.26f : 0.23f); }
    float fogDensity() const { return preset == 0 ? 0.022f : (preset == 1 ? 0.018f : 0.015f); }
    float mouseRadiansPerPixel() const { return sensitivity * 0.001f; }
    const char* presetName() const { return preset == 0 ? "LOW" : (preset == 1 ? "MEDIUM" : "HIGH"); }

    void save(const char* path) const {
        FILE* f = std::fopen(path, "w");
        if (!f) return;
        std::fprintf(f, "# THE BACKROOMS: LEVEL 0 - settings\n");
        std::fprintf(f, "width=%d\nheight=%d\nfullscreen=%d\nvsync=%d\npreset=%d\n",
                     width, height, fullscreen ? 1 : 0, vsync ? 1 : 0, preset);
        std::fprintf(f, "render_scale=%.3f\nsensitivity=%.2f\nfov=%.1f\ninvert_y=%d\n",
                     renderScale, sensitivity, fov, invertY ? 1 : 0);
        std::fprintf(f, "master_volume=%.2f\nambient_volume=%.2f\neffects_volume=%.2f\nfootsteps_volume=%.2f\n",
                     masterVolume, ambientVolume, effectsVolume, footstepsVolume);
        for (int i = 0; i < BIND_COUNT; i++) std::fprintf(f, "%s=%d\n", bindingKeyName(i), bind[i]);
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
            else if (!std::strcmp(key, "ambient_volume")) ambientVolume = value;
            else if (!std::strcmp(key, "effects_volume")) effectsVolume = value;
            else if (!std::strcmp(key, "footsteps_volume")) footstepsVolume = value;
            else {
                for (int i = 0; i < BIND_COUNT; i++)
                    if (!std::strcmp(key, bindingKeyName(i))) bind[i] = (int)value;
            }
        }
        std::fclose(f);
    }
};
