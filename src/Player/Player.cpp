#include "Player.h"
#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace {
constexpr float kPi = 3.14159265358979f;
inline float damp(float current, float target, float rate, float dt) {
    return current + (target - current) * (1.0f - std::exp(-rate * dt));
}
} // namespace

void Player::spawn(const glm::vec3& position, float yaw) {
    position_ = position;
    velocity_ = glm::vec3(0.0f);
    yaw_ = yaw;
    pitch_ = 0.0f;
    eyeHeight_ = cfg_.standEye;
    crouchAmount_ = 0.0f;
    bobPhase_ = 0.0f;
    bobOffsetY_ = bobOffsetX_ = landOffset_ = roll_ = 0.0f;
    stamina_ = 1.0f;
    exhausted_ = false;
    fovCurrent_ = cfg_.fov;
    eye_ = position_ + glm::vec3(0.0f, eyeHeight_, 0.0f);
    prevEye_ = eye_;
    prevYaw_ = yaw_;
    prevPitch_ = pitch_;
    prevFov_ = fovCurrent_;
    prevRoll_ = 0.0f;
}

glm::vec3 Player::forward() const {
    float cp = std::cos(pitch_), sp = std::sin(pitch_);
    return glm::vec3(std::cos(yaw_) * cp, sp, std::sin(yaw_) * cp);
}

glm::vec3 Player::flatForward() const {
    return glm::vec3(std::cos(yaw_), 0.0f, std::sin(yaw_));
}

glm::mat4 Player::viewMatrix() const {
    glm::vec3 f = forward();
    glm::vec3 up(0.0f, 1.0f, 0.0f);
    glm::vec3 right = glm::normalize(glm::cross(f, up));
    glm::vec3 rolledUp = up * std::cos(roll_) + right * std::sin(roll_);
    return glm::lookAt(eye_, eye_ + f, rolledUp);
}

float Player::shortestAngle(float from, float to) {
    float d = to - from;
    while (d > kPi) d -= 2.0f * kPi;
    while (d < -kPi) d += 2.0f * kPi;
    return d;
}

void Player::applyLook(float mouseDX, float mouseDY, bool inputEnabled) {
    if (!inputEnabled) return;
    float sens = cfg_.mouseSensitivity;
    yaw_ += mouseDX * sens;
    float pitchDelta = mouseDY * sens * (cfg_.invertY ? 1.0f : -1.0f);
    pitch_ = std::max(-1.53f, std::min(1.53f, pitch_ + pitchDelta));
    if (yaw_ > kPi) yaw_ -= 2.0f * kPi;
    if (yaw_ < -kPi) yaw_ += 2.0f * kPi;
}

void Player::update(float dt, const InputState& in, const CollisionWorld& world, bool inputEnabled) {
    applyLook(in.mouseDX, in.mouseDY, inputEnabled);
    step(dt, in, world, inputEnabled);
}

float Player::yawAt(float alpha) const { return prevYaw_ + shortestAngle(prevYaw_, yaw_) * alpha; }

glm::vec3 Player::eyePositionAt(float alpha) const { return glm::mix(prevEye_, eye_, alpha); }

glm::mat4 Player::viewMatrixAt(float alpha) const {
    float yaw = yawAt(alpha);
    float pitch = prevPitch_ + (pitch_ - prevPitch_) * alpha;
    float roll = prevRoll_ + (roll_ - prevRoll_) * alpha;
    float cp = std::cos(pitch), sp = std::sin(pitch);
    glm::vec3 f(std::cos(yaw) * cp, sp, std::sin(yaw) * cp);
    glm::vec3 up(0.0f, 1.0f, 0.0f);
    glm::vec3 right = glm::normalize(glm::cross(f, up));
    glm::vec3 rolledUp = up * std::cos(roll) + right * std::sin(roll);
    glm::vec3 eye = eyePositionAt(alpha);
    return glm::lookAt(eye, eye + f, rolledUp);
}

void Player::step(float dt, const InputState& in, const CollisionWorld& world, bool inputEnabled) {
    if (dt <= 0.0f) return;
    prevEye_ = eye_;
    prevYaw_ = yaw_;
    prevPitch_ = pitch_;
    prevFov_ = fovCurrent_;
    prevRoll_ = roll_;

    float forwardInput = 0.0f, strafeInput = 0.0f;
    bool wantSprint = false, wantCrouch = false, wantSlow = false;
    if (inputEnabled) {
        if (in.keyDown(KEY_W)) forwardInput += 1.0f;
        if (in.keyDown(KEY_S)) forwardInput -= 1.0f;
        if (in.keyDown(KEY_D)) strafeInput += 1.0f;
        if (in.keyDown(KEY_A)) strafeInput -= 1.0f;
        wantSprint = in.keyDown(KEY_LEFT_SHIFT) || in.keyDown(KEY_RIGHT_SHIFT);
        wantCrouch = in.keyDown(KEY_LEFT_CONTROL) || in.keyDown(KEY_C);
        wantSlow = in.keyDown(KEY_LEFT_ALT);
    }
    float inputLen = std::sqrt(forwardInput * forwardInput + strafeInput * strafeInput);
    if (inputLen > 1.0f) { forwardInput /= inputLen; strafeInput /= inputLen; }
    strafeSmoothed_ = damp(strafeSmoothed_, strafeInput, 8.0f, dt);

    if (wantCrouch) {
        crouchAmount_ = std::min(1.0f, crouchAmount_ + dt * 5.5f);
    } else {
        float targetHeight = cfg_.standHeight;
        if (!world.overlapsAnything(position_, cfg_.radius * 0.95f, targetHeight)) {
            crouchAmount_ = std::max(0.0f, crouchAmount_ - dt * 4.0f);
        } else {
            crouchAmount_ = std::max(crouchAmount_, 0.45f);
        }
    }
    float height = glm::mix(cfg_.standHeight, cfg_.crouchHeight, crouchAmount_);
    float eyeTarget = glm::mix(cfg_.standEye, cfg_.crouchEye, crouchAmount_);
    eyeHeight_ = damp(eyeHeight_, eyeTarget, 14.0f, dt);

    bool moving = inputLen > 0.1f;
    sprinting_ = wantSprint && !wantCrouch && moving && forwardInput > 0.1f && !exhausted_ && stamina_ > 0.06f;
    if (sprinting_) {
        stamina_ = std::max(0.0f, stamina_ - dt * 0.135f);
        staminaCooldown_ = 0.9f;
        if (stamina_ <= 0.06f) { exhausted_ = true; stamina_ = 0.0f; }
    } else {
        staminaCooldown_ = std::max(0.0f, staminaCooldown_ - dt);
        if (staminaCooldown_ <= 0.0f) stamina_ = std::min(1.0f, stamina_ + dt * 0.21f);
        if (exhausted_ && stamina_ > 0.32f) exhausted_ = false;
    }

    float targetSpeed = cfg_.walkSpeed;
    if (crouchAmount_ > 0.6f) targetSpeed = cfg_.crouchSpeed;
    else if (wantSlow) targetSpeed = cfg_.slowSpeed;
    else if (sprinting_) targetSpeed = cfg_.sprintSpeed;
    if (!grounded_) targetSpeed *= 0.92f;

    glm::vec3 wishDir = flatForward() * forwardInput +
                        glm::vec3(-std::sin(yaw_), 0.0f, std::cos(yaw_)) * strafeInput;
    if (glm::length(wishDir) > 1e-4f) wishDir = glm::normalize(wishDir);
    glm::vec3 wishVel = wishDir * targetSpeed;

    float accelRate = grounded_ ? (inputLen > 0.05f ? cfg_.accel : cfg_.decel) : cfg_.accel * cfg_.airControl;
    glm::vec2 horizVel(velocity_.x, velocity_.z);
    glm::vec2 horizWish(wishVel.x, wishVel.z);
    glm::vec2 delta = horizWish - horizVel;
    float maxDelta = accelRate * dt;
    float dLen = glm::length(delta);
    if (dLen > maxDelta) delta *= (maxDelta / dLen);
    horizVel += delta;
    velocity_.x = horizVel.x;
    velocity_.z = horizVel.y;

    if (!grounded_) velocity_.y -= cfg_.gravity * dt;
    else if (velocity_.y < 0.0f) velocity_.y = 0.0f;

    glm::vec3 move = velocity_ * dt;
    float verticalBefore = velocity_.y;
    // Substep so a low frame rate can never tunnel through a wall.
    const float maxStep = 0.08f;
    int substeps = (int)std::ceil(glm::length(move) / maxStep);
    substeps = std::max(1, std::min(substeps, 8));
    glm::vec3 stepMove = move / (float)substeps;
    MoveResult res;
    res.position = position_;
    for (int i = 0; i < substeps; i++) {
        res = world.move(res.position, cfg_.radius, height, stepMove, 0.28f);
    }
    if (res.grounded && !grounded_ && verticalBefore < -1.5f) {
        landOffset_ = std::max(-0.075f, -0.012f * std::fabs(verticalBefore));
        fallSpeed_ = verticalBefore;
    }
    if (res.hitCeiling && velocity_.y > 0.0f) velocity_.y = 0.0f;
    if (res.hitWall) {
        glm::vec3 moved = res.position - position_;
        if (std::fabs(moved.x) < std::fabs(move.x) * 0.5f) velocity_.x *= 0.2f;
        if (std::fabs(moved.z) < std::fabs(move.z) * 0.5f) velocity_.z *= 0.2f;
    }
    position_ = res.position;
    grounded_ = res.grounded;
    if (grounded_) velocity_.y = 0.0f;
    if (res.steppedUp > 0.001f) landOffset_ -= 0.006f;

    float horizSpeed = glm::length(glm::vec2(velocity_.x, velocity_.z));
    float speed01 = std::min(1.0f, horizSpeed / cfg_.sprintSpeed);
    if (grounded_ && horizSpeed > 0.15f) {
        float rate = 1.30f + 0.85f * speed01;
        bobPhase_ += dt * rate * 2.0f * kPi;
        float amp = glm::mix(0.009f, 0.020f, speed01) * glm::mix(1.0f, 0.45f, crouchAmount_);
        bobOffsetY_ = std::sin(bobPhase_ * 2.0f) * amp;
        bobOffsetX_ = std::sin(bobPhase_) * amp * 0.55f;
        int stepIndex = (int)std::floor(bobPhase_ / kPi);
        if (stepIndex != lastStepIndex_) {
            lastStepIndex_ = stepIndex;
            if (onFootstep) onFootstep(speed01, crouchAmount_ > 0.5f);
        }
    } else {
        bobPhase_ = damp(bobPhase_, std::round(bobPhase_ / (2.0f * kPi)) * 2.0f * kPi, 6.0f, dt);
        bobOffsetY_ = damp(bobOffsetY_, 0.0f, 10.0f, dt);
        bobOffsetX_ = damp(bobOffsetX_, 0.0f, 10.0f, dt);
    }

    landOffset_ = damp(landOffset_, 0.0f, 7.0f, dt);
    float rollTarget = -strafeSmoothed_ * 0.008f + glm::clamp(horizSpeed * 0.0010f, 0.0f, 0.0025f);
    roll_ = damp(roll_, rollTarget, 6.0f, dt);

    float fovTarget = cfg_.fov;
    if (sprinting_) fovTarget = cfg_.sprintFov;
    else if (crouchAmount_ > 0.6f) fovTarget = cfg_.fov - 2.0f;
    fovCurrent_ = damp(fovCurrent_, fovTarget, 3.0f, dt);

    glm::vec3 right(std::cos(yaw_ + kPi * 0.5f), 0.0f, std::sin(yaw_ + kPi * 0.5f));
    eye_ = position_ + glm::vec3(0.0f, eyeHeight_ + bobOffsetY_ + landOffset_, 0.0f) + right * bobOffsetX_;
    timeSinceStep_ += dt;
}
