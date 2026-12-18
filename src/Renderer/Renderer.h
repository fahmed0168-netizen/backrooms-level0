#pragma once
#include "../Core/GL.h"
#include "Shader.h"
#include "Mesh.h"
#include "Texture.h"
#include <glm/glm.hpp>
#include <vector>

struct Material {
    const Texture* albedo = nullptr;
    const Texture* normal = nullptr;
    const Texture* roughness = nullptr;
    glm::vec2 uvScale{1.0f, 1.0f};
    glm::vec3 tint{1.0f, 1.0f, 1.0f};
    float emissive = 0.0f;
    bool useNormalMap = true;
};

struct Light {
    glm::vec3 position{0.0f};
    glm::vec3 color{1.0f};
    float intensity = 1.0f;      // current (already includes flicker)
    float range = 7.0f;
};

struct FogSettings {
    glm::vec3 color{0.045f, 0.040f, 0.030f};
    float density = 0.045f;
};

struct FrameStats {
    int drawCalls = 0;
    int triangles = 0;
    int lightsSubmitted = 0;
    int lightsActive = 0;
};

// Forward renderer: one PBR-lite pass, up to 8 nearest point lights, distance
// fog, ACES tone mapping, gamma. Renders into an internal FBO so the render
// scale setting and headless capture both work the same way.
class Renderer {
public:
    bool init(int windowWidth, int windowHeight, float renderScale);
    void shutdown();
    void resize(int windowWidth, int windowHeight, float renderScale);

    void beginScene(const glm::mat4& view, const glm::mat4& proj, const glm::vec3& cameraPos,
                    const FogSettings& fog, float ambient);
    void setLights(const std::vector<Light>& lights);
    // Handheld flashlight. intensity 0 turns it off.
    void setFlashlight(const glm::vec3& position, const glm::vec3& direction, float intensity,
                       float range, float innerCos, float outerCos);
    void submit(const Mesh& mesh, const Material& material, const glm::mat4& model);
    void endScene();
    void present();
    bool capture(std::vector<uint8_t>& rgba, int& outW, int& outH);
    void bindTarget();   // render into the internal image (headless UI capture)

    int windowWidth() const { return windowW_; }
    int windowHeight() const { return windowH_; }
    int internalWidth() const { return internalW_; }
    int internalHeight() const { return internalH_; }
    const FrameStats& stats() const { return stats_; }
    void setExposure(float e) { exposure_ = e; }
    void setMaxLights(int n) { maxLights_ = n < 1 ? 1 : (n > 8 ? 8 : n); }
    float exposure() const { return exposure_; }

private:
    void createTargets(int w, int h);
    void destroyTargets();

    Shader meshShader_;
    GLuint fbo_ = 0, colorTex_ = 0, depthRb_ = 0;
    int internalW_ = 0, internalH_ = 0;
    int windowW_ = 0, windowH_ = 0;
    float exposure_ = 1.0f;
    int maxLights_ = 8;
    FrameStats stats_;

    struct ActiveLight { glm::vec3 pos; glm::vec3 color; float range; };
    ActiveLight active_[8];
    int activeCount_ = 0;
    glm::vec4 frustumPlanes_[6] = {};
    glm::vec3 cameraPos_{0.0f};
};
