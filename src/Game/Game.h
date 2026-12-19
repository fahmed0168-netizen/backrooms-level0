#pragma once
#include "../Core/Platform.h"
#include "../Graphics/ProceduralTextures.h"
#include "../Player/Player.h"
#include "../Renderer/Renderer.h"
#include "../UI/UIRenderer.h"
#include "../World/Level.h"
#include "../Audio/Audio.h"
#include "Settings.h"
#include <string>
#include <vector>

struct GameOptions {
    int  benchFrames = 0;
    std::string shotDir;
    int  seed = 20261218;
    bool startInMenu = true;
    bool applyVsync = true;
    bool fixedLevel = false;   // --level fixed: the hand-built test layout
    bool endless = true;       // the endless streamed world (the game proper)
    int  walkSeconds = 0;      // --walk N: stream while walking, then report
    bool still = false;        // --still: benchmark standing still
    bool walkRenderAll = false; // --walk-all: render every frame while walking
    int  preset = -1;          // --preset 0/1/2, -1 keeps the saved setting
};

class Game {
public:
    bool init(Platform* platform, const GameOptions& options);
    void shutdown();
    void run();
    void runBenchmark(int frames);
    void runWalkTest(int seconds);   // stream while walking, then report
    void runShotCapture(const std::string& dir);
    int runSelfTest();
    void runPlanRender(const std::string& path);   // top-down map of the generated layout

private:
    enum class State { Title, Playing, Paused, Settings, Ending, Credits };
    enum class Target { None, Door, Inspect, Panel };

    void updateSimulation(float dt);
    void renderScene(const glm::mat4& view, const glm::mat4& proj, const glm::vec3& eye,
                     const glm::vec3& cameraPos);
    void renderFrame(bool drawUI);
    void updateInteraction();
    void drawHUD();
    bool saveGame(const std::string& path);
    bool loadGame(const std::string& path);
    bool saveExists() const;
    std::string savePath() const { return "save/slot1.sav"; }
    // Phase 7: inventory, pickups and the electrical panel.
    void pickUpNearby();
    void usePanel();
    bool installFuse();
    void toggleBreaker(int circuit);
    void throwMainLever();
    void openInventory();
    void closeInventory();
    void showReading(const std::string& title, const std::string& body);
    bool overlayOpen() const { return reading_ || panelOpen_ || inventoryOpen_; }
    int itemCount(int kind) const;
    void addItem(int kind, int n = 1);
    bool consumeItem(int kind);
    // Phase 8: the encounter director.
    void resetDirector();
    void updateDirector(float dt);
    int  pickDirectorKind();
    bool directorSpot(glm::vec3& out, float minDist, float maxDist, bool needSight);
    bool fireDirectorEvent(int kind);
    unsigned nextDirectorRand();

    // Phase 10: rebindable controls. The frame input is the raw input with the
    // player's bindings applied, so the rest of the game keeps reading the
    // canonical keys.
    InputState mapInput(const InputState& raw) const;
    void beginRebind(int action);
    void captureRebindKey();
    std::string keyLabel(int key) const;

    void toggleFlashlight();
    void adjustFlashlight(float delta);
    void updateFlashlight(float dt);
    // Phase 9: the Level 0 ending and the transition hook for later levels.
    void startEnding(int nextLevel);
    void drawEnding();
    bool levelCompleted() const;
    void writeCompletionMarker();
    void drawPanel();
    void drawInventory();
    void drawInventoryStrip();

    void drawTitle();
    void drawCredits();
    void drawPause();
    void drawSettings();
    float sfxGain() const { return settings_.masterVolume * settings_.effectsVolume; }
    float ambGain() const { return settings_.masterVolume * settings_.ambientVolume; }
    float stepGain() const { return settings_.masterVolume * settings_.footstepsVolume; }
    int settingsTab_ = 0;
    void handleGlobalKeys();
    void startNewGame();
    void applySettings(bool reloadTextures);
    void saveScreenshot(const std::string& path);

    Platform* platform_ = nullptr;
    GameOptions options_;
    Settings settings_;
    Renderer renderer_;
    MaterialLibrary materials_;
    Level level_;
    Audio audio_;
    std::vector<int> stepSounds_;
    std::vector<int> stepSoundsHard_;
    std::string audioDir_;
    unsigned footstepCursor_ = 0;
    int doorSound_ = -1;
    int dripSound_ = -1;
    int buzzSound_ = -1;
    float nextDripTimer_ = 6.0f;
    unsigned dripCounter_ = 0;
    std::vector<char> noteRead_;
    int inventory_[4] = {0, 0, 0, 0};
    bool panelOpen_ = false;
    bool inventoryOpen_ = false;
    int inventorySel_ = 0;
    std::string pickupText_;
    float pickupFlash_ = 0.0f;
    bool flashlightOn_ = false;
    float flashlightBattery_ = 0.65f;   // 0..1
    float flashlightBrightness_ = 0.85f;
    unsigned directorRng_ = 1u;
    float directorClock_ = 0.0f;
    float directorTimer_ = 45.0f;
    int directorLast_ = -1, directorPrev_ = -1;
    float figureTimer_ = 0.0f, figureFade_ = 0.0f;
    glm::vec3 figurePos_{0.0f};
    int stutterIndex_ = -1;
    int stutterSaved_ = 0;
    float stutterTimer_ = 0.0f;
    bool horrorEnabled_ = true;
    std::vector<std::pair<float, int>> directorLog_;   // (time, kind) for the self test
    float breathTimer_ = 0.0f;
    int breathSound_ = -1;
    int pickupSound_ = -1;
    int switchSound_ = -1;
    int powerSound_ = -1;
    float elapsed_ = 0.0f;
    Player player_;
    UIRenderer ui_;

    InputState frameInput_;
    int rebindAction_ = -1;      // >= 0 while waiting for a key press
    std::string rebindMessage_;
    float rebindMessageTimer_ = 0.0f;

    State state_ = State::Title;
    int endingNextLevel_ = 1;
    float endingTimer_ = 0.0f;
    int endingStage_ = 0;
    State settingsReturn_ = State::Title;

    Target target_ = Target::None;
    int targetIndex_ = -1;
    float targetDistance_ = 0.0f;
    bool reading_ = false;
    std::string readingTitle_, readingBody_;
    float titleFade_ = 0.0f;
    float bannerTimer_ = 0.0f;

    double lastTime_ = 0.0;
    double accumulator_ = 0.0;
    float frameMsSmoothed_ = 16.6f;
    int frameCount_ = 0;
    bool headless_ = false;
    glm::vec3 lastSafePos_{0.0f};
    glm::vec3 menuCamPos_{-14.0f, 1.63f, 0.0f};
    float menuCamTime_ = 0.0f;

    std::vector<float> benchFrameMs_;
};
