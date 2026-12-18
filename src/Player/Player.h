#pragma once
#include "../Core/Input.h"
#include "../Physics/Collision.h"
#include <functional>
#include <glm/glm.hpp>

struct PlayerConfig {
    float walkSpeed = 2.35f;
    float sprintSpeed = 4.15f;
    float crouchSpeed = 1.20f;
    float slowSpeed = 1.00f;
    float accel = 17.0f;
    float decel = 15.0f;
    float airControl = 0.22f;
    float gravity = 17.5f;
    float mouseSensitivity = 0.0022f;
    bool invertY = false;
    float standHeight = 1.78f;
    float crouchHeight = 1.14f;
    float standEye = 1.63f;
    float crouchEye = 1.02f;
    float radius = 0.30f;
    float fov = 74.0f;
    float sprintFov = 76.5f;
};

class Player {
public:
    void configure(const PlayerConfig& cfg) { cfg_ = cfg; }
    PlayerConfig& config() { return cfg_; }
    const PlayerConfig& config() const { return cfg_; }

    void spawn(const glm::vec3& position, float yaw);
    // Mouse look is applied once per rendered frame so it never depends on how
    // many fixed steps that frame ran.
    void applyLook(float mouseDX, float mouseDY, bool inputEnabled);
    void update(float dt, const InputState& input, const CollisionWorld& world, bool inputEnabled);
    void step(float dt, const InputState& input, const CollisionWorld& world, bool inputEnabled);

    // Camera for rendering: interpolated between the last two fixed steps.
    glm::vec3 eyePositionAt(float alpha) const;
    glm::mat4 viewMatrixAt(float alpha) const;
    float fovAt(float alpha) const { return prevFov_ + (fovCurrent_ - prevFov_) * alpha; }
    float yawAt(float alpha) const;

    glm::vec3 position() const { return position_; }
    glm::vec3 eyePosition() const { return eye_; }
    glm::vec3 forward() const;
    glm::vec3 flatForward() const;
    glm::mat4 viewMatrix() const;
    float fov() const { return fovCurrent_; }

    void setLook(float pitch, float yaw) { pitch_ = pitch; yaw_ = yaw; prevYaw_ = yaw; }
    void setStamina(float s) { stamina_ = s < 0.0f ? 0.0f : (s > 1.0f ? 1.0f : s); }
    float yaw() const { return yaw_; }
    float pitch() const { return pitch_; }
    float speed() const { return glm::length(glm::vec2(velocity_.x, velocity_.z)); }
    float stamina01() const { return stamina_; }
    bool sprinting() const { return sprinting_; }
    bool crouching() const { return crouchAmount_ > 0.35f; }
    bool grounded() const { return grounded_; }
    bool exhausted() const { return exhausted_; }
    float headBobPhase() const { return bobPhase_; }
    float strafeInput() const { return strafeSmoothed_; }

    std::function<void(float speed01, bool crouched)> onFootstep;

private:
    PlayerConfig cfg_;
    glm::vec3 position_{0.0f};
    glm::vec3 velocity_{0.0f};
    glm::vec3 eye_{0.0f};
    float yaw_ = 0.0f, pitch_ = 0.0f;
    float eyeHeight_ = 1.63f;
    float crouchAmount_ = 0.0f;
    float bobPhase_ = 0.0f;
    float bobOffsetY_ = 0.0f, bobOffsetX_ = 0.0f;
    float landOffset_ = 0.0f;
    float roll_ = 0.0f;
    float fovCurrent_ = 74.0f;
    float stamina_ = 1.0f;
    float staminaCooldown_ = 0.0f;
    float strafeSmoothed_ = 0.0f;
    bool sprinting_ = false;
    bool grounded_ = true;
    bool exhausted_ = false;
    int lastStepIndex_ = 0;
    float fallSpeed_ = 0.0f;
    float timeSinceStep_ = 0.0f;

    // Previous fixed-step state, used to interpolate the rendered camera.
    glm::vec3 prevEye_{0.0f};
    float prevYaw_ = 0.0f, prevPitch_ = 0.0f, prevFov_ = 74.0f, prevRoll_ = 0.0f;
    static float shortestAngle(float from, float to);
};
