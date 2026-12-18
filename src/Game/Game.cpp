#include "Game.h"
#include "../Core/Log.h"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstring>
#include <sys/stat.h>
#ifdef _WIN32
#include <windows.h>
#endif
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
constexpr const char* kBuildVersion = "0.2.1";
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

    // Audio: real recordings from the audio folder beside the executable.
    if (!headless_) {
        audio_.init();
        if (audio_.available()) {
            const char* soft[] = {"step_cloth1", "step_cloth2", "step_cloth3", "step_cloth4",
                                  "step_lth1", "step_lth2", "step_lth33", "step_lth4"};
            const char* hard[] = {"01-footstep_0", "02-footstep", "03-footstep", "04-footstep"};
            for (const char* n : soft) {
                int id = audio_.load(std::string("audio/") + n + ".wav");
                if (id < 0) id = audio_.load(std::string("../assets/audio/") + n + ".wav");
                if (id < 0) id = audio_.load(std::string(BACKROOMS_ASSET_DIR) + "/audio/" + n + ".wav");
                if (id >= 0) stepSounds_.push_back(id);
            }
            for (const char* n : hard) {
                int id = audio_.load(std::string("audio/") + n + ".wav");
                if (id < 0) id = audio_.load(std::string("../assets/audio/") + n + ".wav");
                if (id < 0) id = audio_.load(std::string(BACKROOMS_ASSET_DIR) + "/audio/" + n + ".wav");
                if (id >= 0) stepSoundsHard_.push_back(id);
            }
            LOG_INFO("audio: %d footsteps loaded", (int)stepSounds_.size());
            int roomTone = audio_.load("audio/ambience_roomtone.wav");
            if (roomTone < 0) roomTone = audio_.load("../assets/audio/ambience_roomtone.wav");
            if (roomTone < 0) roomTone = audio_.load(std::string(BACKROOMS_ASSET_DIR) + "/audio/ambience_roomtone.wav");
            if (roomTone >= 0) audio_.startLoop(roomTone, 0.16f);
            doorSound_ = audio_.load("audio/door_creak.wav");
            if (doorSound_ < 0) doorSound_ = audio_.load(std::string(BACKROOMS_ASSET_DIR) + "/audio/door_creak.wav");
            buzzSound_ = audio_.load("audio/light_buzz.wav");
            if (buzzSound_ < 0) buzzSound_ = audio_.load(std::string(BACKROOMS_ASSET_DIR) + "/audio/light_buzz.wav");
            if (buzzSound_ >= 0) audio_.startBuzz(buzzSound_, 0.0f);
            dripSound_ = audio_.load("audio/water_drip.wav");
            if (dripSound_ < 0) dripSound_ = audio_.load(std::string(BACKROOMS_ASSET_DIR) + "/audio/water_drip.wav");
            player_.onFootstep = [this](float speed01, bool crouched) {
                bool hard = level_.surfaceAt(player_.position()) == 1;
                const std::vector<int>& set = (hard && !stepSoundsHard_.empty()) ? stepSoundsHard_ : stepSounds_;
                if (set.empty()) return;
                int pick = (int)(footstepCursor_++ % set.size());
                float gain = (crouched ? 0.16f : 0.30f) * (0.55f + 0.45f * speed01);
                float pitch = (hard ? 0.98f : 0.92f) + 0.16f * (float)(footstepCursor_ % 7) / 7.0f;
                audio_.playAt(set[(size_t)pick], glm::vec3(0.0f), gain, pitch, true);
            };
        }
    }
    bool levelOk = false;
    if (options_.fixedLevel) {
        levelOk = level_.build(materials_, options_.seed);
    } else {
        levelOk = level_.buildProcedural(materials_, options_.seed);
        if (!levelOk) {
            LOG_WARN("procedural generation failed, falling back to the fixed test layout");
            levelOk = level_.build(materials_, options_.seed);
        }
    }
    if (!levelOk) {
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

bool Game::saveExists() const {
    std::FILE* f = std::fopen(savePath().c_str(), "rb");
    if (!f) return false;
    std::fclose(f);
    return true;
}

bool Game::saveGame(const std::string& path) {
#ifdef _WIN32
    CreateDirectoryA("save", nullptr);
#else
    mkdir("save", 0755);
#endif
    std::FILE* f = std::fopen(path.c_str(), "w");
    if (!f) {
        LOG_WARN("save: could not open %s for writing", path.c_str());
        return false;
    }
    glm::vec3 p = player_.position();
    std::fprintf(f, "# THE BACKROOMS: LEVEL 0 - save\n");
    std::fprintf(f, "seed=%d\n", options_.seed);
    std::fprintf(f, "fixed=%d\n", level_.isProcedural() ? 0 : 1);
    std::fprintf(f, "pos=%.3f,%.3f,%.3f\n", p.x, p.y, p.z);
    std::fprintf(f, "yaw=%.4f\n", player_.yaw());
    std::fprintf(f, "pitch=%.4f\n", player_.pitch());
    std::fprintf(f, "stamina=%.3f\n", player_.stamina01());
    std::fprintf(f, "elapsed=%.2f\n", elapsed_);
    const auto& doorList = level_.doors();
    std::fprintf(f, "doors=%zu\n", doorList.size());
    for (size_t i = 0; i < doorList.size(); i++)
        std::fprintf(f, "door%zu=%d\n", i, doorList[i].open ? 1 : 0);
    std::fprintf(f, "notes=%zu\n", noteRead_.size());
    for (size_t i = 0; i < noteRead_.size(); i++) std::fprintf(f, "note%zu=%d\n", i, noteRead_[i] ? 1 : 0);
    std::fclose(f);
    return true;
}

bool Game::loadGame(const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "r");
    if (!f) return false;
    int seed = options_.seed;
    int fixed = 0;
    glm::vec3 pos(0.0f);
    float yaw = 0.0f, pitch = 0.0f, stamina = 1.0f, elapsed = 0.0f;
    std::vector<char> doors, notes;
    char line[256];
    while (std::fgets(line, sizeof(line), f)) {
        if (line[0] == '#') continue;
        char key[64] = {0};
        if (std::sscanf(line, "%63[^=]=", key) != 1) continue;
        const char* value = std::strchr(line, '=');
        if (!value) continue;
        value++;
        if (!std::strcmp(key, "seed")) seed = atoi(value);
        else if (!std::strcmp(key, "fixed")) fixed = atoi(value);
        else if (!std::strcmp(key, "pos")) std::sscanf(value, "%f,%f,%f", &pos.x, &pos.y, &pos.z);
        else if (!std::strcmp(key, "yaw")) yaw = (float)atof(value);
        else if (!std::strcmp(key, "pitch")) pitch = (float)atof(value);
        else if (!std::strcmp(key, "stamina")) stamina = (float)atof(value);
        else if (!std::strcmp(key, "elapsed")) elapsed = (float)atof(value);
        else if (!std::strcmp(key, "doors")) { /* count only */ }
        else if (!std::strcmp(key, "notes")) { /* count only */ }
        else if (!std::strncmp(key, "door", 4)) doors.push_back((char)atoi(value));
        else if (!std::strncmp(key, "note", 4)) notes.push_back((char)atoi(value));
    }
    std::fclose(f);

    if (fixed) level_.build(materials_, seed);
    else level_.buildProcedural(materials_, seed);
    options_.seed = seed;
    for (size_t i = 0; i < level_.doors().size() && i < doors.size(); i++) {
        Door& d = level_.doors()[i];
        d.open = doors[i] != 0;
        d.angle = d.open ? d.baseAngle + d.openSign * glm::radians(100.0f) : d.baseAngle;
        d.targetAngle = d.angle;
    }
    noteRead_.assign(level_.inspectables().size(), 0);
    for (size_t i = 0; i < noteRead_.size() && i < notes.size(); i++) noteRead_[i] = notes[i];
    player_.spawn(glm::vec3(pos.x, 0.0f, pos.z), yaw);
    player_.setLook(pitch, yaw);
    player_.setStamina(stamina);
    elapsed_ = elapsed;
    lastSafePos_ = player_.position();
    state_ = State::Playing;
    reading_ = false;
    bannerTimer_ = 0.0f;
    LOG_INFO("save: loaded %s", path.c_str());
    return true;
}

void Game::startNewGame() {
    noteRead_.assign(level_.inspectables().size(), 0);
    elapsed_ = 0.0f;
    audio_.setListener(player_.eyePosition(), player_.flatForward(), glm::vec3(0, 1, 0));
    audio_.setListener(player_.eyePosition(), player_.flatForward(), glm::vec3(0, 1, 0));
    level_.doors()[0].open = false;
    level_.doors()[0].targetAngle = level_.doors()[0].baseAngle;
    player_.spawn(level_.spawnPosition(), level_.spawnYaw());
    lastSafePos_ = level_.spawnPosition();
    bannerTimer_ = 5.0f;
    reading_ = false;
    target_ = Target::None;
}

void Game::applySettings(bool reloadTextures) {
    if (reloadTextures) {
        materials_.destroy();
        materials_.build(settings_.textureSize(), settings_.preset);
    }
    platform_->applyVideoMode(settings_.width, settings_.height, settings_.fullscreen, settings_.vsync);
    renderer_.resize(platform_->width(), platform_->height(), settings_.renderScale);
    PlayerConfig& pc = player_.config();
    pc.mouseSensitivity = settings_.mouseRadiansPerPixel();
    pc.fov = settings_.fov;
    pc.sprintFov = settings_.fov + 5.0f;
    pc.invertY = settings_.invertY;
    if (!settings_.fullscreen) {
        settings_.width = platform_->width();
        settings_.height = platform_->height();
    }
    settings_.save("configs/settings.cfg");
    settings_.save("settings.cfg");
}

void Game::handleGlobalKeys() {
    const InputState& in = platform_->input();
    if (state_ == State::Playing && in.keyPressed(KEY_F5)) {
        if (saveGame(savePath())) LOG_INFO("save: written to %s", savePath().c_str());
    }
    if (in.keyPressed(KEY_F9)) {
        if (loadGame(savePath())) LOG_INFO("save: restored from %s", savePath().c_str());
    }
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
                if (doorSound_ >= 0)
                    audio_.playAt(doorSound_, d.hinge + glm::vec3(0.0f, 1.0f, 0.0f), 0.45f, 1.0f, false);
            }
        } else if (target_ == Target::Inspect && targetIndex_ >= 0) {
            Inspectable& ins = level_.inspectables()[targetIndex_];
            reading_ = true;
            readingTitle_ = ins.title;
            readingBody_ = ins.body;
            if (targetIndex_ >= 0 && targetIndex_ < (int)noteRead_.size()) noteRead_[(size_t)targetIndex_] = 1;
            ins.read = true;
        }
    }
    if (reading_ && (in.mouseClicked(MOUSE_LEFT) || in.keyPressed(KEY_ENTER) || in.keyPressed(KEY_SPACE))) {
        reading_ = false;
    }
}

void Game::updateSimulation(float dt) {
    // Fluorescent buzz follows the nearest working fixture.
    if (buzzSound_ >= 0) {
        glm::vec3 pp = player_.position();
        float best = 1e9f;
        glm::vec3 bestPos = pp;
        for (const Light& l : level_.lights()) {
            if (l.intensity < 0.2f) continue;
            glm::vec3 d = l.position - pp;
            float dist2 = d.x * d.x + d.y * d.y + d.z * d.z;
            if (dist2 < best) { best = dist2; bestPos = l.position; }
        }
        float dist = std::sqrt(best);
        float gain = dist < 14.0f ? 0.30f * (1.0f - dist / 14.0f) : 0.0f;
        audio_.setBuzz(bestPos, gain);
    }

    if (state_ == State::Playing && dripSound_ >= 0) {
        nextDripTimer_ -= dt;
        if (nextDripTimer_ <= 0.0f) {
            nextDripTimer_ = 7.0f + 9.0f * (float)(dripCounter_++ % 5) / 4.0f;
            float a = (float)((dripCounter_ * 37) % 360) * 0.0174533f;
            glm::vec3 p = player_.position() + glm::vec3(std::cos(a), 0.0f, std::sin(a)) * (6.0f + 6.0f * (float)(dripCounter_ % 3));
            audio_.playAt(dripSound_, p, 0.22f, 0.95f + 0.1f * (float)(dripCounter_ % 3), false);
        }
    }

    const InputState& in = platform_->input();
    bool inputEnabled = (state_ == State::Playing) && !reading_;
    player_.step(dt, in, level_.collision(), inputEnabled);
    // Safety net: if anything ever pushes the player out of the world, put them
    // back on the last floor they stood on instead of falling forever.
    if (player_.grounded() && player_.position().y > -1.0f) lastSafePos_ = player_.position();
    if (player_.position().y < -4.0f) {
        LOG_WARN("player left the floor (y=%.2f), respawning at the last safe spot", player_.position().y);
        player_.spawn(lastSafePos_, player_.yaw());
    }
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
        float alpha = std::max(0.0f, std::min(1.0f, (float)(accumulator_ / (1.0 / 120.0))));
        eye = player_.eyePositionAt(alpha);
        fov = player_.fovAt(alpha);
    }

    glm::mat4 view = glm::lookAt(eye, eye + forward, glm::vec3(0, 1, 0));
    if (state_ != State::Title) {
        float alpha = std::max(0.0f, std::min(1.0f, (float)(accumulator_ / (1.0 / 120.0))));
        view = player_.viewMatrixAt(alpha);
    }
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

    bool hasSave = saveExists();
    float firstBy = hasSave ? by - (bh + 10.0f) : by;
    if (hasSave) {
        if (ui_.button(4, {bx, firstBy, bw, bh}, "CONTINUE", 18.0f, true)) {
            if (loadGame(savePath())) platform_->setCursorCaptured(true);
            else { state_ = State::Playing; platform_->setCursorCaptured(true); startNewGame(); }
        }
    }
    if (ui_.button(1, {bx, by, bw, bh}, "ENTER LEVEL 0", 18.0f, !hasSave)) {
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
    ui_.text(w - 18.0f, h - 26.0f, 11.0f, glm::vec4(0.42f, 0.41f, 0.35f, 0.85f), std::string("BUILD ") + kBuildVersion, ALIGN_RIGHT);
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
            // Look is applied once per frame; movement runs on fixed steps.
            player_.applyLook(platform_->input().mouseDX, platform_->input().mouseDY, !reading_);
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

// Top-down plan of the generated layout, for reviewing room scale, corridor
// lengths and connectivity without walking it.
void Game::runPlanRender(const std::string& path) {
    if (!level_.isProcedural()) {
        LOG_WARN("plan render needs --level proc");
        return;
    }
    const Layout& L = level_.layout();
    const int W = 1024, H = 1024;
    std::vector<unsigned char> img((size_t)W * H * 4, 255);
    auto put = [&](int x, int y, unsigned char r, unsigned char g, unsigned char b) {
        if (x < 0 || y < 0 || x >= W || y >= H) return;
        size_t i = ((size_t)y * W + x) * 4;
        img[i] = r; img[i + 1] = g; img[i + 2] = b; img[i + 3] = 255;
    };
    for (size_t i = 0; i < img.size(); i += 4) { img[i] = 14; img[i + 1] = 14; img[i + 2] = 12; img[i + 3] = 255; }

    float minX = L.boundsMin.x - 4.0f, maxX = L.boundsMax.x + 4.0f;
    float minZ = L.boundsMin.y - 4.0f, maxZ = L.boundsMax.y + 4.0f;
    float span = std::max(maxX - minX, maxZ - minZ);
    auto sx = [&](float x) { return (int)((x - minX) / span * (float)(W - 1)); };
    auto sz = [&](float z) { return (int)((z - minZ) / span * (float)(H - 1)); };
    auto fillRect = [&](float x0, float z0, float x1, float z1, unsigned char r, unsigned char g, unsigned char b) {
        int px0 = sx(x0), px1 = sx(x1), pz0 = sz(z0), pz1 = sz(z1);
        for (int y = pz0; y <= pz1; y++)
            for (int x = px0; x <= px1; x++) put(x, y, r, g, b);
    };
    for (const CorridorRect& c : L.corridors) fillRect(c.x0, c.z0, c.x1, c.z1, 96, 88, 52);
    for (const RoomRect& r : L.rooms) fillRect(r.x0, r.z0, r.x1, r.z1, 150, 132, 70);
    for (const WallRun& w : L.walls) {
        if (w.alongX) {
            int pz = sz(w.fixed);
            for (int x = sx(w.a); x <= sx(w.b); x++) { put(x, pz, 232, 226, 190); put(x, pz + 1, 232, 226, 190); }
        } else {
            int px = sx(w.fixed);
            for (int z = sz(w.a); z <= sz(w.b); z++) { put(px, z, 232, 226, 190); put(px + 1, z, 232, 226, 190); }
        }
    }
    for (const glm::vec3& f : L.fixtures) {
        int px = sx(f.x), pz = sz(f.z);
        for (int dy = -2; dy <= 2; dy++)
            for (int dx = -2; dx <= 2; dx++) put(px + dx, pz + dy, 255, 240, 170);
    }
    for (size_t i = 0; i < L.nav.size(); i++) {
        for (int link : L.nav[i].links) {
            glm::vec3 a = L.nav[i].pos, b = L.nav[(size_t)link].pos;
            for (float t = 0.0f; t <= 1.0f; t += 0.01f)
                put(sx(a.x + (b.x - a.x) * t), sz(a.z + (b.z - a.z) * t), 60, 120, 160);
        }
        int px = sx(L.nav[i].pos.x), pz = sz(L.nav[i].pos.z);
        for (int d = -1; d <= 1; d++) { put(px + d, pz, 90, 200, 255); put(px, pz + d, 90, 200, 255); }
    }
    for (int dy = -6; dy <= 6; dy++)
        for (int dx = -6; dx <= 6; dx++) {
            if (dx * dx + dy * dy > 36) continue;
            put(sx(L.spawn.x) + dx, sz(L.spawn.z) + dy, 80, 230, 110);
            put(sx(L.exitPos.x) + dx, sz(L.exitPos.z) + dy, 235, 90, 80);
        }
    stbi_write_png(path.c_str(), W, H, 4, img.data(), W * 4);
    LOG_INFO("plan written to %s (%s)", path.c_str(), layoutSummary(L).c_str());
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
    std::vector<Shot> shotList;

    if (level_.isProcedural()) {
        const Layout& L = level_.layout();
        glm::vec3 sp = L.spawn + glm::vec3(0.0f, 1.63f, 0.0f);
        shotList.push_back({"01-spawn", sp, L.spawnYaw, 0.0f});
        shotList.push_back({"02-look-up", sp, L.spawnYaw, 0.72f});
        shotList.push_back({"03-turn", sp, L.spawnYaw + 1.5708f, 0.0f});
        if (!L.corridors.empty()) {
            const CorridorRect& c = L.corridors[L.corridors.size() / 2];
            glm::vec3 cp((c.x0 + c.x1) * 0.5f, 1.63f, (c.z0 + c.z1) * 0.5f);
            shotList.push_back({"04-corridor", cp, c.alongX ? 0.0f : 1.5708f, 0.0f});
        }
        glm::vec3 ep = L.exitPos + glm::vec3(0.0f, 1.63f, 0.0f);
        shotList.push_back({"05-exit-room", ep, 0.6f, 0.0f});
        {
            const RoomRect& er = L.rooms[L.exitRoom];
            glm::vec3 mp(er.x0 + 4.0f, 1.63f, (er.z0 + er.z1) * 0.5f);
            shotList.push_back({"15-exit-sign-a", mp, 3.14159f, 0.0f});
            shotList.push_back({"15-exit-sign-b", mp, 3.14159f, 0.35f});
        }
        if (L.rooms.size() > 2) {
            const RoomRect& r = L.rooms[2];
            glm::vec3 rp((r.x0 + r.x1) * 0.5f, 1.63f, (r.z0 + r.z1) * 0.5f);
            shotList.push_back({"06-room", rp, 2.2f, -0.05f});
        }
    } else {
        for (const Shot& s : shots) shotList.push_back(s);
    }
    for (const Shot& s : shotList) {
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
    player_.spawn(level_.spawnPosition(), level_.spawnYaw());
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

    {
        float total = 0.0f, longest = 0.0f;
        int good = 0;
        const char* names[] = {"step_cloth1", "step_cloth2", "step_cloth3", "step_cloth4",
                               "step_lth1", "step_lth2", "step_lth33", "step_lth4",
                               "01-footstep_0", "02-footstep", "03-footstep", "04-footstep"};
        for (const char* n : names) {
            float d = 0.0f;
            bool ok = audioWavPlayable(std::string(BACKROOMS_ASSET_DIR) + "/audio/" + n + ".wav", &d);
            if (!ok) ok = audioWavPlayable(std::string("audio/") + n + ".wav", &d);
            if (ok) { good++; total += d; if (d > longest) longest = d; }
        }
        std::snprintf(detail, sizeof(detail), "%d/12 real recordings load, %.2f s total, longest %.2f s", good, total, longest);
        check("audio_assets", good == 12, detail);
    }


    {
        startNewGame();
        InputState fwd; fwd.down[KEY_W] = true;
        step(1.2f, fwd);
        glm::vec3 before = player_.position();
        float yawBefore = player_.yaw();
        bool doorBefore = !level_.doors().empty() ? level_.doors()[0].open : false;
        bool wrote = saveGame("save/selftest.sav");
        step(1.0f, fwd);
        glm::vec3 afterMove = player_.position();
        bool read = loadGame("save/selftest.sav");
        glm::vec3 afterLoad = player_.position();
        bool doorAfter = !level_.doors().empty() ? level_.doors()[0].open : false;
        float moved = glm::length(glm::vec2(afterMove.x - before.x, afterMove.z - before.z));
        float drift = glm::length(glm::vec2(afterLoad.x - before.x, afterLoad.z - before.z));
        bool ok = wrote && read && moved > 0.5f && drift < 0.05f &&
                  std::fabs(player_.yaw() - yawBefore) < 0.01f && doorAfter == doorBefore;
        std::snprintf(detail, sizeof(detail), "saved=%d loaded=%d moved %.2f m drift %.3f yaw %.3f->%.3f door %d->%d",
                      wrote ? 1 : 0, read ? 1 : 0, moved, drift, yawBefore, player_.yaw(),
                      doorBefore ? 1 : 0, doorAfter ? 1 : 0);
        check("save_roundtrip", ok, detail);
    }

    if (level_.isProcedural()) {
        std::string why;
        bool ok = auditLayout(level_.layout(), &why);
        std::snprintf(detail, sizeof(detail), "%s", ok ? "every room reachable, no corridor end open to the void" : why.c_str());
        check("layout_walkable", ok, detail);

        // A sealed room must be rejected: the check has to fail when it should.
        Layout sealed;
        sealed.rooms.push_back({0.0f, 0.0f, 6.0f, 6.0f, 3.2f});
        addRoomWallsForTest(sealed);
        sealed.spawn = glm::vec3(3.0f, 0.0f, 3.0f);
        sealed.exitPos = sealed.spawn;
        sealed.boundsMin = glm::vec2(-1.0f);
        sealed.boundsMax = glm::vec2(7.0f);
        std::string why2;
        bool rejected = !auditLayout(sealed, &why2);
        check("sealed_room_rejected", rejected, rejected ? "sealed room is caught" : "sealed room was accepted");
    }

    InputState walk; walk.down[KEY_W] = true;
    step(1.5f, walk);
    glm::vec3 p1 = player_.position();
    float walked = glm::length(glm::vec2(p1.x - p0.x, p1.z - p0.z));
    std::snprintf(detail, sizeof(detail), "moved %.2f m, y=%.3f", walked, p1.y);
    check("walk_moves", walked > 0.8f && std::fabs(p1.y) < 0.01f, detail);

    player_.spawn(level_.spawnPosition(), level_.spawnYaw());
    InputState forward; forward.down[KEY_W] = true;
    step(5.0f, forward);
    glm::vec3 p2 = player_.position();
    bool inside = !level_.collision().overlapsAnything(p2, 0.25f, 1.7f);
    std::snprintf(detail, sizeof(detail), "after 5 s running: (%.2f,%.2f,%.2f) clear=%d", p2.x, p2.y, p2.z,
                  inside ? 1 : 0);
    check("walls_hold", inside, detail);

    player_.spawn(level_.spawnPosition(), level_.spawnYaw());
    InputState crouch; crouch.down[KEY_C] = true;
    step(1.0f, crouch);
    float crouchEye = player_.eyePosition().y;
    step(1.2f, InputState{});
    float standEye = player_.eyePosition().y;
    std::snprintf(detail, sizeof(detail), "crouch eye=%.2f stand eye=%.2f", crouchEye, standEye);
    check("crouch_transition", crouchEye < 1.20f && standEye > 1.55f, detail);

    player_.spawn(level_.spawnPosition(), level_.spawnYaw());
    InputState sprint; sprint.down[KEY_W] = true; sprint.down[KEY_LEFT_SHIFT] = true;
    float peakSpeed = 0.0f;
    for (int i = 0; i < 120; i++) {
        player_.update(1.0f / 120.0f, sprint, level_.collision(), true);
        peakSpeed = std::max(peakSpeed, player_.speed());
    }
    std::snprintf(detail, sizeof(detail), "peak %.2f m/s, stamina %.2f", peakSpeed, player_.stamina01());
    check("sprint_speed", peakSpeed > 3.0f && player_.stamina01() < 0.95f, detail);

    if (!level_.isProcedural()) {
        player_.spawn(glm::vec3(-17.0f, 0.0f, 0.0f), 0.0f);
        for (int i = 0; i < 900; i++) player_.update(1.0f / 120.0f, sprint, level_.collision(), true);
        std::snprintf(detail, sizeof(detail), "stamina %.2f exhausted=%d speed %.2f", player_.stamina01(),
                      player_.exhausted() ? 1 : 0, player_.speed());
        check("stamina_exhaustion", player_.exhausted() && !player_.sprinting(), detail);
    } else {
        // The generated map has no guaranteed 30 m straight, so this one is
        // checked on the fixed layout only.
        LOG_INFO("SELFTEST %-26s SKIP  fixed layout only", "stamina_exhaustion");
    }

    int penetrations = 0;
    for (int a = 0; a < 16; a++) {
        player_.spawn(level_.spawnPosition(), (float)a * 0.3927f);
        InputState run; run.down[KEY_W] = true; run.down[KEY_LEFT_SHIFT] = true;
        step(2.0f, run);
        glm::vec3 p = player_.position();
        if (level_.collision().overlapsAnything(p, 0.25f, 1.7f)) penetrations++;
        if (!(p.x == p.x) || !(p.y == p.y) || !(p.z == p.z)) penetrations++;
    }
    std::snprintf(detail, sizeof(detail), "%d/16 headings ended inside geometry", penetrations);
    check("collision_all_headings", penetrations == 0, detail);

    startNewGame();
    if (level_.doors().empty()) {
        LOG_INFO("SELFTEST %-26s SKIP  no doors in this layout", "door_interaction");
    } else {
        // Any door the player can actually see and open proves the interaction
        // works; which door that is depends on the generated layout.
        bool found = false, swung = false;
        for (size_t di = 0; di < level_.doors().size() && !found; di++) {
            Door& door = level_.doors()[di];
            glm::vec3 dir(std::cos(door.baseAngle), 0.0f, -std::sin(door.baseAngle));
            glm::vec3 center = door.hinge + dir * (door.width * 0.5f);
            glm::vec3 normal(-dir.z, 0.0f, dir.x);
            for (int side = 0; side < 2 && !found; side++) {
                glm::vec3 probe = center + normal * (side == 0 ? 1.3f : -1.3f);
                if (level_.collision().overlapsAnything(probe, 0.25f, 1.7f)) continue;
                glm::vec3 face = center - probe;
                float yaw = std::atan2(face.z, face.x);
                player_.spawn(glm::vec3(probe.x, 0.0f, probe.z), yaw);
                for (int i = 0; i < 10; i++) {
                    updateInteraction();
                    found = (target_ == Target::Door && targetIndex_ == (int)di);
                    if (found) break;
                    player_.update(1.0f / 120.0f, InputState{}, level_.collision(), true);
                }
                if (!found) continue;
                door.open = true;
                door.targetAngle = door.baseAngle + door.openSign * glm::radians(100.0f);
                for (int i = 0; i < 180; i++) level_.update(1.0f / 120.0f, (float)i / 120.0f, player_.position());
                swung = std::fabs(door.angle - door.baseAngle) > glm::radians(80.0f);
            }
        }
        std::snprintf(detail, sizeof(detail), "ray hit=%d swung=%d over %d doors", found ? 1 : 0,
                      swung ? 1 : 0, (int)level_.doors().size());
        check("door_interaction", found && swung, detail);
    }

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

    // Regression: running into walls from every angle must never drop the
    // player through the floor or leave them inside geometry.
    {
        int bad = 0;
        float worstY = 0.0f;
        for (int a = 0; a < 24; a++) {
            player_.spawn(level_.spawnPosition(), (float)a * (6.2831853f / 24.0f));
            InputState run; run.down[KEY_W] = true; run.down[KEY_LEFT_SHIFT] = true;
            for (int i = 0; i < 300; i++) {
                player_.update(1.0f / 120.0f, run, level_.collision(), true);
                worstY = std::min(worstY, player_.position().y);
                if (player_.position().y < -0.5f) { bad++; break; }
            }
            if (level_.collision().overlapsAnything(player_.position(), 0.2f, 1.7f)) bad++;
        }
        std::snprintf(detail, sizeof(detail), "%d/24 headings failed, lowest y=%.2f", bad, worstY);
        check("walls_no_fallthrough", bad == 0, detail);
    }

    // Regression: a door is solid - running into it from any side must never
    // leave the player inside the leaf.
    {
        int inside = 0;
        int checked = 0;
        for (size_t di = 0; di < level_.doors().size() && di < 4; di++) {
            Door& d = level_.doors()[di];
            if (d.collisionIndex < 0) continue;
            const AABB doorBox = level_.collision().boxes()[d.collisionIndex];
            glm::vec3 center = (doorBox.min + doorBox.max) * 0.5f;
            for (int a = 0; a < 8; a++) {
                float ang = (float)a * (6.2831853f / 8.0f);
                glm::vec3 from = center + glm::vec3(std::cos(ang), 0.0f, std::sin(ang)) * 1.6f;
                if (level_.collision().overlapsAnything(from, 0.25f, 1.7f)) continue;
                // Only test approaches that actually stand on a floor.
                RayHit floorHit = level_.collision().raycast(from + glm::vec3(0, 0.3f, 0), glm::vec3(0, -1, 0), 2.0f);
                if (!floorHit.hit) continue;
                float yaw = std::atan2(center.z - from.z, center.x - from.x);
                player_.spawn(glm::vec3(from.x, 0.0f, from.z), yaw);
                InputState run; run.down[KEY_W] = true;
                for (int i = 0; i < 180; i++) player_.update(1.0f / 120.0f, run, level_.collision(), true);
                checked++;
                glm::vec3 p = player_.position();
                float ox = std::min(doorBox.max.x - (p.x - 0.3f), (p.x + 0.3f) - doorBox.min.x);
                float oz = std::min(doorBox.max.z - (p.z - 0.3f), (p.z + 0.3f) - doorBox.min.z);
                if (ox > 0.05f && oz > 0.05f) inside++;
            }
        }
        std::snprintf(detail, sizeof(detail), "%d/%d approaches ended inside a door leaf", inside, checked);
        check("door_is_solid", inside == 0, detail);
    }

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
