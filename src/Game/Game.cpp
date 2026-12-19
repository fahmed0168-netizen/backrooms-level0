#include "Game.h"
#include "../World/InfiniteWorld.h"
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
constexpr const char* kBuildVersion = "1.0.4";
} // namespace

bool Game::init(Platform* platform, const GameOptions& options) {
    platform_ = platform;
    options_ = options;
    headless_ = platform->isHeadless();

    settings_.load("configs/settings.cfg");
    settings_.load("settings.cfg");
    if (!options_.shotDir.empty()) settings_.preset = 0;
    if (options_.preset >= 0) settings_.preset = options_.preset;   // --preset
    // The preset owns the internal resolution, the texture size, the normal
    // maps and the draw distance, so it has to be applied before anything is
    // built.
    settings_.renderScale = settings_.presetRenderScale();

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
            if (roomTone >= 0) audio_.startLoop(roomTone, 0.16f * ambGain());
            doorSound_ = audio_.load("audio/door_creak.wav");
            if (doorSound_ < 0) doorSound_ = audio_.load(std::string(BACKROOMS_ASSET_DIR) + "/audio/door_creak.wav");
            buzzSound_ = audio_.load("audio/light_buzz.wav");
            if (buzzSound_ < 0) buzzSound_ = audio_.load(std::string(BACKROOMS_ASSET_DIR) + "/audio/light_buzz.wav");
            if (buzzSound_ >= 0) audio_.startBuzz(buzzSound_, 0.0f);
            dripSound_ = audio_.load("audio/water_drip.wav");
            if (dripSound_ < 0) dripSound_ = audio_.load(std::string(BACKROOMS_ASSET_DIR) + "/audio/water_drip.wav");
            auto loadSound = [&](const char* name) {
                int id = audio_.load(std::string("audio/") + name + ".wav");
                if (id < 0) id = audio_.load(std::string("../assets/audio/") + name + ".wav");
                if (id < 0) id = audio_.load(std::string(BACKROOMS_ASSET_DIR) + "/audio/" + name + ".wav");
                return id;
            };
            breathSound_ = loadSound("breath_sprint");
            pickupSound_ = loadSound("item_pickup");
            switchSound_ = loadSound("switch_click");
            powerSound_ = loadSound("power_on");
            player_.onFootstep = [this](float speed01, bool crouched) {
                bool hard = level_.surfaceAt(player_.position()) == 1;
                const std::vector<int>& set = (hard && !stepSoundsHard_.empty()) ? stepSoundsHard_ : stepSounds_;
                if (set.empty()) return;
                int pick = (int)(footstepCursor_++ % set.size());
                float gain = (crouched ? 0.16f : 0.30f) * (0.55f + 0.45f * speed01);
                float pitch = (hard ? 0.98f : 0.92f) + 0.16f * (float)(footstepCursor_ % 7) / 7.0f;
                audio_.playAt(set[(size_t)pick], glm::vec3(0.0f), gain * stepGain(), pitch, true);
            };
        }
    }
    bool levelOk = false;
    if (options_.fixedLevel) {
        levelOk = level_.build(materials_, options_.seed);
    } else if (options_.endless) {
        levelOk = level_.buildEndless(materials_, options_.seed);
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

    // Phase 7 state: pickups, inventory, the panel and the locked containers.
    const auto& itemList = level_.items();
    std::fprintf(f, "items=%zu\n", itemList.size());
    for (size_t i = 0; i < itemList.size(); i++)
        std::fprintf(f, "item%zu=%d\n", i, itemList[i].taken ? 1 : 0);
    for (int i = 0; i < 4; i++) std::fprintf(f, "inv%d=%d\n", i, inventory_[i]);
    if (level_.hasPanel()) {
        const BreakerPanel& bp = level_.panel();
        std::fprintf(f, "panelcover=%d\npanelfuse=%d\npanelpower=%d\npanelmask=%d\npaneltripped=%d\n",
                     bp.coverOpen ? 1 : 0, bp.hasFuse ? 1 : 0, bp.powered ? 1 : 0, bp.mask,
                     bp.tripped ? 1 : 0);
    }
    std::fprintf(f, "flash=%d\nflashbatt=%.3f\nflashbright=%.3f\n", flashlightOn_ ? 1 : 0,
                 flashlightBattery_, flashlightBrightness_);

    // Endless world: the seed is already in the file, so the world comes back
    // from it; this is the progress made inside it.
    if (level_.isEndless()) {
        std::fprintf(f, "endless=1\n");
        std::fprintf(f, "exitplaced=%d\nexitcell=%d,%d\n", level_.exitPlaced() ? 1 : 0,
                     (int)level_.exitCell().x, (int)level_.exitCell().y);
        level_.saveActiveCellState();
        const CellState& st = level_.maintenanceState();
        std::fprintf(f, "cellpanel=%d,%d,%d,%d,%d\n", st.panelMask, st.coverOpen ? 1 : 0,
                     st.hasFuse ? 1 : 0, st.powered ? 1 : 0, st.tripped ? 1 : 0);
        std::fprintf(f, "cellcab=%d,%d\n", st.cabinetLocked ? 1 : 0, st.cabinetGranted ? 1 : 0);
        std::fprintf(f, "cellnote=%d\ncellitems=%zu\n", st.noteRead ? 1 : 0, st.itemTaken.size());
        for (size_t i = 0; i < st.itemTaken.size(); i++)
            std::fprintf(f, "cellitem%zu=%d\n", i, st.itemTaken[i] ? 1 : 0);
    }
    const auto& insList = level_.inspectables();
    for (size_t i = 0; i < insList.size(); i++) {
        std::fprintf(f, "insL%zu=%d\n", i, insList[i].locked ? 1 : 0);
        std::fprintf(f, "insG%zu=%d\n", i, insList[i].granted ? 1 : 0);
    }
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
    std::vector<char> itemsTaken, insLocked, insGranted;
    int inv[4] = {0, 0, 0, 0};
    int panelCover = 0, panelFuse = 0, panelPower = 0, panelMask = 0, panelTripped = 0;
    int endlessSave = 0, exitPlacedSave = 0, exitCX = 0, exitCZ = 0;
    int cellPanel[5] = {0, 0, 0, 0, 0}, cellCab[2] = {1, 0}, cellNote = 0;
    std::vector<char> cellItems;
    int flash = 0;
    float flashBatt = 0.65f, flashBright = 0.85f;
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
        else if (!std::strcmp(key, "items")) { /* count only */ }
        else if (!std::strcmp(key, "panelcover")) panelCover = atoi(value);
        else if (!std::strcmp(key, "panelfuse")) panelFuse = atoi(value);
        else if (!std::strcmp(key, "panelpower")) panelPower = atoi(value);
        else if (!std::strcmp(key, "panelmask")) panelMask = atoi(value);
        else if (!std::strcmp(key, "paneltripped")) panelTripped = atoi(value);
        else if (!std::strcmp(key, "flash")) flash = atoi(value);
        else if (!std::strcmp(key, "flashbatt")) flashBatt = (float)atof(value);
        else if (!std::strcmp(key, "flashbright")) flashBright = (float)atof(value);
        else if (!std::strcmp(key, "endless")) endlessSave = atoi(value);
        else if (!std::strcmp(key, "exitplaced")) exitPlacedSave = atoi(value);
        else if (!std::strcmp(key, "exitcell")) std::sscanf(value, "%d,%d", &exitCX, &exitCZ);
        else if (!std::strcmp(key, "cellpanel"))
            std::sscanf(value, "%d,%d,%d,%d,%d", &cellPanel[0], &cellPanel[1], &cellPanel[2],
                        &cellPanel[3], &cellPanel[4]);
        else if (!std::strcmp(key, "cellcab")) std::sscanf(value, "%d,%d", &cellCab[0], &cellCab[1]);
        else if (!std::strcmp(key, "cellnote")) cellNote = atoi(value);
        else if (!std::strcmp(key, "cellitems")) { /* count only */ }
        else if (!std::strncmp(key, "cellitem", 8)) cellItems.push_back((char)atoi(value));
        else if (!std::strncmp(key, "door", 4)) doors.push_back((char)atoi(value));
        else if (!std::strncmp(key, "note", 4)) notes.push_back((char)atoi(value));
        else if (!std::strncmp(key, "item", 4)) itemsTaken.push_back((char)atoi(value));
        else if (!std::strncmp(key, "inv", 3)) { int k = atoi(key + 3); if (k >= 0 && k < 4) inv[k] = atoi(value); }
        else if (!std::strncmp(key, "insL", 4)) insLocked.push_back((char)atoi(value));
        else if (!std::strncmp(key, "insG", 4)) insGranted.push_back((char)atoi(value));
    }
    std::fclose(f);

    // An endless save has to come back as the endless world; `fixed` only tells
    // the two bounded layouts apart.
    if (endlessSave) {
        options_.endless = true;
        level_.buildEndless(materials_, seed);
    } else if (fixed) {
        options_.endless = false;
        level_.build(materials_, seed);
    } else {
        options_.endless = false;
        level_.buildProcedural(materials_, seed);
    }
    options_.seed = seed;
    for (size_t i = 0; i < level_.doors().size() && i < doors.size(); i++) {
        Door& d = level_.doors()[i];
        d.open = doors[i] != 0;
        d.angle = d.open ? d.baseAngle + d.openSign * glm::radians(100.0f) : d.baseAngle;
        d.targetAngle = d.angle;
    }
    noteRead_.assign(level_.inspectables().size(), 0);
    for (size_t i = 0; i < noteRead_.size() && i < notes.size(); i++) noteRead_[i] = notes[i];

    // Phase 7 state.
    for (size_t i = 0; i < level_.items().size() && i < itemsTaken.size(); i++)
        level_.items()[i].taken = itemsTaken[i] != 0;
    for (int i = 0; i < 4; i++) inventory_[i] = inv[i];
    if (level_.hasPanel()) {
        BreakerPanel& bp = level_.panel();
        bp.coverOpen = panelCover != 0;
        bp.hasFuse = panelFuse != 0;
        bp.mask = panelMask;
        bp.powered = panelPower != 0;
        bp.tripped = panelTripped != 0;
        level_.setZonePower(bp.zone, bp.powered);
        for (Fixture& fx : level_.fixtures())
            if (fx.zone == bp.zone) fx.current = bp.powered ? fx.baseIntensity : 0.02f;
    }
    for (size_t i = 0; i < level_.inspectables().size(); i++) {
        Inspectable& ins = level_.inspectables()[i];
        if (i < insLocked.size()) ins.locked = insLocked[i] != 0;
        if (i < insGranted.size()) ins.granted = insGranted[i] != 0;
    }
    panelOpen_ = false;
    inventoryOpen_ = false;
    flashlightOn_ = flash != 0;
    flashlightBattery_ = flashBatt;
    flashlightBrightness_ = flashBright;

    if (level_.isEndless() && endlessSave) {
        CellState& st = level_.maintenanceState();
        st.panelMask = cellPanel[0];
        st.coverOpen = cellPanel[1] != 0;
        st.hasFuse = cellPanel[2] != 0;
        st.powered = cellPanel[3] != 0;
        st.tripped = cellPanel[4] != 0;
        st.cabinetLocked = cellCab[0] != 0;
        st.cabinetGranted = cellCab[1] != 0;
        st.noteRead = cellNote != 0;
        st.itemTaken.assign(cellItems.size(), 0);
        for (size_t i = 0; i < cellItems.size(); i++) st.itemTaken[i] = cellItems[i];
        if (exitPlacedSave) level_.placeExitCell(exitCX, exitCZ);
        level_.refreshFeatureState();
        level_.updateStreaming(glm::vec3(pos.x, 0.0f, pos.z), true);
        LOG_INFO("save: endless progress restored (panel powered=%d, exit placed=%d)", st.powered ? 1 : 0,
                 exitPlacedSave);
    }
    pickupFlash_ = 0.0f;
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
    if (!level_.doors().empty()) {
        level_.doors()[0].open = false;
        level_.doors()[0].targetAngle = level_.doors()[0].baseAngle;
    }
    player_.spawn(level_.spawnPosition(), level_.spawnYaw());
    lastSafePos_ = level_.spawnPosition();
    bannerTimer_ = 5.0f;
    reading_ = false;
    target_ = Target::None;

    // Phase 7: a new game starts with empty pockets and a dead circuit.
    for (int i = 0; i < 4; i++) inventory_[i] = 0;
    flashlightOn_ = false;
    flashlightBattery_ = 0.65f;
    flashlightBrightness_ = 0.85f;
    resetDirector();
    panelOpen_ = false;
    inventoryOpen_ = false;
    pickupFlash_ = 0.0f;
    pickupText_.clear();
    for (Item& it : level_.items()) it.taken = false;
    for (Inspectable& ins : level_.inspectables()) {
        ins.read = false;
        ins.granted = false;
        ins.locked = ins.requiresItem >= 0;
    }
    if (level_.hasPanel()) {
        BreakerPanel& bp = level_.panel();
        bp.mask = 0;
        bp.coverOpen = false;
        bp.hasFuse = false;
        bp.powered = false;
        bp.tripped = false;
        bp.flashTimer = 0.0f;
        level_.setZonePower(bp.zone, false);
    }
}

void Game::applySettings(bool reloadTextures) {
    if (reloadTextures) {
        materials_.destroy();
        materials_.build(settings_.textureSize(), settings_.preset);
    }
    platform_->applyVideoMode(settings_.width, settings_.height, settings_.fullscreen, settings_.vsync);
    // In borderless fullscreen the framebuffer is the desktop resolution, which
    // can be 1920 wide. Cap the internal resolution so fullscreen never costs
    // more than 1280 across, whatever the monitor is.
    float effectiveScale = settings_.renderScale;
    if (platform_->width() > 1280)
        effectiveScale *= 1280.0f / (float)platform_->width();
    renderer_.resize(platform_->width(), platform_->height(), effectiveScale);
    LOG_INFO("video: %dx%d, internal %dx%d", platform_->width(), platform_->height(),
             renderer_.internalWidth(), renderer_.internalHeight());
    level_.setStreamRadius(settings_.streamRadius());
    renderer_.setMaxLights(settings_.maxLights());
    audio_.setLoopGain(0.16f * ambGain());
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
    const InputState& in = frameInput_;
    if (state_ == State::Playing && in.keyPressed(KEY_F5)) {
        if (saveGame(savePath())) LOG_INFO("save: written to %s", savePath().c_str());
    }
    if (in.keyPressed(KEY_F9)) {
        if (loadGame(savePath())) LOG_INFO("save: restored from %s", savePath().c_str());
    }
    // Fullscreen: F11, or Alt+Enter, both write the setting straight to disk so
    // it survives a restart.
    if (in.keyPressed(KEY_F11) || (in.keyDown(KEY_LEFT_ALT) && in.keyPressed(KEY_ENTER)) ||
        (in.keyDown(KEY_RIGHT_ALT) && in.keyPressed(KEY_ENTER))) {
        settings_.fullscreen = !settings_.fullscreen;
        applySettings(false);
        settings_.save("settings.cfg");
        LOG_INFO("video: fullscreen %s (%dx%d)", settings_.fullscreen ? "on" : "off",
                 platform_->width(), platform_->height());
    }
    if (in.keyPressed(KEY_ESCAPE)) {
        if (panelOpen_ || inventoryOpen_) {
            panelOpen_ = false;
            inventoryOpen_ = false;
            if (state_ == State::Playing) platform_->setCursorCaptured(true);
        } else if (state_ == State::Playing) {
            if (reading_) reading_ = false;
            else { state_ = State::Paused; platform_->setCursorCaptured(false); }
        } else if (state_ == State::Paused) {
            state_ = State::Playing;
            platform_->setCursorCaptured(true);
        } else if (state_ == State::Credits) {
            state_ = State::Title;
        } else if (state_ == State::Settings) {
            state_ = settingsReturn_;
            if (state_ == State::Playing) platform_->setCursorCaptured(true);
        }
    }
    if (in.keyPressed(KEY_F8)) {
        horrorEnabled_ = !horrorEnabled_;
        pickupText_ = horrorEnabled_ ? "ENCOUNTERS ON" : "ENCOUNTERS OFF";
        pickupFlash_ = 2.2f;
        LOG_INFO("director: encounters %s", horrorEnabled_ ? "on" : "off");
    }
    if (in.keyPressed(KEY_F) && state_ == State::Playing && !overlayOpen()) {
        toggleFlashlight();
    }
    if (in.scroll != 0.0f && state_ == State::Playing && !overlayOpen() && flashlightOn_) {
        adjustFlashlight(in.scroll * 0.08f);
    }
    if ((in.keyPressed(KEY_TAB) || in.keyPressed(KEY_I)) && state_ == State::Playing && !reading_ &&
        !panelOpen_) {
        if (inventoryOpen_) closeInventory();
        else openInventory();
    }
    if (in.keyPressed(KEY_E) && state_ == State::Playing && !reading_ && !panelOpen_ && !inventoryOpen_) {
        if (target_ == Target::Door && targetIndex_ >= 0) {
            Door& d = level_.doors()[targetIndex_];
            if (!d.locked) {
                d.open = !d.open;
                d.targetAngle = d.baseAngle + (d.open ? d.openSign * glm::radians(100.0f) : 0.0f);
                if (doorSound_ >= 0)
                    audio_.playAt(doorSound_, d.hinge + glm::vec3(0.0f, 1.0f, 0.0f), 0.45f * sfxGain(), 1.0f, false);
            }
        } else if (target_ == Target::Inspect && targetIndex_ >= 0) {
            Inspectable& ins = level_.inspectables()[targetIndex_];
            if (ins.prompt == "EXAMINE EXIT") {
                startEnding(1);
                return;
            }
            if (ins.locked && ins.requiresItem >= 0 && itemCount(ins.requiresItem) <= 0) {
                showReading(ins.title, ins.lockedBody);
            } else {
                if (ins.locked) {
                    consumeItem(ins.requiresItem);
                    ins.locked = false;
                    if (switchSound_ >= 0)
                        audio_.playAt(switchSound_, ins.position + glm::vec3(0.0f, 1.0f, 0.0f), 0.6f * sfxGain(), 1.0f, false);
                    if (ins.grantsItem >= 0 && !ins.granted) {
                        ins.granted = true;
                        addItem(ins.grantsItem);
                        pickupText_ = "CERAMIC FUSE";
                        pickupFlash_ = 2.8f;
                        if (pickupSound_ >= 0)
                            audio_.playAt(pickupSound_, ins.position + glm::vec3(0.0f, 1.0f, 0.0f), 0.5f * sfxGain(), 1.0f, false);
                    }
                }
                showReading(ins.title, ins.body);
                if (targetIndex_ < (int)noteRead_.size()) noteRead_[(size_t)targetIndex_] = 1;
                ins.read = true;
            }
        } else if (target_ == Target::Panel) {
            usePanel();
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
        audio_.setBuzz(bestPos, gain * ambGain());
    }

    if (state_ == State::Playing && dripSound_ >= 0) {
        nextDripTimer_ -= dt;
        if (nextDripTimer_ <= 0.0f) {
            nextDripTimer_ = 7.0f + 9.0f * (float)(dripCounter_++ % 5) / 4.0f;
            float a = (float)((dripCounter_ * 37) % 360) * 0.0174533f;
            glm::vec3 p = player_.position() + glm::vec3(std::cos(a), 0.0f, std::sin(a)) * (6.0f + 6.0f * (float)(dripCounter_ % 3));
            audio_.playAt(dripSound_, p, 0.22f * sfxGain(), 0.95f + 0.1f * (float)(dripCounter_ % 3), false);
        }
    }

    const InputState& in = frameInput_;
    bool inputEnabled = (state_ == State::Playing) && !overlayOpen();
    player_.step(dt, in, level_.collision(), inputEnabled);
    // Safety net: if anything ever pushes the player out of the world, put them
    // back on the last floor they stood on instead of falling forever.
    if (player_.grounded() && player_.position().y > -1.0f) lastSafePos_ = player_.position();
    if (player_.position().y < -4.0f) {
        LOG_WARN("player left the floor (y=%.2f), respawning at the last safe spot", player_.position().y);
        player_.spawn(lastSafePos_, player_.yaw());
    }
    level_.update(dt, (float)platform_->timeSeconds(), player_.position());
    // Earned exit: once the panel is up and the log has been read, the way out
    // is placed one or two cells away and marked with the green sign.
    if (level_.isEndless() && !level_.exitPlaced() && level_.hasPanel() && level_.panel().powered) {
        bool noteRead = false;
        for (const Inspectable& ins : level_.inspectables())
            if (ins.prompt == "READ NOTE" && ins.read) noteRead = true;
        if (noteRead) {
            glm::vec3 p = player_.position();
            int pcx = (int)std::floor(p.x / world::kCellSize);
            int pcz = (int)std::floor(p.z / world::kCellSize);
            unsigned h = (unsigned)(options_.seed * 2654435761u) ^ (unsigned)(pcx * 73856093) ^
                         (unsigned)(pcz * 19349663);
            int dir = (int)(h % 4);
            int dist = 1 + (int)((h >> 3) % 2);
            int dx = (dir == 0) ? dist : (dir == 1 ? -dist : 0);
            int dz = (dir == 2) ? dist : (dir == 3 ? -dist : 0);
            level_.placeExitCell(pcx + dx, pcz + dz);
            pickupText_ = "SOMEWHERE, A DOOR";
            pickupFlash_ = 3.5f;
        }
    }
    pickUpNearby();
    updateFlashlight(dt);
    updateDirector(dt);

    // Out of breath: real recorded breathing, tied to how hard the player has
    // been running, and only while it still matters.
    if (breathTimer_ > 0.0f) breathTimer_ -= dt;
    if (breathSound_ >= 0 && breathTimer_ <= 0.0f) {
        float st = player_.stamina01();
        if (st < 0.55f) {
            float gain = 0.12f + 0.42f * (1.0f - st / 0.55f);
            audio_.playAt(breathSound_, player_.eyePosition(), gain * stepGain(), 0.94f + 0.12f * (1.0f - st), true);
            breathTimer_ = 2.6f + 1.6f * (st / 0.55f);
        }
    }
    if (pickupFlash_ > 0.0f) pickupFlash_ = std::max(0.0f, pickupFlash_ - dt);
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
    if (level_.hasPanel() && level_.panel().collisionIndex == hit.boxIndex) {
        target_ = Target::Panel;
        targetIndex_ = 0;
        return;
    }
    for (size_t i = 0; i < level_.inspectables().size(); i++) {
        if (level_.inspectables()[i].collisionIndex == hit.boxIndex) {
            target_ = Target::Inspect;
            targetIndex_ = (int)i;
            return;
        }
    }
}

// ---------------------------------------------------------------------------
// Phase 7: inventory and the electrical panel.
// ---------------------------------------------------------------------------
int Game::itemCount(int kind) const {
    if (kind < 0 || kind >= (int)ItemKind::Count) return 0;
    return inventory_[kind];
}

void Game::addItem(int kind, int n) {
    if (kind < 0 || kind >= (int)ItemKind::Count) return;
    inventory_[kind] += n;
    if (inventory_[kind] < 0) inventory_[kind] = 0;
}

bool Game::consumeItem(int kind) {
    if (itemCount(kind) <= 0) return false;
    inventory_[kind]--;
    return true;
}

void Game::showReading(const std::string& title, const std::string& body) {
    reading_ = true;
    readingTitle_ = title;
    readingBody_ = body;
}

void Game::pickUpNearby() {
    glm::vec3 pp = player_.position();
    for (Item& it : level_.items()) {
        if (it.taken) continue;
        glm::vec2 d(it.position.x - pp.x, it.position.z - pp.z);
        if (glm::length(d) > 0.9f) continue;
        if (std::fabs(it.position.y - pp.y) > 1.7f) continue;
        it.taken = true;
        addItem((int)it.kind);
        pickupText_ = it.name;
        pickupFlash_ = 2.8f;
        if (pickupSound_ >= 0) audio_.playAt(pickupSound_, it.position, 0.55f * sfxGain(), 1.0f, false);
        LOG_INFO("picked up %s (now %d)", it.name.c_str(), itemCount((int)it.kind));
    }
}

void Game::usePanel() {
    if (!level_.hasPanel()) return;
    BreakerPanel& p = level_.panel();
    if (!p.coverOpen) {
        if (itemCount((int)ItemKind::Screwdriver) <= 0) {
            showReading("MAIN PANEL",
                        "A grey steel cabinet, bolted to the floor.\n\n"
                        "The cover is held on by two flathead screws. Without a screwdriver\n"
                        "there is no way in.");
            return;
        }
        p.coverOpen = true;
        if (switchSound_ >= 0)
            audio_.playAt(switchSound_, p.position + glm::vec3(0.0f, 1.4f, 0.0f), 0.5f * sfxGain(), 1.0f, false);
        showReading("MAIN PANEL",
                    "The cover comes off with two screws.\n\n"
                    "Four breakers inside, all of them down. The fuse carrier is empty.\n\n"
                    "Somebody has written the circuit numbers on the inside of the door.");
        return;
    }
    panelOpen_ = true;
    inventoryOpen_ = false;
    platform_->setCursorCaptured(false);
}

bool Game::installFuse() {
    if (!level_.hasPanel()) return false;
    BreakerPanel& p = level_.panel();
    if (p.hasFuse) return false;
    if (!consumeItem((int)ItemKind::Fuse)) return false;
    p.hasFuse = true;
    if (switchSound_ >= 0)
        audio_.playAt(switchSound_, p.position + glm::vec3(0.0f, 1.3f, 0.0f), 0.5f * sfxGain(), 0.9f, false);
    LOG_INFO("panel: fuse fitted");
    return true;
}

void Game::toggleBreaker(int circuit) {
    if (!level_.hasPanel()) return;
    BreakerPanel& p = level_.panel();
    if (circuit < 0 || circuit >= p.circuits) return;
    if (p.powered) return;
    p.mask ^= (1 << circuit);
    p.tripped = false;
    if (switchSound_ >= 0)
        audio_.playAt(switchSound_, p.position + glm::vec3(0.0f, 1.3f, 0.0f), 0.35f * sfxGain(), 1.1f, false);
}

void Game::throwMainLever() {
    if (!level_.hasPanel()) return;
    BreakerPanel& p = level_.panel();
    bool wasPowered = p.powered;
    level_.throwMain();
    if (p.powered && !wasPowered) {
        if (powerSound_ >= 0)
            audio_.playAt(powerSound_, p.position + glm::vec3(0.0f, 1.4f, 0.0f), 0.75f * sfxGain(), 1.0f, false);
        LOG_INFO("panel: power restored");
    } else if (p.tripped) {
        if (switchSound_ >= 0)
            audio_.playAt(switchSound_, p.position + glm::vec3(0.0f, 1.4f, 0.0f), 0.9f * sfxGain(), 0.7f, false);
        LOG_INFO("panel: main tripped");
    }
}

// ---------------------------------------------------------------------------
// Phase 8: the encounter director. Long quiet periods, never the same trick
// twice in a row, and everything decided by one seeded generator so a run can
// be reproduced.
// ---------------------------------------------------------------------------
unsigned Game::nextDirectorRand() {
    directorRng_ = directorRng_ * 1664525u + 1013904223u;
    return (directorRng_ >> 8) & 0xFFFFu;
}

void Game::resetDirector() {
    directorRng_ = (unsigned)options_.seed * 2654435761u + 7u;
    directorTimer_ = 45.0f;
    directorClock_ = 0.0f;
    directorLast_ = directorPrev_ = -1;
    figureTimer_ = 0.0f;
    figureFade_ = 0.0f;
    stutterIndex_ = -1;
    stutterTimer_ = 0.0f;
    directorLog_.clear();
    level_.setFigure(glm::vec3(0.0f), 0.0f, 0.0f);
}

bool Game::directorSpot(glm::vec3& out, float minDist, float maxDist, bool needSight) {
    glm::vec3 eye = player_.eyePosition();
    // Candidate points: the middle of every room and corridor, which is where a
    // sight line down a space actually exists.
    std::vector<glm::vec3> candidates;
    const Layout& L = level_.layout();
    for (const RoomRect& r : L.rooms)
        candidates.push_back(glm::vec3((r.x0 + r.x1) * 0.5f, 0.0f, (r.z0 + r.z1) * 0.5f));
    for (const CorridorRect& c : L.corridors) {
        candidates.push_back(glm::vec3((c.x0 + c.x1) * 0.5f, 0.0f, (c.z0 + c.z1) * 0.5f));
        if (c.alongX)
            candidates.push_back(glm::vec3((c.x0 + c.x1) * 0.5f, 0.0f, c.z0 + (c.z1 - c.z0) * 0.5f));
        else
            candidates.push_back(glm::vec3(c.x0 + (c.x1 - c.x0) * 0.5f, 0.0f, (c.z0 + c.z1) * 0.5f));
    }
    for (const Fixture& f : level_.fixtures())
        candidates.push_back(glm::vec3(f.position.x, 0.0f, f.position.z));

    std::vector<glm::vec3> inRange;
    for (const glm::vec3& p : candidates) {
        float d = glm::length(glm::vec2(p.x - eye.x, p.z - eye.z));
        if (d < minDist || d > maxDist) continue;
        inRange.push_back(p);
    }
    if (inRange.empty()) return false;
    for (int tries = 0; tries < 14 && !inRange.empty(); tries++) {
        size_t pick = nextDirectorRand() % inRange.size();
        glm::vec3 foot = inRange[pick];
        inRange.erase(inRange.begin() + (long)pick);
        if (!needSight) {
            out = foot;
            return true;
        }
        // The spot must have a floor under it and a clear line to the eye.
        RayHit floorHit = level_.collision().raycast(foot + glm::vec3(0.0f, 0.5f, 0.0f),
                                                     glm::vec3(0.0f, -1.0f, 0.0f), 1.2f);
        if (!floorHit.hit) continue;
        glm::vec3 dir = foot + glm::vec3(0.0f, 1.1f, 0.0f) - eye;
        float dist = glm::length(dir);
        if (dist < 0.5f) continue;
        RayHit hit = level_.collision().raycast(eye, dir / dist, dist - 0.4f);
        if (hit.hit) continue;   // something in the way
        out = foot;
        return true;
    }
    return false;
}

int Game::pickDirectorKind() {
    int options[4];
    int n = 0;
    for (int k = 0; k < 4; k++)
        if (k != directorLast_ && k != directorPrev_) options[n++] = k;
    if (n == 0) return 0;
    return options[nextDirectorRand() % (unsigned)n];
}

bool Game::fireDirectorEvent(int kind) {
    glm::vec3 spot(0.0f);
    if (kind == 0) {
        // Something happens somewhere else in the building.
        if (!directorSpot(spot, 16.0f, 45.0f, false)) return false;
        bool creak = (nextDirectorRand() % 2) == 0;
        if (creak && doorSound_ >= 0)
            audio_.playAt(doorSound_, spot + glm::vec3(0.0f, 1.0f, 0.0f), 0.22f * sfxGain(), 0.82f, false);
        else if (dripSound_ >= 0)
            audio_.playAt(dripSound_, spot + glm::vec3(0.0f, 1.2f, 0.0f), 0.30f * sfxGain(), 0.75f, false);
    } else if (kind == 1) {
        // A light decides to misbehave for a while.
        if (!directorSpot(spot, 3.0f, 14.0f, true)) return false;
        int best = -1;
        float bestD = 1e9f;
        for (size_t i = 0; i < level_.fixtures().size(); i++) {
            const glm::vec3& p = level_.fixtures()[i].position;
            float d = glm::length(glm::vec2(p.x - spot.x, p.z - spot.z));
            if (d < bestD) {
                bestD = d;
                best = (int)i;
            }
        }
        if (best < 0) return false;
        if (stutterIndex_ >= 0) level_.fixtures()[stutterIndex_].state = stutterSaved_;
        stutterIndex_ = best;
        stutterSaved_ = level_.fixtures()[best].state;
        level_.fixtures()[best].state = 1;
        stutterTimer_ = 5.0f + (float)(nextDirectorRand() % 5);
    } else {
        // A figure at the far end of the room, facing you.
        if (!directorSpot(spot, 5.0f, 24.0f, true)) return false;
        figurePos_ = spot;
        figureTimer_ = 7.0f;
        figureFade_ = 1.0f;
        if (kind == 3) {
            if (doorSound_ >= 0)
                audio_.playAt(doorSound_, spot + glm::vec3(0.0f, 1.0f, 0.0f), 0.18f * sfxGain(), 0.62f, false);
            if (stutterIndex_ >= 0) level_.fixtures()[stutterIndex_].state = stutterSaved_;
            stutterIndex_ = -1;
        }
    }
    directorPrev_ = directorLast_;
    directorLast_ = kind;
    directorLog_.push_back({directorClock_, kind});
    LOG_INFO("director: event %d at (%.1f, %.1f), %zu total", kind, spot.x, spot.z, directorLog_.size());
    return true;
}

void Game::updateDirector(float dt) {
    if (stutterTimer_ > 0.0f) {
        stutterTimer_ -= dt;
        if (stutterTimer_ <= 0.0f && stutterIndex_ >= 0 && stutterIndex_ < (int)level_.fixtures().size()) {
            level_.fixtures()[stutterIndex_].state = stutterSaved_;
            stutterIndex_ = -1;
        }
    }
    if (figureTimer_ > 0.0f) {
        figureTimer_ -= dt;
        glm::vec3 eye = player_.eyePosition();
        glm::vec3 to(figurePos_.x - eye.x, 0.0f, figurePos_.z - eye.z);
        float d = glm::length(to);
        glm::vec3 fwd = player_.forward();
        float facing = d > 0.01f ? glm::dot(glm::normalize(to), glm::normalize(glm::vec3(fwd.x, 0.0f, fwd.z)))
                                 : 1.0f;
        // Gone the moment you look away or walk towards it.
        if (d < 7.5f || facing < 0.35f) figureTimer_ = 0.0f;
        level_.setFigure(figurePos_, std::atan2(eye.x - figurePos_.x, eye.z - figurePos_.z), figureFade_);
        if (figureTimer_ <= 0.0f) {
            figureFade_ = 0.0f;
            level_.setFigure(figurePos_, 0.0f, 0.0f);
        }
    }
    if (!horrorEnabled_ || state_ != State::Playing) return;
    directorClock_ += dt;
    directorTimer_ -= dt;
    if (directorTimer_ > 0.0f) return;
    // A pick that found nowhere to happen costs a few seconds, not a whole
    // quiet window; a real event is followed by a long silence.
    if (fireDirectorEvent(pickDirectorKind()))
        directorTimer_ = 40.0f + (float)(nextDirectorRand() % 70);   // 40..110 s of quiet
    else
        directorTimer_ = 3.0f + (float)(nextDirectorRand() % 5);
}

void Game::toggleFlashlight() {
    if (!flashlightOn_ && flashlightBattery_ <= 0.02f) {
        if (consumeItem((int)ItemKind::Battery)) {
            flashlightBattery_ = 1.0f;
            flashlightOn_ = true;
            pickupText_ = "FRESH CELL IN THE FLASHLIGHT";
            pickupFlash_ = 3.0f;
            if (switchSound_ >= 0)
                audio_.playAt(switchSound_, player_.eyePosition(), 0.5f * sfxGain(), 1.2f, true);
            LOG_INFO("flashlight: cell replaced, battery %.2f", flashlightBattery_);
        } else {
            pickupText_ = "FLASHLIGHT DEAD - NO SPARE CELL";
            pickupFlash_ = 3.0f;
        }
        return;
    }
    flashlightOn_ = !flashlightOn_;
    if (switchSound_ >= 0) audio_.playAt(switchSound_, player_.eyePosition(), 0.45f * sfxGain(), 1.35f, true);
}

void Game::adjustFlashlight(float delta) {
    flashlightBrightness_ = std::max(0.25f, std::min(1.6f, flashlightBrightness_ + delta));
}

void Game::updateFlashlight(float dt) {
    if (!flashlightOn_) return;
    if (flashlightBattery_ > 0.0f) {
        flashlightBattery_ = std::max(0.0f, flashlightBattery_ - dt / 540.0f);
        if (flashlightBattery_ <= 0.0f) {
            flashlightOn_ = false;
            pickupText_ = "THE FLASHLIGHT DIES";
            pickupFlash_ = 3.5f;
        }
    }
}

void Game::openInventory() {
    inventoryOpen_ = true;
    panelOpen_ = false;
    platform_->setCursorCaptured(false);
}

void Game::closeInventory() {
    inventoryOpen_ = false;
    if (state_ == State::Playing) platform_->setCursorCaptured(true);
}

void Game::renderScene(const glm::mat4& view, const glm::mat4& proj, const glm::vec3& eye,
                       const glm::vec3& cameraPos) {
    FogSettings fog;
    fog.color = glm::vec3(0.085f, 0.078f, 0.058f);
    fog.density = settings_.fogDensity();
    renderer_.beginScene(view, proj, cameraPos, fog, settings_.ambient());
    renderer_.setLights(level_.lights());
    {
        // Handheld beam: held slightly right and below the eye, and it sways a
        // little with each step so it never feels welded to the camera.
        float t = (float)platform_->timeSeconds();
        float move = std::min(1.0f, player_.speed() / 2.4f);
        glm::vec3 fwd = state_ == State::Title ? glm::vec3(1.0f, 0.0f, 0.0f) : player_.forward();
        glm::vec3 right = glm::normalize(glm::cross(fwd, glm::vec3(0.0f, 1.0f, 0.0f)));
        glm::vec3 up(0.0f, 1.0f, 0.0f);
        float sway = std::sin(t * 7.4f) * 0.020f * move;
        float bob = std::cos(t * 3.7f) * 0.012f * move;
        glm::vec3 origin = cameraPos + fwd * 0.22f + right * 0.16f - up * 0.20f;
        glm::vec3 dir = glm::normalize(fwd + right * sway + up * bob);
        float power = 0.0f;
        if (flashlightOn_ && flashlightBattery_ > 0.0f && state_ != State::Title) {
            float fade = flashlightBattery_ > 0.25f ? 1.0f : (0.45f + 0.55f * flashlightBattery_ / 0.25f);
            power = flashlightBrightness_ * 3.2f * fade;
        }
        renderer_.setFlashlight(origin, dir, power, 18.0f, 0.94f, 0.70f);
    }
    level_.draw(renderer_, materials_);
    renderer_.endScene();
    (void)eye;
}

void Game::renderFrame(bool drawUI) {
    // The drawable can change without the game asking: a window drag, a mode
    // change, or starting up from a fullscreen setting. Whenever it does, the
    // render targets are rebuilt at the new size and the viewport follows, so
    // the image always fills the window instead of sitting in a corner.
    if (renderer_.windowWidth() != platform_->width() ||
        renderer_.windowHeight() != platform_->height()) {
        float scale = settings_.renderScale;
        if (platform_->width() > 1280) scale *= 1280.0f / (float)platform_->width();
        renderer_.resize(platform_->width(), platform_->height(), scale);
        LOG_INFO("drawable %dx%d, internal %dx%d", platform_->width(), platform_->height(),
                 renderer_.internalWidth(), renderer_.internalHeight());
    }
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
    ui_.begin(w, h, frameInput_);
    if (state_ == State::Title) drawTitle();
    else if (state_ == State::Credits) drawCredits();
    else if (state_ == State::Ending) {
        drawHUD();
        drawEnding();
    } else {
        drawHUD();
        if (state_ == State::Paused) drawPause();
        if (state_ == State::Settings) drawSettings();
        if (state_ == State::Playing && panelOpen_) drawPanel();
        if (state_ == State::Playing && inventoryOpen_) drawInventory();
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
            const Inspectable& ins = level_.inspectables()[targetIndex_];
            prompt = (ins.prompt == "EXAMINE EXIT") ? "[E] GO THROUGH"
                                                    : std::string("[E] ") + ins.prompt;
        } else if (target_ == Target::Panel) {
            prompt = level_.panel().coverOpen ? "[E] USE PANEL" : "[E] PANEL COVER";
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

    drawInventoryStrip();

    if (flashlightOn_) {
        float barW = 92.0f, barH = 4.0f;
        float x = w - barW - 22.0f, y = h - 30.0f;
        ui_.rect({x, y, barW, barH}, glm::vec4(0.10f, 0.10f, 0.09f, 0.75f));
        glm::vec4 col = flashlightBattery_ > 0.25f ? glm::vec4(0.85f, 0.82f, 0.60f, 0.95f)
                                                   : glm::vec4(0.80f, 0.35f, 0.25f, 0.95f);
        ui_.rect({x, y, barW * flashlightBattery_, barH}, col);
        ui_.text(x - 10.0f, y - 4.0f, 12.0f, glm::vec4(0.70f, 0.68f, 0.56f, 0.9f), "FLASHLIGHT", ALIGN_RIGHT);
    }

    // "PICKED UP" flash, so a pickup is never silent.
    if (pickupFlash_ > 0.0f) {
        float alpha = std::min(1.0f, pickupFlash_ * 0.7f);
        ui_.text(w * 0.5f, h * 0.62f, 16.0f, glm::vec4(0.92f, 0.88f, 0.70f, alpha),
                 std::string("PICKED UP: ") + pickupText_, ALIGN_CENTER);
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

// ---------------------------------------------------------------------------
// Phase 10: key bindings. One redirect per action, applied to the raw input
// once per frame.
// ---------------------------------------------------------------------------
std::string Game::keyLabel(int key) const {
    struct Named { int code; const char* text; };
    static const Named table[] = {
        {32, "SPACE"},   {39, "'"},       {44, ","},        {45, "-"},       {46, "."},
        {47, "/"},       {48, "0"},       {49, "1"},        {50, "2"},       {51, "3"},
        {52, "4"},       {53, "5"},       {54, "6"},        {55, "7"},       {56, "8"},
        {57, "9"},       {59, ";"},       {61, "="},        {256, "ESC"},    {257, "ENTER"},
        {258, "TAB"},    {259, "BACKSPACE"},{262, "RIGHT"},  {263, "LEFT"},   {264, "DOWN"},
        {265, "UP"},     {340, "L SHIFT"}, {341, "L CTRL"},  {342, "L ALT"},  {344, "R SHIFT"},
        {345, "R CTRL"}, {346, "R ALT"},   {290, "F1"},      {291, "F2"},     {292, "F3"},
        {293, "F4"},     {294, "F5"},      {295, "F6"},      {296, "F7"},     {297, "F8"},
        {298, "F9"},     {299, "F10"},     {300, "F11"},     {301, "F12"},
    };
    for (const Named& n : table)
        if (n.code == key) return n.text;
    if (key >= 'A' && key <= 'Z') return std::string(1, (char)key);
    char buf[24];
    std::snprintf(buf, sizeof(buf), "KEY %d", key);
    return buf;
}

InputState Game::mapInput(const InputState& raw) const {
    InputState out;
    for (int i = 0; i < MOUSE_COUNT; i++) {
        out.mouseDown[i] = raw.mouseDown[i];
        out.mousePressed[i] = raw.mousePressed[i];
        out.mouseReleased[i] = raw.mouseReleased[i];
    }
    out.mouseX = raw.mouseX;
    out.mouseY = raw.mouseY;
    out.mouseDX = raw.mouseDX;
    out.mouseDY = raw.mouseDY;
    out.scroll = raw.scroll;

    static const int canonical[BIND_COUNT] = {KEY_W,  KEY_S,   KEY_A,    KEY_D,
                                              KEY_LEFT_SHIFT, KEY_LEFT_CONTROL, KEY_LEFT_ALT,
                                              KEY_E,  KEY_F,   KEY_TAB,  KEY_ESCAPE};
    auto set = [&](int slot, int from) {
        if (slot < 0 || slot >= KEY_COUNT || from < 0 || from >= KEY_COUNT) return;
        out.down[slot] |= raw.down[from];
        out.pressed[slot] |= raw.pressed[from];
        out.released[slot] |= raw.released[from];
    };
    for (int a = 0; a < BIND_COUNT; a++) set(canonical[a], settings_.bind[a]);

    // The extra default keys only work while the action still has its default
    // binding, so a rebound key never fires two actions.
    if (settings_.bind[BIND_SPRINT] == KEY_LEFT_SHIFT) set(KEY_RIGHT_SHIFT, KEY_RIGHT_SHIFT);
    if (settings_.bind[BIND_CROUCH] == KEY_LEFT_CONTROL) set(KEY_C, KEY_C);
    if (settings_.bind[BIND_INVENTORY] == KEY_TAB) set(KEY_I, KEY_I);

    // Keys that are never rebindable.
    const int fixed[] = {KEY_ENTER, KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN,
                         KEY_F3, KEY_F5, KEY_F8, KEY_F9, KEY_F11};
    for (int k : fixed) set(k, k);
    return out;
}

void Game::beginRebind(int action) {
    if (action < 0 || action >= BIND_COUNT) return;
    rebindAction_ = action;
    rebindMessage_.clear();
    rebindMessageTimer_ = 0.0f;
    platform_->setCursorCaptured(false);
}

void Game::captureRebindKey() {
    if (rebindAction_ < 0) return;
    const InputState& raw = platform_->input();
    if (raw.keyPressed(KEY_ESCAPE)) {
        rebindAction_ = -1;
        rebindMessage_ = "REBIND CANCELLED";
        rebindMessageTimer_ = 2.0f;
        return;
    }
    for (int k = 0; k < KEY_COUNT; k++) {
        if (!raw.pressed[k]) continue;
        int other = settings_.bindingConflict(rebindAction_, k);
        if (other >= 0) {
            rebindMessage_ = std::string(keyLabel(k)) + " IS ALREADY " + bindingLabel(other);
            rebindMessageTimer_ = 3.0f;
            return;                       // keep waiting for another key
        }
        settings_.bind[rebindAction_] = k;
        rebindMessage_ = std::string(bindingLabel(rebindAction_)) + " = " + keyLabel(k);
        rebindMessageTimer_ = 2.5f;
        rebindAction_ = -1;
        settings_.save("settings.cfg");
        return;
    }
}

void Game::drawInventoryStrip() {
    const char* shortNames[4] = {"FUSE", "BATTERY", "KEY", "SCREWDRIVER"};
    std::string line;
    for (int i = 0; i < 4; i++) {
        int n = itemCount(i);
        if (n <= 0) continue;
        if (!line.empty()) line += "    ";
        line += std::string(shortNames[i]) + " x" + std::to_string(n);
    }
    float h = (float)ui_.screenHeight();
    if (line.empty()) {
        ui_.text(18.0f, h - 62.0f, 13.0f, glm::vec4(0.55f, 0.53f, 0.45f, 0.8f), "TAB  INVENTORY");
        return;
    }
    ui_.text(18.0f, h - 62.0f, 13.0f, glm::vec4(0.86f, 0.83f, 0.68f, 0.92f), line);
}

void Game::drawInventory() {
    float w = (float)ui_.screenWidth();
    float h = (float)ui_.screenHeight();
    ui_.rect({0, 0, w, h}, glm::vec4(0.0f, 0.0f, 0.0f, 0.55f));

    float pw = std::min(620.0f, w - 80.0f);
    float ph = 392.0f;
    Rect box{w * 0.5f - pw * 0.5f, h * 0.5f - ph * 0.5f, pw, ph};
    ui_.rect(box, kPanel);
    ui_.rectOutline(box, glm::vec4(0.45f, 0.40f, 0.30f, 0.9f), 1.0f);
    ui_.text(box.x + 24.0f, box.y + 18.0f, 20.0f, kAmber, "INVENTORY");
    ui_.text(box.x + pw - 24.0f, box.y + 22.0f, 13.0f, kDim, "TAB OR ESC TO CLOSE", ALIGN_RIGHT);

    const char* names[4] = {"CERAMIC FUSE", "BATTERY", "BRASS KEY", "FLATHEAD SCREWDRIVER"};
    const char* descs[4] = {
        "Fits the empty carrier in the main panel.",
        "A part-used cell. Fits the handheld flashlight.",
        "Opens the padlock on the steel supply cabinet.",
        "Opens the screwed cover on the main panel.",
    };
    float y = box.y + 58.0f;
    for (int i = 0; i < 4; i++) {
        int n = itemCount(i);
        Rect row{box.x + 24.0f, y, pw - 48.0f, 34.0f};
        ui_.rect(row, glm::vec4(0.10f, 0.10f, 0.085f, n > 0 ? 0.95f : 0.55f));
        if (i == inventorySel_) ui_.rectOutline(row, glm::vec4(0.78f, 0.68f, 0.42f, 0.9f), 1.0f);
        ui_.text(row.x + 12.0f, y + 9.0f, 15.0f, n > 0 ? kInk : kDim, names[i]);
        char cnt[24];
        std::snprintf(cnt, sizeof(cnt), "x%d", n);
        ui_.text(row.x + row.w - 12.0f, y + 9.0f, 15.0f, n > 0 ? kInk : kDim, cnt, ALIGN_RIGHT);
        if (frameInput_.mouseClicked(MOUSE_LEFT) && row.contains(ui_.mouseX(), ui_.mouseY()))
            inventorySel_ = i;
        y += 38.0f;
    }
    y += 10.0f;
    ui_.text(box.x + 26.0f, y, 15.0f, glm::vec4(0.90f, 0.86f, 0.72f, 1.0f), names[inventorySel_]);
    ui_.text(box.x + 26.0f, y + 26.0f, 14.0f, kDim, descs[inventorySel_]);
    ui_.drawCursor(glm::vec4(0.95f, 0.92f, 0.80f, 1.0f));
}

void Game::drawPanel() {
    float w = (float)ui_.screenWidth();
    float h = (float)ui_.screenHeight();
    ui_.rect({0, 0, w, h}, glm::vec4(0.0f, 0.0f, 0.0f, 0.55f));

    const BreakerPanel& p = level_.panel();
    float pw = std::min(560.0f, w - 80.0f);
    float ph = 434.0f;
    Rect box{w * 0.5f - pw * 0.5f, h * 0.5f - ph * 0.5f, pw, ph};
    ui_.rect(box, kPanel);
    ui_.rectOutline(box, glm::vec4(0.45f, 0.40f, 0.30f, 0.9f), 1.0f);
    ui_.text(box.x + 24.0f, box.y + 18.0f, 20.0f, kAmber, "MAIN PANEL");
    ui_.text(box.x + pw - 24.0f, box.y + 22.0f, 13.0f, kDim, "ESC TO CLOSE", ALIGN_RIGHT);

    float x = box.x + 26.0f;
    float cw = pw - 52.0f;
    float y = box.y + 62.0f;

    ui_.text(x, y + 9.0f, 15.0f, kInk, "FUSE CARRIER");
    bool haveSpare = itemCount((int)ItemKind::Fuse) > 0;
    std::string fuseLabel = p.hasFuse ? "FUSE FITTED" : (haveSpare ? "FIT SPARE FUSE" : "EMPTY");
    if (ui_.button(300, {x + cw - 190.0f, y, 190.0f, 32.0f}, fuseLabel, 15.0f,
                   !p.hasFuse && haveSpare)) {
        installFuse();
    }
    y += 46.0f;

    for (int i = 0; i < p.circuits; i++) {
        bool on = ((p.mask >> i) & 1) != 0;
        std::string label = std::string("CIRCUIT ") + (char)('1' + i);
        ui_.text(x, y + 9.0f, 16.0f, kInk, label);
        if (ui_.button(310 + i, {x + cw - 190.0f, y, 190.0f, 32.0f}, on ? "ON" : "OFF", 16.0f, on))
            toggleBreaker(i);
        y += 40.0f;
    }

    y += 10.0f;
    if (ui_.button(320, {x, y, cw, 40.0f}, "THROW MAIN", 17.0f, !p.powered)) throwMainLever();
    y += 54.0f;

    const char* status = "ALL BREAKERS DOWN";
    glm::vec4 colour = kDim;
    if (p.powered) {
        status = "POWER RESTORED - THIS WING IS LIVE";
        colour = glm::vec4(0.55f, 0.85f, 0.50f, 1.0f);
    } else if (p.tripped) {
        status = "MAIN TRIPPED - EVERY BREAKER DOWN AGAIN";
        colour = glm::vec4(0.90f, 0.45f, 0.32f, 1.0f);
    } else if (!p.hasFuse) {
        status = "NO FUSE IN THE CARRIER";
        colour = glm::vec4(0.85f, 0.72f, 0.40f, 1.0f);
    }
    ui_.text(x, y, 15.0f, colour, status);
    ui_.drawCursor(glm::vec4(0.95f, 0.92f, 0.80f, 1.0f));
}

bool Game::levelCompleted() const {
    std::FILE* f = std::fopen("save/complete.txt", "rb");
    if (!f) return false;
    std::fclose(f);
    return true;
}

void Game::writeCompletionMarker() {
#ifdef _WIN32
    CreateDirectoryA("save", nullptr);
#else
    mkdir("save", 0755);
#endif
    std::FILE* f = std::fopen("save/complete.txt", "wb");
    if (!f) return;
    std::fprintf(f, "level=0\nseed=%d\nfinished=%.1f\n", options_.seed, elapsed_);
    std::fclose(f);
}

// The exit is a place, not a cutscene: the player walks up to the service door
// and steps through, and the level ends on that.
void Game::startEnding(int nextLevel) {
    endingNextLevel_ = nextLevel;
    endingTimer_ = 0.0f;
    endingStage_ = 0;
    state_ = State::Ending;
    platform_->setCursorCaptured(false);
    reading_ = false;
    panelOpen_ = false;
    inventoryOpen_ = false;
    writeCompletionMarker();
    LOG_INFO("ending: level 0 cleared, next level %d, elapsed %.1f s", nextLevel, elapsed_);
}

void Game::drawEnding() {
    float w = (float)ui_.screenWidth();
    float h = (float)ui_.screenHeight();
    float fade = std::min(1.0f, endingTimer_ / 2.0f);
    ui_.rect({0, 0, w, h}, glm::vec4(0.0f, 0.0f, 0.0f, fade));

    // Three short lines, then the level card. Each one arrives on its own row.
    struct Line { float at; const char* text; };
    const Line lines[3] = {
        {2.2f, "The door gives."},
        {4.4f, "Cold air. Rain on concrete, somewhere above."},
        {6.8f, "The buzzing stops behind you."},
    };
    float y = h * 0.34f;
    for (int i = 0; i < 3; i++) {
        if (endingTimer_ < lines[i].at) continue;
        float a = std::min(1.0f, (endingTimer_ - lines[i].at) * 1.6f);
        ui_.text(w * 0.5f, y + (float)i * 34.0f, 18.0f, glm::vec4(0.88f, 0.85f, 0.74f, a),
                 lines[i].text, ALIGN_CENTER);
    }
    if (endingTimer_ > 9.6f) {
        float a = std::min(1.0f, (endingTimer_ - 9.6f) * 1.4f);
        ui_.text(w * 0.5f, h * 0.60f, 34.0f, glm::vec4(0.92f, 0.88f, 0.72f, a), "LEVEL 0", ALIGN_CENTER);
        ui_.text(w * 0.5f, h * 0.60f + 44.0f, 14.0f, glm::vec4(0.72f, 0.70f, 0.56f, a), "CLEARED",
                 ALIGN_CENTER);
    }
    if (endingTimer_ > 13.0f) {
        float a = std::min(1.0f, (endingTimer_ - 13.0f) * 2.0f);
        ui_.text(w * 0.5f, h * 0.80f, 15.0f, glm::vec4(0.72f, 0.69f, 0.56f, a), "PRESS ENTER",
                 ALIGN_CENTER);
        if (frameInput_.keyPressed(KEY_ENTER) || frameInput_.mouseClicked(MOUSE_LEFT)) {
            state_ = State::Title;
            menuCamTime_ = 0.0f;
        }
    }
    ui_.drawCursor(glm::vec4(0.95f, 0.92f, 0.80f, 1.0f));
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
    if (levelCompleted()) {
        ui_.text(w * 0.5f, by + (bh + 10.0f) * 3.0f + bh + 14.0f, 13.0f,
                 glm::vec4(0.62f, 0.72f, 0.50f, 0.95f), "LEVEL 0 CLEARED", ALIGN_CENTER);
    }
    if (ui_.button(2, {bx, by + bh + 10.0f, bw, bh}, "SETTINGS", 18.0f)) {
        settingsReturn_ = State::Title;
        state_ = State::Settings;
    }
    if (ui_.button(5, {bx, by + (bh + 10.0f) * 2.0f, bw, bh}, "CREDITS", 18.0f)) {
        state_ = State::Credits;
    }
    if (ui_.button(3, {bx, by + (bh + 10.0f) * 3.0f, bw, bh}, "QUIT", 18.0f)) {
        platform_->requestClose();
    }

    ui_.text(w * 0.5f, h - 92.0f, 13.0f, glm::vec4(0.58f, 0.56f, 0.48f, 0.9f),
             "WASD MOVE   MOUSE LOOK   SHIFT SPRINT   CTRL CROUCH   E INTERACT   F FLASHLIGHT   TAB INVENTORY   ESC PAUSE",
             ALIGN_CENTER);
    ui_.text(w - 18.0f, h - 26.0f, 11.0f, glm::vec4(0.42f, 0.41f, 0.35f, 0.85f), std::string("BUILD ") + kBuildVersion, ALIGN_RIGHT);
    ui_.drawCursor(glm::vec4(0.95f, 0.92f, 0.80f, 1.0f));
}

void Game::drawCredits() {
    float w = (float)ui_.screenWidth();
    float h = (float)ui_.screenHeight();
    ui_.rect({0, 0, w, h}, glm::vec4(0.02f, 0.018f, 0.012f, 0.96f));
    ui_.text(w * 0.5f, 34.0f, 30.0f, kAmber, "CREDITS", ALIGN_CENTER);

    float x = 70.0f;
    float y = 96.0f;
    float lh = 19.0f;
    auto line = [&](const std::string& s, const glm::vec4& c, float size) {
        ui_.text(x, y, size, c, s);
        y += lh;
    };
    glm::vec4 head(0.90f, 0.86f, 0.70f, 1.0f);
    glm::vec4 body(0.78f, 0.76f, 0.66f, 0.95f);
    glm::vec4 dimc(0.58f, 0.56f, 0.48f, 0.9f);

    line("AUDIO - every sound is a real recording, nothing is synthesised", head, 16.0f);
    line("Footsteps            Ogrebane, opengameart.org/content/footsteps-0 (CC0)", body, 14.0f);
    line("Footsteps            AntumDeluge, opengameart.org/content/footsteps-leather-cloth-armor (CC0)", body, 14.0f);
    line("Room tone            Loopable Dungeon Ambience, opengameart.org/content/loopable-dungeon-ambience (CC0)", body, 14.0f);
    line("Fluorescent buzz     Electric Buzz, opengameart.org/content/electric-buzz (CC0)", body, 14.0f);
    line("Door creak           Creaky Light Wooden Door, opengameart.org/content/creaky-light-wooden-door (CC-BY 3.0)", body, 14.0f);
    line("Water drip           Dripping Water, opengameart.org/content/dripping-water (CC-BY 3.0)", body, 14.0f);
    line("Breathing            Breathing Tired, opengameart.org/content/breathing-tired (CC0)", body, 14.0f);
    line("Switches, pickups    Starninjas, opengameart.org/content/10-clicks-and-switches (CC0)", body, 14.0f);
    y += 10.0f;
    line("TEXTURES - wallpaper, carpet, ceiling, trim, door, concrete, paper", head, 16.0f);
    line("Generated in code at load time. No stock images, no scanned assets.", body, 14.0f);
    y += 10.0f;
    line("ENGINE", head, 16.0f);
    line("C++17, OpenGL 3.3 core, GLFW, GLM, OpenAL Soft 1.25.2 (LGPL-2.0), stb_image", body, 14.0f);
    line("Built with CMake. Font: Lato (SIL Open Font License 1.1), embedded in the executable.", body, 14.0f);
    y += 10.0f;
    line(std::string("BUILD ") + kBuildVersion, dimc, 13.0f);

    float bw = 200.0f, bh = 40.0f;
    if (ui_.button(60, {w * 0.5f - bw * 0.5f, h - 66.0f, bw, bh}, "BACK", 17.0f, true)) {
        state_ = State::Title;
    }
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
    float y = panel.y + 56.0f;
    float rowH = 30.0f;
    char value[64];

    // Tabs
    const char* tabs[] = {"GRAPHICS", "AUDIO", "CONTROLS"};
    float tabW = (cw - 16.0f) / 3.0f;
    for (int i = 0; i < 3; i++) {
        if (ui_.button(70 + i, {x + i * (tabW + 8.0f), y, tabW, 32.0f}, tabs[i], 14.0f,
                       settingsTab_ == i))
            settingsTab_ = i;
    }
    y += 44.0f;

    if (settingsTab_ == 0) {
        std::snprintf(value, sizeof(value), "%.1f", settings_.sensitivity);
        ui_.slider(20, {x, y, cw, rowH}, "MOUSE SENSITIVITY", settings_.sensitivity, 0.4f, 8.0f, value);
        y += rowH + 4.0f;
        std::snprintf(value, sizeof(value), "%.0f", settings_.fov);
        ui_.slider(21, {x, y, cw, rowH}, "FIELD OF VIEW", settings_.fov, 60.0f, 100.0f, value);
        y += rowH + 4.0f;
        std::snprintf(value, sizeof(value), "%.0f%%", settings_.renderScale * 100.0f);
        ui_.slider(22, {x, y, cw, rowH}, "RENDER SCALE", settings_.renderScale, 0.5f, 1.0f, value);
        y += rowH + 8.0f;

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
                settings_.renderScale = settings_.presetRenderScale();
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
                platform_->applyVideoMode(settings_.width, settings_.height, settings_.fullscreen,
                                          settings_.vsync);
            }
        }
    } else if (settingsTab_ == 1) {
        std::snprintf(value, sizeof(value), "%.0f%%", settings_.masterVolume * 100.0f);
        if (ui_.slider(23, {x, y, cw, rowH}, "MASTER VOLUME", settings_.masterVolume, 0.0f, 1.0f, value))
            audio_.setLoopGain(0.16f * ambGain());
        y += rowH + 4.0f;
        std::snprintf(value, sizeof(value), "%.0f%%", settings_.ambientVolume * 100.0f);
        if (ui_.slider(80, {x, y, cw, rowH}, "AMBIENT (ROOM TONE, BUZZ)", settings_.ambientVolume, 0.0f,
                       1.0f, value))
            audio_.setLoopGain(0.16f * ambGain());
        y += rowH + 4.0f;
        std::snprintf(value, sizeof(value), "%.0f%%", settings_.effectsVolume * 100.0f);
        ui_.slider(81, {x, y, cw, rowH}, "EFFECTS (DOORS, PICKUPS, DRIPS)", settings_.effectsVolume, 0.0f,
                   1.0f, value);
        y += rowH + 4.0f;
        std::snprintf(value, sizeof(value), "%.0f%%", settings_.footstepsVolume * 100.0f);
        ui_.slider(82, {x, y, cw, rowH}, "FOOTSTEPS", settings_.footstepsVolume, 0.0f, 1.0f, value);
        y += rowH + 12.0f;
        ui_.text(x, y, 13.0f, kDim, "MASTER MULTIPLIES EVERY CHANNEL.");
    } else {
        ui_.text(x, y, 13.0f, kDim, "CLICK A BINDING, THEN PRESS THE KEY. ESC CANCELS.");
        y += 24.0f;
        float bwid = 190.0f;
        for (int a = 0; a < BIND_COUNT; a++) {
            bool waiting = rebindAction_ == a;
            ui_.text(x + 4.0f, y + 8.0f, 14.0f, kInk, bindingLabel(a));
            std::string label = waiting ? "PRESS A KEY..." : keyLabel(settings_.bind[a]);
            if (ui_.button(100 + a, {x + cw - bwid, y, bwid, 28.0f}, label, 14.0f, waiting))
                beginRebind(a);
            y += 32.0f;
        }
        if (ui_.button(120, {x, y + 4.0f, 210.0f, 30.0f}, "RESET TO DEFAULTS", 13.0f)) {
            settings_.resetBindings();
            settings_.save("settings.cfg");
            rebindMessage_ = "BINDINGS RESET";
            rebindMessageTimer_ = 2.0f;
        }
        if (rebindMessageTimer_ > 0.0f)
            ui_.text(x + 226.0f, y + 12.0f, 13.0f, glm::vec4(0.88f, 0.78f, 0.48f, 1.0f), rebindMessage_);
    }

    float by = panel.y + ph - 54.0f;
    if (ui_.button(50, {panel.x + pw - 200.0f, by, 176.0f, 38.0f}, "BACK", 17.0f, true)) {
        applySettings(false);
        settings_.save("settings.cfg");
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

        frameInput_ = mapInput(platform_->input());
        captureRebindKey();
        handleGlobalKeys();
        if (state_ == State::Playing) {
            // Look is applied once per frame; movement runs on fixed steps.
            player_.applyLook(frameInput_.mouseDX, frameInput_.mouseDY, !overlayOpen());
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
        if (state_ == State::Ending) endingTimer_ += dt;

        renderFrame(true);
        platform_->swapBuffers();
        glFinish();
        double frameEnd = platform_->timeSeconds();
        float frameMs = (float)((frameEnd - now) * 1000.0);
        frameMsSmoothed_ = frameMsSmoothed_ * 0.9f + frameMs * 0.1f;
        frameCount_++;
    }
}

// Long-walk harness: walks the endless world for a while, streaming cells in
// and out, and reports distance, loaded cells, frame time and peak memory so
// "it stays flat" is a measurement rather than a claim.
void Game::runWalkTest(int seconds) {
    state_ = State::Playing;
    startNewGame();
    bannerTimer_ = 0.0f;
    LOG_INFO("walk test: %d s, %s world, seed %d", seconds, level_.isEndless() ? "endless" : "bounded",
             options_.seed);

    auto rssKb = []() -> long {
#ifdef __linux__
        std::FILE* f = std::fopen("/proc/self/statm", "r");
        if (!f) return -1;
        long size = 0, resident = 0;
        if (std::fscanf(f, "%ld %ld", &size, &resident) != 2) resident = -1;
        std::fclose(f);
        long pageKb = 4;
        return resident > 0 ? resident * pageKb : -1;
#else
        return -1;
#endif
    };

    long rssStart = rssKb();
    long rssMax = rssStart;
    int cellsMin = 1 << 30, cellsMax = 0;
    std::vector<float> ms;
    std::vector<float> updMsList, renderMsList;
    long long prevBuilt = 0;
    float worstMs = 0.0f;
    int worstDraws = 0, worstTris = 0, worstLights = 0, worstCells = 0, worstFixtures = 0;
    glm::vec3 startPos = player_.position();
    float travelled = 0.0f;
    glm::vec3 lastPos = startPos;
    int stuckFrames = 0;
    float yaw = player_.yaw();

    const int totalFrames = seconds * 60;
    for (int i = 0; i < totalFrames; i++) {
        auto t0 = std::chrono::steady_clock::now();
        // Steer: walk forward, and turn when something stops us.
        InputState in;
        in.down[KEY_W] = true;
        in.down[KEY_LEFT_SHIFT] = true;
        if (stuckFrames > 12) {
            yaw += 0.9f;
            stuckFrames = 0;
        }
        player_.setLook(0.0f, yaw);
        player_.update(1.0f / 60.0f, in, level_.collision(), true);
        level_.update(1.0f / 60.0f, (float)i / 60.0f, player_.position());
        glm::vec3 p = player_.position();
        float moved = glm::length(glm::vec2(p.x - lastPos.x, p.z - lastPos.z));
        travelled += moved;
        if (moved < 0.02f) stuckFrames++;
        else stuckFrames = 0;
        lastPos = p;

        // Render every eighth frame: the streaming and the memory are what a
        // long walk is testing, and this keeps a ten-minute walk inside a
        // sensible run time. The frame samples are the same work per frame.
        if ((i % 8) == 0 || options_.walkRenderAll) {
            auto tUpd = std::chrono::steady_clock::now();
            float updMs = (float)std::chrono::duration<double, std::milli>(tUpd - t0).count();
            renderFrame(false);
            glFinish();
            float frameMs = (float)std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - t0).count();
            updMsList.push_back(updMs);
            prevBuilt = level_.cellsBuiltTotal();
            renderMsList.push_back(frameMs - updMs);
            ms.push_back(frameMs);
            if (frameMs > worstMs) {
                worstMs = frameMs;
                worstDraws = renderer_.stats().drawCalls;
                worstTris = renderer_.stats().triangles;
                worstLights = renderer_.stats().lightsSubmitted;
                worstCells = level_.loadedCells();
                worstFixtures = (int)level_.fixtures().size();
            }
        }

        int cells = level_.loadedCells();
        if (cells < cellsMin) cellsMin = cells;
        if (cells > cellsMax) cellsMax = cells;
        if ((i % 600) == 0) {
            long rss = rssKb();
            if (rss > rssMax) rssMax = rss;
            LOG_INFO("walk %4d s: pos (%.1f, %.1f), %.0f m travelled, %d cells, %zu fixtures, rss %ld kB",
                     i / 60, p.x, p.z, travelled, cells, level_.fixtures().size(), rss);
        }
    }
    long rssEnd = rssKb();
    if (rssEnd > rssMax) rssMax = rssEnd;
    std::sort(ms.begin(), ms.end());
    float avg = 0.0f;
    for (float v : ms) avg += v;
    avg /= (float)ms.size();
    {
        std::vector<float> u = updMsList, r = renderMsList;
        std::sort(u.begin(), u.end());
        std::sort(r.begin(), r.end());
        float ua = 0, ra = 0;
        for (float v : u) ua += v;
        for (float v : r) ra += v;
        ua /= (float)u.size();
        ra /= (float)r.size();
        LOG_INFO("walk split: update avg %.2f p95 %.2f, render avg %.2f p95 %.2f", ua,
                 u[(size_t)(u.size() * 0.95f)], ra, r[(size_t)(r.size() * 0.95f)]);
    }
    LOG_INFO("walk worst frame %.2f ms: %d draws, %d tris, %d lights, %d cells, %d fixtures", worstMs,
             worstDraws, worstTris, worstLights, worstCells, worstFixtures);
    LOG_INFO("WALK TEST %d s: %.0f m travelled, cells %d..%d loaded, fixtures %zu", seconds, travelled,
             cellsMin, cellsMax, level_.fixtures().size());
    LOG_INFO("WALK TEST frame time: avg %.2f ms, p50 %.2f, p95 %.2f, max %.2f", avg,
             ms[(size_t)(ms.size() * 0.50f)], ms[(size_t)(ms.size() * 0.95f)], ms.back());
    LOG_INFO("WALK TEST memory: rss start %ld kB, end %ld kB, peak %ld kB", rssStart, rssEnd, rssMax);
    state_ = State::Title;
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

        // Scripted path: walk, sprint, strafe, crouch, turn - unless --still,
        // which holds the player at spawn so stationary samples are comparable.
        InputState scripted;
        if (options_.still) {
        }
        float t = (float)i / 60.0f;
        if (options_.still) {
            player_.update(1.0f / 60.0f, InputState{}, level_.collision(), true);
            level_.update(1.0f / 60.0f, t, player_.position());
            renderFrame(false);
            glFinish();
            benchFrameMs_.push_back((float)std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - start).count());
            continue;
        }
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
            for (size_t ri = 0; ri < L.rooms.size(); ri++) {
                if (!L.rooms[ri].concrete) continue;
                const RoomRect& cr = L.rooms[ri];
                glm::vec3 cpos((cr.x0 + cr.x1) * 0.5f, 1.63f, (cr.z0 + cr.z1) * 0.5f);
                shotList.push_back({"16-concrete", cpos, 0.7f, -0.30f});
                break;
            }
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
    // Phase 7: the panel and the wing it feeds, before and after the repair.
    if (level_.hasPanel()) {
        state_ = State::Playing;   // the beam is a gameplay light, not a menu one
        const BreakerPanel& bp = level_.panel();
        glm::vec3 eye = bp.position + bp.normal * 2.1f + glm::vec3(0.0f, 1.63f, 0.0f);
        float yaw = std::atan2(-bp.normal.z, -bp.normal.x);
        auto shoot = [&](const char* name, float pitch, float t) {
            glm::mat4 view = glm::lookAt(eye, eye + glm::vec3(std::cos(yaw) * std::cos(pitch), std::sin(pitch),
                                                              std::sin(yaw) * std::cos(pitch)),
                                        glm::vec3(0, 1, 0));
            glm::mat4 proj = glm::perspective(glm::radians(settings_.fov),
                                              (float)platform_->width() / (float)platform_->height(), 0.045f, 120.0f);
            level_.update(0.016f, t, eye);
            renderScene(view, proj, eye, eye);
            saveScreenshot(dir + "/" + name + ".png");
        };
        shoot("17-panel-dark", -0.02f, 3.0f);
        shoot("18-panel-floor", -0.62f, 3.0f);
        flashlightOn_ = true;
        flashlightBattery_ = 0.85f;
        shoot("23-flashlight", -0.16f, 3.0f);
        flashlightOn_ = false;
        level_.panel().coverOpen = true;
        level_.panel().hasFuse = true;
        level_.panel().mask = level_.panel().requiredMask;
        level_.throwMain();
        for (int i = 0; i < 140; i++) level_.update(0.016f, 3.0f + (float)i * 0.016f, eye);
        shoot("19-panel-live", -0.02f, 5.5f);
    }

    // Phase 8: a figure down a corridor, to check the silhouette reads.
    {
        state_ = State::Playing;
        const Layout& L = level_.layout();
        if (level_.hasPanel()) {
            // Deterministic pose: stand back from the breaker panel and put the
            // figure beside it, so the silhouette can be judged on screen.
            const BreakerPanel& bp = level_.panel();
            glm::vec3 eye = bp.position + bp.normal * 5.0f + glm::vec3(0.0f, 1.63f, 0.0f);
            glm::vec3 fig = bp.position + bp.normal * 2.6f;
            float yaw = std::atan2(-bp.normal.z, -bp.normal.x);
            level_.setFigure(fig, yaw + 3.14159f, 1.0f);
            glm::mat4 view = glm::lookAt(eye, eye + glm::vec3(std::cos(yaw), -0.02f, std::sin(yaw)),
                                        glm::vec3(0, 1, 0));
            glm::mat4 proj = glm::perspective(glm::radians(settings_.fov),
                                              (float)platform_->width() / (float)platform_->height(), 0.045f, 120.0f);
            level_.update(0.016f, 4.0f, eye);
            renderScene(view, proj, eye, eye);
            saveScreenshot(dir + "/24-figure.png");
            level_.setFigure(glm::vec3(0.0f), 0.0f, 0.0f);
        }
        int best = -1;
        float bestLen = 0.0f;
        for (size_t i = 0; i < L.corridors.size(); i++) {
            const CorridorRect& c = L.corridors[i];
            float len = c.alongX ? (c.x1 - c.x0) : (c.z1 - c.z0);
            if (len > bestLen) {
                bestLen = len;
                best = (int)i;
            }
        }
        if (false && best >= 0) {
            const CorridorRect& c = L.corridors[best];
            glm::vec3 from, to;
            if (c.alongX) {
                from = glm::vec3(c.x0 + 1.2f, 0.0f, (c.z0 + c.z1) * 0.5f);
                to = glm::vec3(c.x1 - 1.2f, 0.0f, (c.z0 + c.z1) * 0.5f);
            } else {
                from = glm::vec3((c.x0 + c.x1) * 0.5f, 0.0f, c.z0 + 1.2f);
                to = glm::vec3((c.x0 + c.x1) * 0.5f, 0.0f, c.z1 - 1.2f);
            }
            glm::vec3 span = to - from;
            float len = glm::length(glm::vec2(span.x, span.z));
            float yaw = std::atan2(span.z, span.x);
            glm::vec3 eye = from + glm::vec3(0.0f, 1.63f, 0.0f);
            glm::vec3 fig = from + glm::normalize(glm::vec3(span.x, 0.0f, span.z)) * std::min(9.0f, len * 0.6f);
            level_.setFigure(fig, yaw + 3.14159f, 1.0f);
            glm::mat4 view = glm::lookAt(eye, eye + glm::vec3(std::cos(yaw), 0.0f, std::sin(yaw)),
                                        glm::vec3(0, 1, 0));
            glm::mat4 proj = glm::perspective(glm::radians(settings_.fov),
                                              (float)platform_->width() / (float)platform_->height(), 0.045f, 120.0f);
            level_.update(0.016f, 4.0f, eye);
            renderScene(view, proj, eye, eye);
            saveScreenshot(dir + "/24-figure.png");
            level_.setFigure(glm::vec3(0.0f), 0.0f, 0.0f);
        }
    }

    // UI screens, rendered into the same target so the harness can capture them.
    auto captureUI = [&](const char* name, State state) {
        state_ = state;
        if (state == State::Ending) endingTimer_ = 11.0f;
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
    captureUI("25-credits", State::Credits);
    settingsTab_ = 1;
    captureUI("27-settings-audio", State::Settings);
    settingsTab_ = 2;
    rebindAction_ = BIND_SPRINT;
    captureUI("28-settings-controls", State::Settings);
    rebindAction_ = -1;
    settingsTab_ = 0;
    captureUI("26-ending", State::Ending);
    if (level_.hasPanel()) {
        inventory_[0] = 1;
        inventory_[2] = 1;
        inventory_[3] = 1;
        panelOpen_ = true;
        captureUI("20-panel-ui", State::Playing);
        panelOpen_ = false;
        inventoryOpen_ = true;
        captureUI("21-inventory", State::Playing);
        inventoryOpen_ = false;
        showReading("SUPPLY CABINET", level_.inspectables().empty()
                                         ? std::string("empty")
                                         : level_.inspectables()[0].lockedBody);
        captureUI("22-cabinet-locked", State::Playing);
        reading_ = false;
    }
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
    // The gameplay checks need the bounded world (puzzle, notes, doors, exit).
    // The endless world has its own checks below.
    if (level_.isEndless()) {
        options_.endless = false;   // later loads must rebuild the bounded world too
        level_.buildProcedural(materials_, options_.seed);
    }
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
                               "01-footstep_0", "02-footstep", "03-footstep", "04-footstep",
                               "ambience_roomtone", "door_creak", "light_buzz", "water_drip",
                               "breath_sprint", "switch_click", "item_pickup", "power_on"};
        for (const char* n : names) {
            float d = 0.0f;
            bool ok = audioWavPlayable(std::string(BACKROOMS_ASSET_DIR) + "/audio/" + n + ".wav", &d);
            if (!ok) ok = audioWavPlayable(std::string("audio/") + n + ".wav", &d);
            if (ok) { good++; total += d; if (d > longest) longest = d; }
        }
        std::snprintf(detail, sizeof(detail), "%d/%d real recordings load, %.2f s total, longest %.2f s",
                      good, (int)(sizeof(names) / sizeof(names[0])), total, longest);
        check("audio_assets", good == (int)(sizeof(names) / sizeof(names[0])), detail);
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

    // ---------------------------------------------------------------- phase 7
    // The electrical puzzle has to be wired, solvable and honest: the note in
    // the room must name exactly the circuits the panel is wired for.
    if (level_.isProcedural() && level_.hasPanel()) {
        const BreakerPanel& bp = level_.panel();
        int bits = 0;
        for (int i = 0; i < 4; i++) if ((bp.requiredMask >> i) & 1) bits++;

        bool haveDriver = false, haveKey = false;
        for (const Item& it : level_.items()) {
            if (it.kind == ItemKind::Screwdriver) haveDriver = true;
            if (it.kind == ItemKind::Key) haveKey = true;
        }
        bool haveCabinet = false;
        for (const Inspectable& ins : level_.inspectables())
            if (ins.grantsItem == (int)ItemKind::Fuse && ins.requiresItem == (int)ItemKind::Key)
                haveCabinet = true;

        // The note must name the wired circuits and no others.
        bool noteOk = false;
        for (const Inspectable& ins : level_.inspectables()) {
            if (ins.prompt != "READ NOTE" || ins.body.find("CIRCUIT") == std::string::npos) continue;
            bool ok = true;
            for (int i = 0; i < 4; i++) {
                bool named = ins.body.find("CIRCUIT " + std::to_string(i + 1)) != std::string::npos;
                if (named != (((bp.requiredMask >> i) & 1) != 0)) ok = false;
            }
            if (ok) noteOk = true;
        }

        // Every pickup has to sit on a floor the player can stand on.
        auto insideRoom = [&](const glm::vec3& p) {
            for (const RoomRect& r : level_.layout().rooms)
                if (p.x > r.x0 + 0.3f && p.x < r.x1 - 0.3f && p.z > r.z0 + 0.3f && p.z < r.z1 - 0.3f)
                    return true;
            return false;
        };
        int outside = 0;
        for (const Item& it : level_.items()) if (!insideRoom(it.position)) outside++;
        // Stand in front of the panel and aim at it: the ray must hit the panel.
        RayHit probe = level_.collision().raycast(bp.position + bp.normal * 1.7f + glm::vec3(0.0f, 1.45f, 0.0f),
                                                  -bp.normal, 2.6f);
        bool panelReachable = probe.hit && probe.boxIndex == bp.collisionIndex;
        bool ok = bits == 2 && haveDriver && haveKey && haveCabinet && noteOk && outside == 0 &&
                  panelReachable && level_.zoneFixtures(1) > 0;
        std::snprintf(detail, sizeof(detail),
                      "mask %d (%d circuits), driver=%d key=%d cabinet=%d note=%d items_outside=%d "
                      "panel_front=%d dead_zone=%d fixtures",
                      bp.requiredMask, bits, haveDriver ? 1 : 0, haveKey ? 1 : 0, haveCabinet ? 1 : 0,
                      noteOk ? 1 : 0, outside, panelReachable ? 1 : 0, level_.zoneFixtures(1));
        check("puzzle_wired", ok, detail);
    } else if (level_.isProcedural()) {
        check("puzzle_wired", false, "no panel in the generated level");
    }

    // Walking the whole chain through the real handlers must bring the wing up,
    // and a wrong combination must trip the main instead.
    if (level_.hasPanel()) {
        startNewGame();
        int deadZone = level_.zoneFixtures(1);
        int deadBefore = deadZone - level_.litFixtures(1);
        for (Item& it : level_.items()) {
            if (it.taken) continue;
            it.taken = true;
            addItem((int)it.kind);
        }
        addItem((int)ItemKind::Fuse);   // what the locked cabinet hands over
        bool hadDriver = itemCount((int)ItemKind::Screwdriver) > 0;
        usePanel();                     // opens the cover with the screwdriver
        bool coverOpen = level_.panel().coverOpen;
        reading_ = false;
        bool fuseFitted = installFuse();

        int wrongBit = -1;
        for (int i = 0; i < 4; i++) if (!((level_.panel().requiredMask >> i) & 1)) { wrongBit = i; break; }
        if (wrongBit >= 0) toggleBreaker(wrongBit);
        throwMainLever();
        bool trippedOk = level_.panel().tripped && !level_.panel().powered && level_.panel().mask == 0;

        for (int i = 0; i < 4; i++)
            if ((level_.panel().requiredMask >> i) & 1) toggleBreaker(i);
        throwMainLever();
        for (int i = 0; i < 180; i++) level_.update(1.0f / 120.0f, 2.0f, player_.position());
        bool litOk = level_.panel().powered && level_.litFixtures(1) == deadZone && deadZone > 0;

        float brightest = 0.0f;
        for (const Light& l : level_.lights()) brightest = std::max(brightest, l.intensity);
        bool ok = hadDriver && coverOpen && fuseFitted && trippedOk && litOk && deadBefore > 0 &&
                  brightest > 0.8f;
        std::snprintf(detail, sizeof(detail),
                      "driver=%d cover=%d fuse=%d tripped=%d powered=%d lit %d/%d (was %d dead), max light %.2f",
                      hadDriver ? 1 : 0, coverOpen ? 1 : 0, fuseFitted ? 1 : 0, trippedOk ? 1 : 0,
                      level_.panel().powered ? 1 : 0, level_.litFixtures(1), deadZone, deadBefore, brightest);
        check("puzzle_powers", ok, detail);
    }

    // Inventory, pickups and the panel state have to survive a save/load.
    {
        startNewGame();
        int taken = 0;
        for (Item& it : level_.items()) {
            if (taken >= 2) break;
            if (it.taken) continue;
            it.taken = true;
            addItem((int)it.kind);
            taken++;
        }
        if (level_.hasPanel()) {
            level_.panel().coverOpen = true;
            level_.panel().hasFuse = true;
            level_.panel().mask = 3;
        }
        int before[4];
        for (int i = 0; i < 4; i++) before[i] = inventory_[i];
        bool wrote = saveGame("save/selftest_inv.sav");
        for (int i = 0; i < 4; i++) inventory_[i] = 0;
        for (Item& it : level_.items()) it.taken = false;
        if (level_.hasPanel()) {
            level_.panel().coverOpen = false;
            level_.panel().hasFuse = false;
            level_.panel().mask = 0;
        }
        bool read = loadGame("save/selftest_inv.sav");
        bool invSame = true;
        for (int i = 0; i < 4; i++) if (inventory_[i] != before[i]) invSame = false;
        int takenAfter = 0;
        for (const Item& it : level_.items()) if (it.taken) takenAfter++;
        bool panelSame = !level_.hasPanel() ||
                         (level_.panel().coverOpen && level_.panel().hasFuse && level_.panel().mask == 3);
        bool ok = wrote && read && invSame && takenAfter == taken && panelSame && taken > 0;
        std::snprintf(detail, sizeof(detail), "saved=%d loaded=%d inv %d/%d/%d/%d items %d->%d panel=%d",
                      wrote ? 1 : 0, read ? 1 : 0, inventory_[0], inventory_[1], inventory_[2],
                      inventory_[3], taken, takenAfter, panelSame ? 1 : 0);
        check("inventory_save", ok, detail);
    }

    // The flashlight has to actually light the room it is pointed at.
    {
        startNewGame();
        glm::vec3 probe(0.0f, 0.0f, 0.0f);
        float yaw = 0.0f;
        if (level_.hasPanel()) {
            const BreakerPanel& bp = level_.panel();
            probe = bp.position + bp.normal * 2.0f;
            yaw = std::atan2(-bp.normal.z, -bp.normal.x);
        } else {
            probe = level_.spawnPosition();
            yaw = level_.spawnYaw();
        }
        player_.spawn(glm::vec3(probe.x, 0.0f, probe.z), yaw);
        auto meanLuma = [&](bool on) -> float {
            flashlightOn_ = on;
            flashlightBattery_ = 1.0f;
            renderFrame(false);
            std::vector<uint8_t> rgba;
            int cw = 0, ch = 0;
            if (!renderer_.capture(rgba, cw, ch) || rgba.empty()) return 0.0f;
            // Sample the middle of the frame: that is where the beam lands.
            double sum = 0.0;
            int count = 0;
            int x0 = cw * 2 / 5, x1 = cw * 3 / 5, y0 = ch * 2 / 5, y1 = ch * 3 / 5;
            for (int y = y0; y < y1; y++) {
                for (int x = x0; x < x1; x++) {
                    size_t i = (size_t)(y * cw + x) * 4;
                    if (i + 3 >= rgba.size()) continue;
                    sum += 0.2126 * rgba[i] + 0.7152 * rgba[i + 1] + 0.0722 * rgba[i + 2];
                    count++;
                }
            }
            return count > 0 ? (float)(sum / (double)count) : 0.0f;
        };
        float off = meanLuma(false);
        float on = meanLuma(true);
        flashlightOn_ = false;
        bool ok = off > 0.5f && on > off * 1.25f;
        std::snprintf(detail, sizeof(detail), "mean luma %.1f -> %.1f with the beam on (%.2fx)",
                      off, on, off > 0.01f ? on / off : 0.0f);
        check("flashlight_lights", ok, detail);
    }

    // Endless world: cells must agree on the doorways they share, and a block
    // of them must be walkable end to end, or streaming would strand the player.
    {
        std::string why;
        bool agree = world::auditCells(options_.seed, 6, &why);
        int bad = 0;
        Layout block;
        const int R = 1;
        for (int cz = -R; cz <= R; cz++) {
            for (int cx = -R; cx <= R; cx++) {
                Layout cell;
                if (!world::generateCell(options_.seed, cx, cz, cell, &why)) { bad++; continue; }
                for (const WallRun& w : cell.walls) if (w.openings.empty()) bad++;
                if (cell.fixtures.empty()) bad++;
                float ox = (float)cx * world::kCellSize, oz = (float)cz * world::kCellSize;
                for (const RoomRect& r : cell.rooms)
                    block.rooms.push_back({r.x0 + ox, r.z0 + oz, r.x1 + ox, r.z1 + oz, r.height});
                for (const WallRun& w : cell.walls) {
                    WallRun n = w;
                    if (w.alongX) { n.a = w.a + ox; n.b = w.b + ox; n.fixed = w.fixed + oz; }
                    else { n.a = w.a + oz; n.b = w.b + oz; n.fixed = w.fixed + ox; }
                    for (Opening& o : n.openings) { o.a += w.alongX ? ox : oz; o.b += w.alongX ? ox : oz; }
                    block.walls.push_back(n);
                }
            }
        }
        // Spawn in the middle of the centre cell, not on a corner where four
        // cells meet.
        block.spawn = glm::vec3(world::kCellSize * 0.5f, 0.0f, world::kCellSize * 0.5f);
        block.exitPos = block.spawn;
        block.boundsMin = glm::vec2(-world::kCellSize - 1.0f, -world::kCellSize - 1.0f);
        block.boundsMax = glm::vec2(world::kCellSize * 2.0f + 1.0f, world::kCellSize * 2.0f + 1.0f);
        std::string blockWhy;
        bool walkable = world::auditCellsWalkable(options_.seed, 1, &blockWhy);
        std::snprintf(detail, sizeof(detail), "gates agree=%d, %d bad cells, %dx%d block walkable=%d %s",
                      agree ? 1 : 0, bad, 2 * R + 1, 2 * R + 1, walkable ? 1 : 0,
                      walkable ? "" : blockWhy.c_str());
        check("endless_cells", agree && bad == 0 && walkable, detail);
    }

    // The renderer has to follow the drawable: a mode change or a window drag
    // must rebuild the render targets, not leave the old image in a corner.
    {
        int pw = platform_->width(), ph = platform_->height();
        renderer_.resize(800, 600, settings_.renderScale);   // pretend the drawable shrank
        bool shrank = renderer_.windowWidth() == 800;
        renderFrame(false);
        bool followed = renderer_.windowWidth() == pw && renderer_.windowHeight() == ph;
        bool scaled = renderer_.internalWidth() <= pw && renderer_.internalWidth() >= pw / 2;
        renderFrame(false);
        std::vector<uint8_t> rgba;
        int cw = 0, ch = 0;
        bool captured = renderer_.capture(rgba, cw, ch) && cw == renderer_.internalWidth() && ch > 0;
        bool ok = shrank && followed && scaled && captured;
        std::snprintf(detail, sizeof(detail),
                      "drawable %dx%d -> internal %dx%d, followed=%d captured=%d (%dx%d)",
                      pw, ph, renderer_.internalWidth(), renderer_.internalHeight(), followed ? 1 : 0,
                      captured ? 1 : 0, cw, ch);
        check("resize_follows_drawable", ok, detail);
    }

    // Key bindings have to survive a reload and must never collide.
    {
        Settings original = settings_;
        settings_.resetBindings();
        int forwardDefault = settings_.bind[BIND_FORWARD];
        // Rebind forward to the up arrow, exactly as the controls screen does.
        int conflict = settings_.bindingConflict(BIND_FORWARD, KEY_UP);
        settings_.bind[BIND_FORWARD] = KEY_UP;
        settings_.save("selftest-settings.cfg");
        settings_.resetBindings();
        settings_.load("selftest-settings.cfg");
        bool persisted = settings_.bind[BIND_FORWARD] == KEY_UP;
        // A second action cannot take the same key.
        int taken = settings_.bindingConflict(BIND_BACK, KEY_UP);
        // The mapping has to make the new key drive the action and the old one stop.
        InputState raw;
        raw.down[KEY_UP] = true;
        raw.pressed[KEY_UP] = true;
        InputState mapped = mapInput(raw);
        bool newKeyWorks = mapped.down[KEY_W] && mapped.pressed[KEY_W];
        InputState rawOld;
        rawOld.down[KEY_W] = true;
        bool oldKeyDead = !mapInput(rawOld).down[KEY_W];
        // And a saved game keeps the binding because settings reload from disk.
        settings_.save("selftest-settings.cfg");
        settings_ = original;
        settings_.load("selftest-settings.cfg");
        bool reloaded = settings_.bind[BIND_FORWARD] == KEY_UP;
        settings_ = original;
        settings_.resetBindings();
        std::remove("selftest-settings.cfg");
        bool ok = conflict < 0 && persisted && taken == BIND_FORWARD && newKeyWorks && oldKeyDead &&
                  reloaded && forwardDefault == KEY_W;
        std::snprintf(detail, sizeof(detail),
                      "forward %d->%d saved=%d reloaded=%d new-key=%d old-key-dead=%d conflict=%d",
                      forwardDefault, KEY_UP, persisted ? 1 : 0, reloaded ? 1 : 0, newKeyWorks ? 1 : 0,
                      oldKeyDead ? 1 : 0, taken);
        check("keybind_persists", ok, detail);
    }

    // The director has to be quiet, varied and reproducible from its seed.
    {
        // Stand in a corridor: that is where a director event has somewhere to
        // happen, and the run has to be reproducible from the seed.
        if (!level_.layout().corridors.empty()) {
            const CorridorRect& c = level_.layout().corridors[level_.layout().corridors.size() / 2];
            glm::vec3 cp((c.x0 + c.x1) * 0.5f, 0.0f, (c.z0 + c.z1) * 0.5f);
            player_.spawn(cp, c.alongX ? 0.0f : 1.5708f);
        }
        auto runDirector = [&](int seed, std::vector<std::pair<float, int>>& log) {
            resetDirector();
            directorRng_ = (unsigned)seed * 2654435761u + 7u;
            directorTimer_ = 45.0f;
            directorClock_ = 0.0f;
            directorLast_ = directorPrev_ = -1;
            directorLog_.clear();
            horrorEnabled_ = true;
            for (int i = 0; i < 120 * 60 * 20; i++) updateDirector(1.0f / 120.0f);
            log = directorLog_;
        };
        std::vector<std::pair<float, int>> a, b;
        runDirector(options_.seed, a);
        runDirector(options_.seed, b);
        bool same = a.size() == b.size();
        if (same)
            for (size_t i = 0; i < a.size(); i++)
                if (a[i].first != b[i].first || a[i].second != b[i].second) same = false;
        float minGap = 1e9f;
        int repeats = 0;
        int kinds[4] = {0, 0, 0, 0};
        for (size_t i = 0; i < a.size(); i++) {
            kinds[std::max(0, std::min(3, a[i].second))]++;
            if (i > 0) {
                float gap = a[i].first - a[i - 1].first;
                if (gap < minGap) minGap = gap;
                if (a[i].second == a[i - 1].second) repeats++;
            }
        }
        int distinct = 0;
        for (int k = 0; k < 4; k++) if (kinds[k] > 0) distinct++;
        bool ok = same && a.size() >= 6 && minGap >= 30.0f && repeats == 0 && distinct >= 2;
        std::snprintf(detail, sizeof(detail),
                      "%zu events in 20 min, min gap %.0f s, repeats %d, %d kinds (%d/%d/%d/%d), same=%d",
                      a.size(), minGap > 1e8f ? 0.0f : minGap, repeats, distinct, kinds[0], kinds[1],
                      kinds[2], kinds[3], same ? 1 : 0);
        check("director_pacing", ok, detail);
        horrorEnabled_ = true;
        resetDirector();
    }

    // Phase 9: the ending has to be reachable by walking, not just by code.
    // Reachability of the exit room from spawn is proven by layout_walkable
    // (a flood fill over the real wall runs); here the player has to walk from
    // the middle of the exit room to the service door and go through it.
    if (level_.isProcedural()) {
        const Layout& L = level_.layout();
        glm::vec3 exitSpot(0.0f);
        bool haveExit = false;
        for (const Inspectable& ins : level_.inspectables())
            if (ins.prompt == "EXAMINE EXIT") {
                exitSpot = ins.position;
                haveExit = true;
            }
        startNewGame();
        for (Door& d : level_.doors()) {
            d.open = true;
            d.targetAngle = d.baseAngle + d.openSign * glm::radians(100.0f);
            d.angle = d.targetAngle;
        }
        const RoomRect& er = L.rooms[L.exitRoom];
        // Start in the corner of the exit room furthest from the door, so the
        // approach is a real walk across the room.
        glm::vec3 roomMid(exitSpot.x < (er.x0 + er.x1) * 0.5f ? er.x1 - 0.8f : er.x0 + 0.8f, 0.0f,
                          exitSpot.z < (er.z0 + er.z1) * 0.5f ? er.z1 - 0.8f : er.z0 + 0.8f);
        player_.spawn(roomMid, std::atan2(exitSpot.z - roomMid.z, exitSpot.x - roomMid.x));
        bool inReach = false;
        int steps = 0;
        for (; steps < 900 && !inReach; steps++) {
            RayHit hit = level_.collision().raycast(player_.eyePosition(), player_.forward(), 2.9f);
            if (hit.hit) {
                for (const Inspectable& ins : level_.inspectables())
                    if (ins.prompt == "EXAMINE EXIT" && ins.collisionIndex == hit.boxIndex) inReach = true;
            }
            if (inReach) break;
            if (haveExit) {
                glm::vec3 d = exitSpot - player_.position();
                player_.setLook(player_.pitch(), std::atan2(d.z, d.x));
            }
            InputState walkIn;
            walkIn.down[KEY_W] = true;
            player_.update(1.0f / 120.0f, walkIn, level_.collision(), true);
            level_.update(1.0f / 120.0f, 1.0f, player_.position());
        }
        float walked = glm::length(glm::vec2(player_.position().x - roomMid.x, player_.position().z - roomMid.z));

        // Going through the door ends the level, and the ending runs to its end.
        startEnding(1);
        bool endingStarted = state_ == State::Ending;
        for (int i = 0; i < 60 * 16; i++) {
            endingTimer_ += 1.0f / 60.0f;
            level_.update(1.0f / 60.0f, 4.0f, player_.position());
        }
        bool endingRan = endingTimer_ > 13.0f && levelCompleted();
        state_ = State::Playing;
        startNewGame();
        bool ok = haveExit && inReach && walked > 1.0f && endingStarted && endingRan;
        std::snprintf(detail, sizeof(detail),
                      "walked %.1f m to the door in %d steps, door in reach=%d, ending=%d ran=%d, marked=%d",
                      walked, steps, inReach ? 1 : 0, endingStarted ? 1 : 0, endingRan ? 1 : 0,
                      levelCompleted() ? 1 : 0);
        check("ending_reachable", ok, detail);
    } else {
        LOG_INFO("SELFTEST %-26s SKIP  fixed layout has no exit room", "ending_reachable");
    }

    // Endless world: the maintenance cell keeps its puzzle, and walking away and
    // back finds it exactly as it was left; the exit lands once it is earned.
    {
        options_.endless = true;
        level_.buildEndless(materials_, options_.seed);
        startNewGame();
        bool hasPanel = level_.hasPanel();
        bool hasNote = false, hasCabinet = false;
        for (const Inspectable& ins : level_.inspectables()) {
            if (ins.prompt == "READ NOTE") hasNote = true;
            if (ins.grantsItem == (int)ItemKind::Fuse) hasCabinet = true;
        }
        int itemCountBefore = (int)level_.items().size();
        for (Item& it : level_.items()) {
            it.taken = true;
            addItem((int)it.kind);
        }
        addItem((int)ItemKind::Fuse);
        level_.panel().coverOpen = true;
        level_.panel().hasFuse = true;
        level_.panel().mask = level_.panel().requiredMask;
        level_.throwMain();
        bool poweredBefore = level_.panel().powered;
        for (Inspectable& ins : level_.inspectables())
            if (ins.prompt == "READ NOTE") ins.read = true;

        // Walk far enough for the maintenance cell to unload, then come back.
        glm::vec3 farAway = glm::vec3(world::kCellSize * 5.5f, 0.0f, world::kCellSize * 5.5f);
        level_.updateStreaming(farAway);
        level_.updateStreaming(farAway);
        bool unloaded = level_.cellsLoadedAt(0, 0) == false;
        level_.updateStreaming(level_.spawnPosition(), true);
        bool poweredAfter = level_.hasPanel() && level_.panel().powered;
        int takenAfter = 0;
        for (const Item& it : level_.items()) if (it.taken) takenAfter++;
        bool itemsStable = (int)level_.items().size() == itemCountBefore && takenAfter == itemCountBefore;
        bool noteStillRead = false;
        for (const Inspectable& ins : level_.inspectables())
            if (ins.prompt == "READ NOTE" && ins.read) noteStillRead = true;

        // Now the exit: place it, load it, and confirm the door is really there.
        level_.placeExitCell(1, 0);
        level_.updateStreaming(glm::vec3(world::kCellSize * 1.5f, 0.0f, world::kCellSize * 0.5f), true);
        bool exitThere = false;
        for (const Inspectable& ins : level_.inspectables())
            if (ins.prompt == "EXAMINE EXIT") exitThere = true;
        bool ok = hasPanel && hasNote && hasCabinet && itemCountBefore > 0 && poweredBefore &&
                  unloaded && poweredAfter && itemsStable && noteStillRead && exitThere;
        std::snprintf(detail, sizeof(detail),
                      "panel=%d note=%d cabinet=%d items=%d powered=%d unloaded=%d kept: power=%d "
                      "items=%d note=%d, exit=%d",
                      hasPanel ? 1 : 0, hasNote ? 1 : 0, hasCabinet ? 1 : 0, itemCountBefore,
                      poweredBefore ? 1 : 0, unloaded ? 1 : 0, poweredAfter ? 1 : 0,
                      itemsStable ? 1 : 0, noteStillRead ? 1 : 0, exitThere ? 1 : 0);
        check("endless_features", ok, detail);
        options_.endless = false;
        level_.buildProcedural(materials_, options_.seed);
        startNewGame();
    }

    // Progress made in the endless world has to come back from the save: the
    // circuit, the note, the pickups and where the exit was placed.
    {
        options_.endless = true;
        level_.buildEndless(materials_, options_.seed);
        startNewGame();
        for (Item& it : level_.items()) { it.taken = true; addItem((int)it.kind); }
        addItem((int)ItemKind::Fuse);
        int itemsBefore = (int)level_.items().size();
        level_.panel().coverOpen = true;
        level_.panel().hasFuse = true;
        level_.panel().mask = level_.panel().requiredMask;
        level_.throwMain();
        bool poweredBefore = level_.panel().powered;
        for (Inspectable& ins : level_.inspectables())
            if (ins.prompt == "READ NOTE") ins.read = true;
        level_.placeExitCell(1, 0);
        bool wrote = saveGame("save/selftest_endless.sav");

        // Wipe the world completely, as a fresh launch would.
        level_.buildEndless(materials_, options_.seed);
        startNewGame();
        bool wiped = !(level_.hasPanel() && level_.panel().powered) && !level_.exitPlaced();

        bool read = loadGame("save/selftest_endless.sav");
        bool poweredAfter = level_.hasPanel() && level_.panel().powered;
        bool noteAfter = false;
        for (const Inspectable& ins : level_.inspectables())
            if (ins.prompt == "READ NOTE" && ins.read) noteAfter = true;
        int takenAfter = 0;
        for (const Item& it : level_.items()) if (it.taken) takenAfter++;
        bool exitAfter = level_.exitPlaced() && (int)level_.exitCell().x == 1 && (int)level_.exitCell().y == 0;
        // The exit has to be a real door in the world, not just a flag.
        level_.updateStreaming(glm::vec3(world::kCellSize * 1.5f, 0.0f, world::kCellSize * 0.5f), true);
        bool doorThere = false;
        for (const Inspectable& ins : level_.inspectables())
            if (ins.prompt == "EXAMINE EXIT") doorThere = true;
        bool ok = wrote && read && wiped && poweredBefore && poweredAfter && noteAfter &&
                  takenAfter == itemsBefore && exitAfter && doorThere;
        std::snprintf(detail, sizeof(detail),
                      "saved=%d loaded=%d wiped=%d power %d->%d note=%d items %d->%d exit=%d door=%d",
                      wrote ? 1 : 0, read ? 1 : 0, wiped ? 1 : 0, poweredBefore ? 1 : 0,
                      poweredAfter ? 1 : 0, noteAfter ? 1 : 0, itemsBefore, takenAfter,
                      exitAfter ? 1 : 0, doorThere ? 1 : 0);
        check("endless_save_state", ok, detail);
        options_.endless = false;
        level_.buildProcedural(materials_, options_.seed);
        startNewGame();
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
