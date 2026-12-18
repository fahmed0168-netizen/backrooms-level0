#include "Game.h"
#include "../Core/Log.h"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstring>
#include <glm/gtc/matrix_transform.hpp>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../../third_party/stb/stb_image_write.h"

extern const unsigned char kEmbeddedFont[];
extern const unsigned int kEmbeddedFontSize;

namespace {
const glm::vec4 kInk(0.88f, 0.86f, 0.78f, 1.0f);
const glm::vec4 kDim(0.62f, 0.60f, 0.53f, 1.0f);
const glm::vec4 kAmber(0.88f, 0.72f, 0.36f, 1.0f);
const glm::vec4 kPanel(0.035f, 0.033f, 0.028f, 0.88f);

const char* kResolutionLabels[] = {"1280 x 720", "800 x 600", "1024 x 768", "1600 x 900", "1920 x 1080"};
const int kResolutions[][2] = {{1280, 720}, {800, 600}, {1024, 768}, {1600, 900}, {1920, 1080}};
constexpr int kResolutionCount = 5;
} // namespace

bool Game::init(Platform* platform, const GameOptions& options) {
    platform_ = platform;
    options_ = options;
    headless_ = platform->isHeadless();

    settings_.load("configs/settings.cfg");
    settings_.load("settings.cfg");
    if (!options_.shotDir.empty()) settings_.preset = 0;

    int winW = platform->width();
    int winH = platform->height();
    settings_.width = winW;
    settings_.height = winH;

    if (!renderer_.init(winW, winH, settings_.renderScale)) {
        LOG_ERROR("renderer init failed");
        return false;
    }
    if (!materials_.build(settings_.textureSize(), settings_.preset)) {
        LOG_ERROR("materials failed");
        return false;
    }
    if (!level_.build(materials_, options_.seed)) {
        LOG_ERROR("level build failed");
        return false;
    }
    if (!ui_.init(kEmbeddedFont, kEmbeddedFontSize)) {
        LOG_ERROR("UI init failed");
        return false;
    }

    PlayerConfig pc;
    pc.mouseSensitivity = settings_.mouseRadiansPerPixel();
    pc.fov = settings_.fov;
    pc.sprintFov = settings_.fov + 5.0f;
    pc.invertY = settings_.invertY;
    player_.configure(pc);
    player_.onFootstep = [](float speed01, bool crouched) {
        // Phase 6 replaces this with recorded footsteps; for now it is the
        // single place the game decides a step happened.
        LOG_INFO("footstep speed=%.2f crouched=%d", speed01, crouched ? 1 : 0);
    };

    startNewGame();
    state_ = options_.startInMenu ? State::Title : State::Playing;
    platform_->setCursorCaptured(state_ == State::Playing);
    lastTime_ = platform_->timeSeconds();
    LOG_INFO("game ready: preset=%s render scale=%.2f", settings_.presetName(), settings_.renderScale);
    return true;
}

void Game::shutdown() {
    ui_.shutdown();
    level_.destroy();
    materials_.destroy();
    renderer_.shutdown();
}

void Game::startNewGame() {
    level_.doors()[0].open = false;
    level_.doors()[0].targetAngle = level_.doors()[0].baseAngle;
    player_.spawn(level_.spawnPosition(), level_.spawnYaw());
    bannerTimer_ = 5.0f;
    reading_ = false;
    target_ = Target::None;
}

void Game::applySettings(bool reloadTextures) {
    if (reloadTextures) {
        materials_.destroy();
        materials_.build(settings_.textureSize(), settings_.preset);
    }
    renderer_.resize(platform_->width(), platform_->height(), settings_.renderScale);
    PlayerConfig& pc = player_.config();
    pc.mouseSensitivity = settings_.mouseRadiansPerPixel();
    pc.fov = settings_.fov;
    pc.sprintFov = settings_.fov + 5.0f;
    pc.invertY = settings_.invertY;
    settings_.save("configs/settings.cfg");
    settings_.save("settings.cfg");
}

void Game::handleGlobalKeys() {
    const InputState& in = platform_->input();
    if (in.keyPressed(KEY_F11)) {
        settings_.fullscreen = !settings_.fullscreen;
        platform_->applyVideoMode(settings_.width, settings_.height, settings_.fullscreen, settings_.vsync);
    }
    if (in.keyPressed(KEY_ESCAPE)) {
        if (state_ == State::Playing) {
            if (reading_) reading_ = false;
            else { state_ = State::Paused; platform_->setCursorCaptured(false); }
        } else if (state_ == State::Paused) {
            state_ = State::Playing;
            platform_->setCursorCaptured(true);
        } else if (state_ == State::Settings) {
            state_ = settingsReturn_;
            if (state_ == State::Playing) platform_->setCursorCaptured(true);
        }
    }
    if (in.keyPressed(KEY_E) && state_ == State::Playing && !reading_) {
        if (target_ == Target::Door && targetIndex_ >= 0) {
            Door& d = level_.doors()[targetIndex_];
            if (!d.locked) {
                d.open = !d.open;
                d.targetAngle = d.baseAngle + (d.open ? d.openSign * glm::radians(100.0f) : 0.0f);
            }
        } else if (target_ == Target::Inspect && targetIndex_ >= 0) {
            Inspectable& ins = level_.inspectables()[targetIndex_];
            reading_ = true;
            readingTitle_ = ins.title;
            readingBody_ = ins.body;
            ins.read = true;
        }
    }
    if (reading_ && (in.mouseClicked(MOUSE_LEFT) || in.keyPressed(KEY_ENTER) || in.keyPressed(KEY_SPACE))) {
        reading_ = false;
    }
}

void Game::updateSimulation(float dt) {
    const InputState& in = platform_->input();
    bool inputEnabled = (state_ == State::Playing) && !reading_;
    player_.update(dt, in, level_.collision(), inputEnabled);
    level_.update(dt, (float)platform_->timeSeconds(), player_.position());
    updateInteraction();
}

void Game::updateInteraction() {
    if (state_ != State::Playing || reading_) { target_ = Target::None; targetIndex_ = -1; return; }
    RayHit hit = level_.collision().raycast(player_.eyePosition(), player_.forward(), 2.9f);
    target_ = Target::None;
    targetIndex_ = -1;
    if (!hit.hit) return;
    targetDistance_ = hit.distance;
    for (size_t i = 0; i < level_.doors().size(); i++) {
        if (level_.doors()[i].collisionIndex == hit.boxIndex) {
            target_ = Target::Door;
            targetIndex_ = (int)i;
            return;
        }
    }
    for (size_t i = 0; i < level_.inspectables().size(); i++) {
        if (level_.inspectables()[i].collisionIndex == hit.boxIndex) {
            target_ = Target::Inspect;
            targetIndex_ = (int)i;
            return;
        }
    }
}

void Game::renderScene(const glm::mat4& view, const glm::mat4& proj, const glm::vec3& eye,
                       const glm::vec3& cameraPos) {
    FogSettings fog;
    fog.color = glm::vec3(0.085f, 0.078f, 0.058f);
    fog.density = settings_.fogDensity();
    renderer_.beginScene(view, proj, cameraPos, fog, settings_.ambient());
    renderer_.setLights(level_.lights());
    level_.draw(renderer_, materials_);
    renderer_.endScene();
    (void)eye;
}

void Game::renderFrame(bool drawUI) {
    int w = platform_->width();
    int h = platform_->height();
    float aspect = (float)w / (float)std::max(1, h);

    glm::vec3 eye;
    glm::vec3 forward;
    float fov;

    if (state_ == State::Title) {
        menuCamTime_ += 1.0f / 60.0f;
        eye = glm::vec3(-15.5f + 2.2f * std::sin(menuCamTime_ * 0.05f), 1.63f,
                        0.45f * std::sin(menuCamTime_ * 0.11f));
        float yaw = 0.05f + 0.22f * std::sin(menuCamTime_ * 0.07f);
        forward = glm::vec3(std::cos(yaw), -0.02f, std::sin(yaw));
        fov = settings_.fov;
    } else {
        eye = player_.eyePosition();
        forward = player_.forward();
        fov = player_.fov();
    }

    glm::mat4 view = glm::lookAt(eye, eye + forward, glm::vec3(0, 1, 0));
    if (state_ != State::Title) view = player_.viewMatrix();
    glm::mat4 proj = glm::perspective(glm::radians(fov), aspect, 0.045f, 120.0f);

    renderScene(view, proj, eye, eye);
    renderer_.present();

    if (!drawUI) return;

    if (platform_->isHeadless()) renderer_.bindTarget();
    ui_.begin(w, h, platform_->input());
    if (state_ == State::Title) drawTitle();
    else {
        drawHUD();
        if (state_ == State::Paused) drawPause();
        if (state_ == State::Settings) drawSettings();
        if (reading_) {
            Rect panel{w * 0.5f - 320.0f, h * 0.5f - 170.0f, 640.0f, 340.0f};
            ui_.rect(panel, glm::vec4(0.03f, 0.028f, 0.024f, 0.96f));
            ui_.rectOutline(panel, glm::vec4(0.45f, 0.40f, 0.30f, 0.9f), 1.0f);
            ui_.text(w * 0.5f, panel.y + 26.0f, 22.0f, kAmber, readingTitle_, ALIGN_CENTER);
            float ty = panel.y + 72.0f;
            size_t start = 0;
            while (start <= readingBody_.size()) {
                size_t nl = readingBody_.find('\n', start);
                std::string line = readingBody_.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
                ui_.text(panel.x + 40.0f, ty, 17.0f, kInk, line);
                ty += 24.0f;
                if (nl == std::string::npos) break;
                start = nl + 1;
            }
            ui_.text(w * 0.5f, panel.y + panel.h - 34.0f, 14.0f, kDim, "CLICK OR PRESS ESC TO CLOSE", ALIGN_CENTER);
        }
    }
    ui_.end();
    if (platform_->isHeadless()) glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Game::drawHUD() {
    float w = (float)ui_.screenWidth();
    float h = (float)ui_.screenHeight();

    // Crosshair: a single small dot, opened up when something is in reach.
    float cx = w * 0.5f, cy = h * 0.5f;
    if (target_ == Target::None) {
        ui_.rect({cx - 1.0f, cy - 1.0f, 2.0f, 2.0f}, glm::vec4(0.92f, 0.90f, 0.82f, 0.65f));
    } else {
        glm::vec4 c(0.95f, 0.88f, 0.66f, 0.95f);
        ui_.rect({cx - 1.5f, cy - 1.5f, 3.0f, 3.0f}, c);
        ui_.rect({cx - 11.0f, cy - 1.0f, 6.0f, 2.0f}, c);
        ui_.rect({cx + 5.0f, cy - 1.0f, 6.0f, 2.0f}, c);
        ui_.rect({cx - 1.0f, cy - 11.0f, 2.0f, 6.0f}, c);
        ui_.rect({cx - 1.0f, cy + 5.0f, 2.0f, 6.0f}, c);

        std::string prompt;
        if (target_ == Target::Door) {
            Door& d = level_.doors()[targetIndex_];
            prompt = std::string("[E] ") + (d.open ? "CLOSE" : "OPEN") + " " + d.name;
        } else if (target_ == Target::Inspect) {
            prompt = std::string("[E] ") + level_.inspectables()[targetIndex_].prompt;
        }
        float tw = ui_.textWidth(15.0f, prompt);
        ui_.rect({cx - tw * 0.5f - 12.0f, cy + 42.0f, tw + 24.0f, 26.0f}, glm::vec4(0.03f, 0.03f, 0.025f, 0.65f));
        ui_.text(cx, cy + 46.0f, 15.0f, glm::vec4(0.95f, 0.91f, 0.80f, 0.98f), prompt, ALIGN_CENTER);
    }

    // Stamina, only when it matters.
    if (player_.stamina01() < 0.995f) {
        float barW = 190.0f, barH = 4.0f;
        float x = w * 0.5f - barW * 0.5f, y = h - 42.0f;
        ui_.rect({x, y, barW, barH}, glm::vec4(0.10f, 0.10f, 0.09f, 0.75f));
        glm::vec4 col = player_.exhausted() ? glm::vec4(0.75f, 0.28f, 0.22f, 0.95f)
                                            : glm::vec4(0.80f, 0.72f, 0.44f, 0.95f);
        ui_.rect({x, y, barW * player_.stamina01(), barH}, col);
    }

    // Level banner on first entry.
    if (bannerTimer_ > 0.0f) {
        float alpha = std::min(1.0f, bannerTimer_ * 0.8f);
        ui_.text(w * 0.5f, h * 0.30f, 30.0f, glm::vec4(0.90f, 0.86f, 0.72f, alpha), "LEVEL 0", ALIGN_CENTER);
        ui_.text(w * 0.5f, h * 0.30f + 40.0f, 14.0f,
                 glm::vec4(0.70f, 0.67f, 0.56f, alpha * 0.9f), "THE LOBBY", ALIGN_CENTER);
    }

    if (settings_.showDebug) {
        char buf[512];
        const FrameStats& st = renderer_.stats();
        std::snprintf(buf, sizeof(buf),
                      "%.1f fps  %.2f ms  draws %d  tris %d  lights %d/%d\npos %.2f %.2f %.2f  yaw %.1f  %s\n"
                      "preset %s  render %dx%d",
                      1000.0f / std::max(0.01f, frameMsSmoothed_), frameMsSmoothed_, st.drawCalls, st.triangles,
                      st.lightsActive, st.lightsSubmitted, player_.position().x, player_.position().y,
                      player_.position().z, glm::degrees(player_.yaw()), player_.grounded() ? "ground" : "air",
                      settings_.presetName(), renderer_.internalWidth(), renderer_.internalHeight());
        float y = 18.0f;
        std::string text(buf);
        size_t start = 0;
        while (start <= text.size()) {
            size_t nl = text.find('\n', start);
            ui_.text(18.0f, y, 14.0f, glm::vec4(0.75f, 0.85f, 0.70f, 0.9f),
                     text.substr(start, nl == std::string::npos ? std::string::npos : nl - start));
            y += 18.0f;
            if (nl == std::string::npos) break;
            start = nl + 1;
        }
    }
}

void Game::drawTitle() {
    float w = (float)ui_.screenWidth();
    float h = (float)ui_.screenHeight();

    ui_.rectGradientV({0, 0, w, h}, glm::vec4(0.02f, 0.018f, 0.012f, 0.72f),
                      glm::vec4(0.02f, 0.018f, 0.012f, 0.55f));

    ui_.text(w * 0.5f, h * 0.24f, 58.0f, glm::vec4(0.93f, 0.89f, 0.74f, 1.0f), "THE BACKROOMS", ALIGN_CENTER);
    ui_.text(w * 0.5f, h * 0.24f + 74.0f, 22.0f, glm::vec4(0.75f, 0.70f, 0.52f, 0.95f), "LEVEL 0  -  THE LOBBY",
             ALIGN_CENTER);
    ui_.rect({w * 0.5f - 120.0f, h * 0.24f + 112.0f, 240.0f, 1.0f}, glm::vec4(0.55f, 0.48f, 0.30f, 0.7f));

    float bw = 300.0f, bh = 44.0f;
    float bx = w * 0.5f - bw * 0.5f;
    float by = h * 0.46f;

    if (ui_.button(1, {bx, by, bw, bh}, "ENTER LEVEL 0", 18.0f, true)) {
        state_ = State::Playing;
        platform_->setCursorCaptured(true);
        startNewGame();
    }
    if (ui_.button(2, {bx, by + bh + 10.0f, bw, bh}, "SETTINGS", 18.0f)) {
        settingsReturn_ = State::Title;
        state_ = State::Settings;
    }
    if (ui_.button(3, {bx, by + (bh + 10.0f) * 2.0f, bw, bh}, "QUIT", 18.0f)) {
        platform_->requestClose();
    }

    ui_.text(w * 0.5f, h - 92.0f, 13.0f, glm::vec4(0.58f, 0.56f, 0.48f, 0.9f),
             "WASD MOVE   MOUSE LOOK   SHIFT SPRINT   CTRL CROUCH   ALT SLOW   E INTERACT   ESC PAUSE   F3 DEBUG",
             ALIGN_CENTER);
    ui_.text(w - 18.0f, h - 26.0f, 11.0f, glm::vec4(0.42f, 0.41f, 0.35f, 0.85f), "BUILD 0.2.0", ALIGN_RIGHT);
    ui_.drawCursor(glm::vec4(0.95f, 0.92f, 0.80f, 1.0f));
}

void Game::drawPause() {
    float w = (float)ui_.screenWidth();
    float h = (float)ui_.screenHeight();
    ui_.rect({0, 0, w, h}, glm::vec4(0.0f, 0.0f, 0.0f, 0.45f));

    float pw = 380.0f, ph = 300.0f;
    Rect panel{w * 0.5f - pw * 0.5f, h * 0.5f - ph * 0.5f, pw, ph};
    ui_.rect(panel, kPanel);
    ui_.rectOutline(panel, glm::vec4(0.45f, 0.40f, 0.30f, 0.9f), 1.0f);
    ui_.text(panel.x + pw * 0.5f, panel.y + 22.0f, 20.0f, kAmber, "PAUSED", ALIGN_CENTER);

    float bx = panel.x + 40.0f, bw = pw - 80.0f, bh = 40.0f, by = panel.y + 66.0f;
    if (ui_.button(10, {bx, by, bw, bh}, "RESUME", 17.0f, true)) {
        state_ = State::Playing;
        platform_->setCursorCaptured(true);
    }
    if (ui_.button(11, {bx, by + bh + 8.0f, bw, bh}, "SETTINGS", 17.0f)) {
        settingsReturn_ = State::Paused;
        state_ = State::Settings;
    }
    if (ui_.button(12, {bx, by + (bh + 8.0f) * 2.0f, bw, bh}, "RESTART LEVEL", 17.0f)) {
        startNewGame();
        state_ = State::Playing;
        platform_->setCursorCaptured(true);
    }
    if (ui_.button(13, {bx, by + (bh + 8.0f) * 3.0f, bw, bh}, "MAIN MENU", 17.0f)) {
        state_ = State::Title;
        platform_->setCursorCaptured(false);
    }
    ui_.drawCursor(glm::vec4(0.95f, 0.92f, 0.80f, 1.0f));
}

void Game::drawSettings() {
    float w = (float)ui_.screenWidth();
    float h = (float)ui_.screenHeight();
    ui_.rect({0, 0, w, h}, glm::vec4(0.0f, 0.0f, 0.0f, 0.55f));

    float pw = std::min(720.0f, w - 80.0f);
    float ph = std::min(560.0f, h - 60.0f);
    Rect panel{w * 0.5f - pw * 0.5f, h * 0.5f - ph * 0.5f, pw, ph};
    ui_.rect(panel, kPanel);
    ui_.rectOutline(panel, glm::vec4(0.45f, 0.40f, 0.30f, 0.9f), 1.0f);
    ui_.text(panel.x + 28.0f, panel.y + 18.0f, 20.0f, kAmber, "SETTINGS");

    float x = panel.x + 24.0f;
    float cw = pw - 48.0f;
    float y = panel.y + 62.0f;
    float rowH = 30.0f;
    char value[64];

    std::snprintf(value, sizeof(value), "%.1f", settings_.sensitivity);
    ui_.slider(20, {x, y, cw, rowH}, "MOUSE SENSITIVITY", settings_.sensitivity, 0.4f, 8.0f, value);
    y += rowH + 4.0f;
    std::snprintf(value, sizeof(value), "%.0f", settings_.fov);
    ui_.slider(21, {x, y, cw, rowH}, "FIELD OF VIEW", settings_.fov, 60.0f, 100.0f, value);
    y += rowH + 4.0f;
    std::snprintf(value, sizeof(value), "%.0f%%", settings_.renderScale * 100.0f);
    ui_.slider(22, {x, y, cw, rowH}, "RENDER SCALE", settings_.renderScale, 0.5f, 1.0f, value);
    y += rowH + 4.0f;
    std::snprintf(value, sizeof(value), "%.0f%%", settings_.masterVolume * 100.0f);
    ui_.slider(23, {x, y, cw, rowH}, "MASTER VOLUME", settings_.masterVolume, 0.0f, 1.0f, value);
    y += rowH + 10.0f;

    ui_.toggle(24, {x, y, cw * 0.48f, rowH}, "INVERT MOUSE Y", settings_.invertY);
    ui_.toggle(25, {x + cw * 0.52f, y, cw * 0.48f, rowH}, "FULLSCREEN", settings_.fullscreen);
    y += rowH + 4.0f;
    ui_.toggle(26, {x, y, cw * 0.48f, rowH}, "VSYNC", settings_.vsync);
    ui_.toggle(27, {x + cw * 0.52f, y, cw * 0.48f, rowH}, "DEBUG OVERLAY (F3)", settings_.showDebug);
    y += rowH + 12.0f;

    ui_.text(x, y, 14.0f, kDim, "QUALITY PRESET");
    y += 22.0f;
    float bwid = (cw - 16.0f) / 3.0f;
    const char* presets[] = {"LOW", "MEDIUM", "HIGH"};
    for (int i = 0; i < 3; i++) {
        if (ui_.button(30 + i, {x + i * (bwid + 8.0f), y, bwid, 34.0f}, presets[i], 15.0f,
                       settings_.preset == i)) {
            settings_.preset = i;
            applySettings(true);
        }
    }
    y += 44.0f;

    ui_.text(x, y, 14.0f, kDim, "RESOLUTION (windowed)");
    y += 22.0f;
    for (int i = 0; i < kResolutionCount; i++) {
        float bw = (cw - 4.0f * 6.0f) / kResolutionCount;
        bool active = settings_.width == kResolutions[i][0] && settings_.height == kResolutions[i][1];
        if (ui_.button(40 + i, {x + i * (bw + 6.0f), y, bw, 32.0f}, kResolutionLabels[i], 12.5f, active)) {
            settings_.width = kResolutions[i][0];
            settings_.height = kResolutions[i][1];
            platform_->applyVideoMode(settings_.width, settings_.height, settings_.fullscreen, settings_.vsync);
        }
    }

    float by = panel.y + ph - 54.0f;
    if (ui_.button(50, {panel.x + pw - 200.0f, by, 176.0f, 38.0f}, "BACK", 17.0f, true)) {
        applySettings(false);
        state_ = settingsReturn_;
        if (state_ == State::Playing) platform_->setCursorCaptured(true);
    }
    ui_.text(panel.x + 24.0f, by + 10.0f, 13.0f, kDim, "SETTINGS APPLY IMMEDIATELY AND ARE SAVED");
    ui_.drawCursor(glm::vec4(0.95f, 0.92f, 0.80f, 1.0f));
}

void Game::run() {
    while (!platform_->shouldClose()) {
        platform_->pollEvents();
        double now = platform_->timeSeconds();
        float dt = (float)std::min(0.1, std::max(0.0, now - lastTime_));
        lastTime_ = now;

        handleGlobalKeys();
        if (state_ == State::Playing) {
            accumulator_ += dt;
            int steps = 0;
            while (accumulator_ >= 1.0 / 120.0 && steps < 8) {
                updateSimulation(1.0f / 120.0f);
                accumulator_ -= 1.0 / 120.0;
                steps++;
            }
        } else {
            level_.update(dt, (float)now, player_.position());
        }
        if (bannerTimer_ > 0.0f) bannerTimer_ -= dt;

        renderFrame(true);
        platform_->swapBuffers();
        glFinish();
        double frameEnd = platform_->timeSeconds();
        float frameMs = (float)((frameEnd - now) * 1000.0);
        frameMsSmoothed_ = frameMsSmoothed_ * 0.9f + frameMs * 0.1f;
        frameCount_++;
    }
}

void Game::runBenchmark(int frames) {
    LOG_INFO("benchmark: %d frames, %s preset, window %dx%d, internal %dx%d", frames,
             settings_.presetName(), platform_->width(), platform_->height(), renderer_.internalWidth(),
             renderer_.internalHeight());
    state_ = State::Playing;
    startNewGame();
    bannerTimer_ = 0.0f;
    benchFrameMs_.clear();
    benchFrameMs_.reserve((size_t)frames);

    for (int i = 0; i < frames; i++) {
        platform_->pollEvents();
        auto start = std::chrono::steady_clock::now();

        // Scripted path: walk, sprint, strafe, crouch, turn.
        InputState scripted;
        float t = (float)i / 60.0f;
        if (t < 4.0f) scripted.down[KEY_W] = true;
        else if (t < 8.0f) { scripted.down[KEY_W] = true; scripted.down[KEY_LEFT_SHIFT] = true; }
        else if (t < 10.0f) { scripted.down[KEY_W] = true; scripted.down[KEY_D] = true; }
        else if (t < 12.0f) { scripted.down[KEY_W] = true; scripted.down[KEY_LEFT_CONTROL] = true; }
        else scripted.down[KEY_W] = true;
        scripted.mouseDX = 0.6f;

        player_.update(1.0f / 60.0f, scripted, level_.collision(), true);
        level_.update(1.0f / 60.0f, t, player_.position());
        updateInteraction();

        renderFrame(false);
        platform_->swapBuffers();
        glFinish();
        auto end = std::chrono::steady_clock::now();
        benchFrameMs_.push_back((float)std::chrono::duration<double, std::milli>(end - start).count());
    }

    std::vector<float> sorted = benchFrameMs_;
    std::sort(sorted.begin(), sorted.end());
    auto percentile = [&](float p) {
        if (sorted.empty()) return 0.0f;
        size_t idx = (size_t)std::min((float)sorted.size() - 1, p * (float)sorted.size());
        return sorted[idx];
    };
    float sum = 0.0f;
    for (float v : benchFrameMs_) sum += v;
    float avg = sum / std::max<size_t>(1, benchFrameMs_.size());

    char line[512];
    std::snprintf(line, sizeof(line),
                  "BENCHMARK %s preset %dx%d internal %dx%d: frames=%zu avg=%.2f ms (%.1f fps) "
                  "min=%.2f p50=%.2f p95=%.2f max=%.2f ms",
                  settings_.presetName(), platform_->width(), platform_->height(), renderer_.internalWidth(),
                  renderer_.internalHeight(), benchFrameMs_.size(), avg, 1000.0f / std::max(0.01f, avg),
                  sorted.front(), percentile(0.5f), percentile(0.95f), sorted.back());
    LOG_INFO("%s", line);

    FILE* f = std::fopen("benchmark.txt", "w");
    if (f) {
        std::fprintf(f, "%s\n", line);
        std::fprintf(f, "renderer: %s\n", (const char*)glGetString(GL_RENDERER));
        std::fprintf(f, "version: %s\n", (const char*)glGetString(GL_VERSION));
        std::fprintf(f, "frame_ms\n");
        for (float v : benchFrameMs_) std::fprintf(f, "%.3f\n", v);
        std::fclose(f);
    }
}

void Game::saveScreenshot(const std::string& path) {
    std::vector<uint8_t> pixels;
    int w = 0, h = 0;
    if (!renderer_.capture(pixels, w, h)) return;
    // GL origin is bottom-left; flip for the PNG.
    std::vector<uint8_t> flipped((size_t)w * h * 4);
    for (int y = 0; y < h; y++) {
        std::memcpy(&flipped[(size_t)y * w * 4], &pixels[(size_t)(h - 1 - y) * w * 4], (size_t)w * 4);
    }
    stbi_write_png(path.c_str(), w, h, 4, flipped.data(), w * 4);
    LOG_INFO("screenshot %s (%dx%d)", path.c_str(), w, h);
}

void Game::runShotCapture(const std::string& dir) {
    struct Shot {
        const char* name;
        glm::vec3 pos;
        float yaw;
        float pitch;
    };
    const Shot shots[] = {
        {"01-corridor", glm::vec3(-15.0f, 1.63f, 0.0f), 0.0f, 0.0f},
        {"02-ceiling", glm::vec3(-8.0f, 1.63f, 0.0f), 0.0f, 0.75f},
        {"03-wall", glm::vec3(-2.0f, 1.63f, 0.9f), 1.5708f, -0.05f},
        {"04-bigroom", glm::vec3(8.0f, 1.63f, 3.0f), 0.9f, -0.02f},
        {"05-door", glm::vec3(15.6f, 1.63f, 0.0f), 0.0f, 0.0f},
        {"06-note", glm::vec3(15.2f, 1.5f, 8.0f), 0.35f, -0.12f},
        {"07-northcorr", glm::vec3(14.7f, 1.63f, 4.0f), 1.5708f, 0.0f},
        {"08-roomfloor", glm::vec3(6.0f, 1.63f, 5.0f), 2.4f, -0.55f},
    };
    for (const Shot& s : shots) {
        player_.spawn(s.pos, s.yaw);
        // Spawn takes an eye-relative position; keep the shot pose explicit.
        glm::mat4 view = glm::lookAt(s.pos, s.pos + glm::vec3(std::cos(s.yaw) * std::cos(s.pitch),
                                                             std::sin(s.pitch),
                                                             std::sin(s.yaw) * std::cos(s.pitch)),
                                    glm::vec3(0, 1, 0));
        glm::mat4 proj = glm::perspective(glm::radians(settings_.fov),
                                          (float)platform_->width() / (float)platform_->height(), 0.045f, 120.0f);
        level_.update(0.016f, 3.0f, s.pos);
        renderScene(view, proj, s.pos, s.pos);
        std::string path = dir + "/" + s.name + ".png";
        saveScreenshot(path);
    }
    // UI screens, rendered into the same target so the harness can capture them.
    auto captureUI = [&](const char* name, State state) {
        state_ = state;
        renderFrame(true);
        std::string path = dir + "/" + name + ".png";
        saveScreenshot(path);
    };
    state_ = State::Playing;
    startNewGame();
    bannerTimer_ = 0.0f;
    player_.spawn(glm::vec3(-4.0f, 0.0f, 0.0f), 0.0f);
    captureUI("10-hud", State::Playing);
    captureUI("11-pause", State::Paused);
    settingsReturn_ = State::Title;
    captureUI("12-settings", State::Settings);
    reading_ = true;
    readingTitle_ = level_.inspectables()[0].title;
    readingBody_ = level_.inspectables()[0].body;
    captureUI("13-note", State::Playing);
    reading_ = false;
    captureUI("14-title", State::Title);
    LOG_INFO("shot capture complete");
}

// ---------------------------------------------------------------------------
// Headless self test: drives the real controller through the real collision
// world and checks the numbers a player would feel. Run before every build.
// ---------------------------------------------------------------------------
namespace {
int g_selfTestFailures = 0;
void check(const char* name, bool ok, const char* detail) {
    if (!ok) g_selfTestFailures++;
    LOG_INFO("SELFTEST %-26s %s  %s", name, ok ? "PASS" : "FAIL", detail ? detail : "");
}
} // namespace

int Game::runSelfTest() {
    g_selfTestFailures = 0;
    state_ = State::Playing;
    char detail[256];
    auto step = [&](float seconds, const InputState& in) {
        int steps = (int)(seconds * 120.0f);
        for (int i = 0; i < steps; i++) {
            player_.update(1.0f / 120.0f, in, level_.collision(), true);
            level_.update(1.0f / 120.0f, (float)i / 120.0f, player_.position());
        }
    };

    startNewGame();
    glm::vec3 p0 = player_.position();
    std::snprintf(detail, sizeof(detail), "pos=(%.2f,%.2f,%.2f) eye=%.2f grounded=%d", p0.x, p0.y, p0.z,
                  player_.eyePosition().y, player_.grounded() ? 1 : 0);
    check("spawn_on_floor", player_.grounded() && std::fabs(player_.eyePosition().y - 1.63f) < 0.02f, detail);

    InputState walk; walk.down[KEY_W] = true;
    step(3.0f, walk);
    glm::vec3 p1 = player_.position();
    std::snprintf(detail, sizeof(detail), "x %.2f -> %.2f, y=%.3f", p0.x, p1.x, p1.y);
    check("walk_forward", p1.x - p0.x > 4.0f && std::fabs(p1.y) < 0.01f, detail);

    player_.spawn(glm::vec3(16.5f, 0.0f, 0.0f), 0.0f);
    InputState forward; forward.down[KEY_W] = true;
    step(3.0f, forward);
    glm::vec3 p2 = player_.position();
    std::snprintf(detail, sizeof(detail), "x=%.3f (door plane 17.9, radius 0.30)", p2.x);
    check("wall_collision", p2.x < 17.65f && p2.x > 17.2f, detail);

    player_.spawn(glm::vec3(-15.0f, 0.0f, 0.0f), 0.0f);
    InputState crouch; crouch.down[KEY_C] = true;
    step(1.0f, crouch);
    float crouchEye = player_.eyePosition().y;
    step(1.2f, InputState{});
    float standEye = player_.eyePosition().y;
    std::snprintf(detail, sizeof(detail), "crouch eye=%.2f stand eye=%.2f", crouchEye, standEye);
    check("crouch_transition", crouchEye < 1.20f && standEye > 1.55f, detail);

    player_.spawn(glm::vec3(-15.0f, 0.0f, 0.0f), 0.0f);
    InputState sprint; sprint.down[KEY_W] = true; sprint.down[KEY_LEFT_SHIFT] = true;
    float peakSpeed = 0.0f;
    for (int i = 0; i < 120; i++) {
        player_.update(1.0f / 120.0f, sprint, level_.collision(), true);
        peakSpeed = std::max(peakSpeed, player_.speed());
    }
    std::snprintf(detail, sizeof(detail), "peak %.2f m/s, stamina %.2f", peakSpeed, player_.stamina01());
    check("sprint_speed", peakSpeed > 3.6f && player_.stamina01() < 0.95f, detail);

    player_.spawn(glm::vec3(-17.0f, 0.0f, 0.0f), 0.0f);
    for (int i = 0; i < 900; i++) player_.update(1.0f / 120.0f, sprint, level_.collision(), true);
    std::snprintf(detail, sizeof(detail), "stamina %.2f exhausted=%d speed %.2f", player_.stamina01(),
                  player_.exhausted() ? 1 : 0, player_.speed());
    check("stamina_exhaustion", player_.exhausted() && !player_.sprinting(), detail);

    int penetrations = 0;
    for (int a = 0; a < 16; a++) {
        player_.spawn(glm::vec3(0.0f, 0.0f, 0.0f), (float)a * 0.3927f);
        InputState run; run.down[KEY_W] = true; run.down[KEY_LEFT_SHIFT] = true;
        step(2.0f, run);
        glm::vec3 p = player_.position();
        if (level_.collision().overlapsAnything(p, 0.25f, 1.7f)) penetrations++;
        if (!(p.x == p.x) || !(p.y == p.y) || !(p.z == p.z)) penetrations++;
    }
    std::snprintf(detail, sizeof(detail), "%d/16 headings ended inside geometry", penetrations);
    check("collision_all_headings", penetrations == 0, detail);

    startNewGame();
    Door& door = level_.doors()[0];
    player_.spawn(glm::vec3(16.8f, 0.0f, 0.0f), 0.0f);
    bool found = false;
    for (int i = 0; i < 10; i++) {
        updateInteraction();
        found = (target_ == Target::Door && targetIndex_ == 0);
        if (found) break;
        player_.update(1.0f / 120.0f, InputState{}, level_.collision(), true);
    }
    door.open = true;
    door.targetAngle = door.baseAngle + door.openSign * glm::radians(100.0f);
    for (int i = 0; i < 180; i++) level_.update(1.0f / 120.0f, (float)i / 120.0f, player_.position());
    bool swung = std::fabs(door.angle - door.baseAngle) > glm::radians(80.0f);
    bool clear = !level_.collision().overlapsAnything(glm::vec3(17.3f, 0.0f, 0.0f), 0.25f, 1.7f);
    std::snprintf(detail, sizeof(detail), "ray hit=%d swung=%.0f deg doorway clear=%d", found ? 1 : 0,
                  glm::degrees(std::fabs(door.angle - door.baseAngle)), clear ? 1 : 0);
    check("door_interaction", found && swung && clear, detail);

    player_.spawn(level_.spawnPosition(), level_.spawnYaw());
    bool sane = true;
    InputState mixed; mixed.down[KEY_W] = true; mixed.down[KEY_A] = true; mixed.mouseDX = 2.0f;
    for (int i = 0; i < 240; i++) {
        player_.update(1.0f / 120.0f, mixed, level_.collision(), true);
        glm::vec3 eye = player_.eyePosition();
        if (!(eye.x == eye.x) || !(eye.y == eye.y) || !(eye.z == eye.z)) sane = false;
        if (eye.y < player_.position().y + 0.8f) sane = false;
    }
    std::snprintf(detail, sizeof(detail), "eye=(%.2f,%.2f,%.2f)", player_.eyePosition().x,
                  player_.eyePosition().y, player_.eyePosition().z);
    check("camera_sane", sane, detail);

    std::vector<float> ms;
    for (int i = 0; i < 120; i++) {
        auto t0 = std::chrono::steady_clock::now();
        renderFrame(false);
        glFinish();
        ms.push_back((float)std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
    }
    std::sort(ms.begin(), ms.end());
    float avg = 0.0f;
    for (float v : ms) avg += v;
    avg /= (float)ms.size();
    std::snprintf(detail, sizeof(detail), "avg %.2f ms (%.1f fps) p95 %.2f ms", avg, 1000.0f / avg,
                  ms[(size_t)(ms.size() * 0.95f)]);
    LOG_INFO("SELFTEST %-26s INFO  %s", "frame_time", detail);

    LOG_INFO("SELFTEST summary: %d failure(s)", g_selfTestFailures);
    return g_selfTestFailures;
}
