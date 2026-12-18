#include "Renderer.h"
#include "ShaderSources.h"
#include "../Core/Log.h"
#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace {

void extractFrustum(const glm::mat4& m, glm::vec4 out[6]) {
    // glm stores matrices column-major: m[col][row]. Build the clip-space rows.
    glm::vec4 rows[4];
    for (int r = 0; r < 4; r++) rows[r] = glm::vec4(m[0][r], m[1][r], m[2][r], m[3][r]);
    glm::vec4 planes[6] = {
        rows[3] + rows[0], rows[3] - rows[0],
        rows[3] + rows[1], rows[3] - rows[1],
        rows[3] + rows[2], rows[3] - rows[2]
    };
    for (int i = 0; i < 6; i++) {
        glm::vec3 n(planes[i]);
        float len = glm::length(n);
        if (len < 1e-6f) { out[i] = glm::vec4(0, 1, 0, 1e9f); continue; }
        out[i] = glm::vec4(n / len, planes[i].w / len);
    }
}

bool sphereVisible(const glm::vec4 planes[6], const glm::vec3& c, float r) {
    for (int i = 0; i < 6; i++) {
        if (glm::dot(glm::vec3(planes[i]), c) + planes[i].w < -r) return false;
    }
    return true;
}

} // namespace

bool Renderer::init(int windowWidth, int windowHeight, float renderScale) {
    if (!meshShader_.build(kMeshVertexSrc, kMeshFragmentSrc, "mesh")) return false;
    resize(windowWidth, windowHeight, renderScale);
    return fbo_ != 0;
}

void Renderer::shutdown() {
    destroyTargets();
    meshShader_.destroy();
}

void Renderer::resize(int windowWidth, int windowHeight, float renderScale) {
    windowW_ = std::max(1, windowWidth);
    windowH_ = std::max(1, windowHeight);
    int w = std::max(320, (int)std::lround(windowW_ * renderScale));
    int h = std::max(240, (int)std::lround(windowH_ * renderScale));
    if (w == internalW_ && h == internalH_ && fbo_) return;
    createTargets(w, h);
}

void Renderer::createTargets(int w, int h) {
    destroyTargets();
    internalW_ = w; internalH_ = h;

    glGenTextures(1, &colorTex_);
    glBindTexture(GL_TEXTURE_2D, colorTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    glGenRenderbuffers(1, &depthRb_);
    glBindRenderbuffer(GL_RENDERBUFFER, depthRb_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);

    glGenFramebuffers(1, &fbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTex_, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depthRb_);
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) LOG_ERROR("render target incomplete (0x%x)", status);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    LOG_INFO("render target %dx%d", w, h);
}

void Renderer::destroyTargets() {
    if (fbo_) { glDeleteFramebuffers(1, &fbo_); fbo_ = 0; }
    if (colorTex_) { glDeleteTextures(1, &colorTex_); colorTex_ = 0; }
    if (depthRb_) { glDeleteRenderbuffers(1, &depthRb_); depthRb_ = 0; }
    internalW_ = internalH_ = 0;
}

void Renderer::beginScene(const glm::mat4& view, const glm::mat4& proj, const glm::vec3& cameraPos,
                          const FogSettings& fog, float ambient) {
    stats_ = FrameStats{};
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glViewport(0, 0, internalW_, internalH_);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glClearColor(fog.color.r, fog.color.g, fog.color.b, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    meshShader_.use();
    glm::mat4 viewProj = proj * view;
    meshShader_.setMat4("uViewProj", viewProj);
    meshShader_.setVec3("uCameraPos", cameraPos);
    meshShader_.setVec3("uFogColor", fog.color);
    meshShader_.setFloat("uFogDensity", fog.density);
    meshShader_.setFloat("uAmbient", ambient);
    meshShader_.setFloat("uExposure", exposure_);
    meshShader_.setVec2("uResolution", glm::vec2((float)internalW_, (float)internalH_));
    meshShader_.setInt("uAlbedo", 0);
    meshShader_.setInt("uNormalMap", 1);
    meshShader_.setInt("uRoughness", 2);

    extractFrustum(viewProj, frustumPlanes_);
    cameraPos_ = cameraPos;
}

void Renderer::setLights(const std::vector<Light>& lights) {
    stats_.lightsSubmitted = (int)lights.size();
    struct Cand { int idx; float dist; };
    std::vector<Cand> cands;
    cands.reserve(lights.size());
    for (int i = 0; i < (int)lights.size(); i++) {
        if (lights[i].intensity <= 0.002f) continue;
        // Sort by how close the light is to the edge of its own range, so the
        // ones dropped when we exceed eight contribute the least.
        cands.push_back({i, glm::length(lights[i].position - cameraPos_) - lights[i].range});
    }
    std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.dist < b.dist; });
    activeCount_ = std::min<int>(maxLights_, (int)cands.size());
    for (int i = 0; i < activeCount_; i++) {
        const Light& l = lights[cands[i].idx];
        active_[i].pos = l.position;
        active_[i].color = l.color * l.intensity;
        active_[i].range = l.range;
    }
    stats_.lightsActive = activeCount_;

    float pos[24] = {0}, col[24] = {0}, rng[8] = {0};
    for (int i = 0; i < activeCount_; i++) {
        pos[i * 3 + 0] = active_[i].pos.x; pos[i * 3 + 1] = active_[i].pos.y; pos[i * 3 + 2] = active_[i].pos.z;
        col[i * 3 + 0] = active_[i].color.x; col[i * 3 + 1] = active_[i].color.y; col[i * 3 + 2] = active_[i].color.z;
        rng[i] = active_[i].range;
    }
    meshShader_.use();
    meshShader_.setInt("uLightCount", activeCount_);
    meshShader_.setVec3Array("uLightPos[0]", pos, 24);
    meshShader_.setVec3Array("uLightColor[0]", col, 24);
    meshShader_.setFloatArray("uLightRange[0]", rng, 8);
}

void Renderer::setFlashlight(const glm::vec3& position, const glm::vec3& direction, float intensity,
                             float range, float innerCos, float outerCos) {
    meshShader_.use();
    meshShader_.setVec3("uFlashPos", position);
    meshShader_.setVec3("uFlashDir", direction);
    meshShader_.setVec2("uFlashCone", glm::vec2(innerCos, outerCos));
    meshShader_.setFloat("uFlashIntensity", intensity);
    meshShader_.setFloat("uFlashRange", range);
}

void Renderer::submit(const Mesh& mesh, const Material& material, const glm::mat4& model) {
    if (!mesh.valid()) return;
    glm::vec3 center = glm::vec3(model * glm::vec4(mesh.boundsCenter(), 1.0f));
    float radius = mesh.boundsRadius() * 1.05f + 0.05f;
    if (!sphereVisible(frustumPlanes_, center, radius)) return;

    meshShader_.use();
    meshShader_.setMat4("uModel", model);
    meshShader_.setVec2("uUVScale", material.uvScale);
    meshShader_.setVec3("uTint", material.tint);
    meshShader_.setFloat("uEmissive", material.emissive);
    meshShader_.setFloat("uUseNormalMap", (material.useNormalMap && material.normal) ? 1.0f : 0.0f);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, material.albedo ? material.albedo->id() : 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, material.normal ? material.normal->id() : 0);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, material.roughness ? material.roughness->id() : 0);
    glActiveTexture(GL_TEXTURE0);

    mesh.draw();
    stats_.drawCalls++;
    stats_.triangles += mesh.indexCount() / 3;
}

void Renderer::endScene() {
    glBindVertexArray(0);
    glUseProgram(0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::present() {
    if (!fbo_) return;
    // Clear the whole drawable first, so a frame that arrives before a resize
    // has been picked up can never leave the old image stranded in a corner.
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, windowW_, windowH_);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo_);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBlitFramebuffer(0, 0, internalW_, internalH_, 0, 0, windowW_, windowH_, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, windowW_, windowH_);
}

void Renderer::bindTarget() {
    if (!fbo_) return;
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glViewport(0, 0, internalW_, internalH_);
}

bool Renderer::capture(std::vector<uint8_t>& rgba, int& outW, int& outH) {
    if (!fbo_) return false;
    rgba.resize((size_t)internalW_ * internalH_ * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, internalW_, internalH_, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    outW = internalW_; outH = internalH_;
    return true;
}
