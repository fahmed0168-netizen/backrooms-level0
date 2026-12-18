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
};

class Game {
public:
    bool init(Platform* platform, const GameOptions& options);
    void shutdown();
    void run();
    void runBenchmark(int frames);
    void runShotCapture(const std::string& dir);
    int runSelfTest();
    void runPlanRender(const std::string& path);   // top-down map of the generated layout

private:
    enum class State { Title, Playing, Paused, Settings };
    enum class Target { None, Door, Inspect };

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
    void drawTitle();
    void drawPause();
    void drawSettings();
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
    float elapsed_ = 0.0f;
    Player player_;
    UIRenderer ui_;

    State state_ = State::Title;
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
