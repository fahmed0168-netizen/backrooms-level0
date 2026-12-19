#include "Core/Log.h"
#include "Core/Platform.h"
#include "Game/Game.h"
#include "World/Generator.h"
#include "Game/Settings.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <string>

#ifdef _WIN32
#  include <windows.h>
#endif

namespace {

struct Args {
    int benchFrames = 0;
    std::string shotDir;
    int width = 0;
    int height = 0;
    int preset = -1;
    int walkSeconds = 0;
    bool walkRenderAll = false;
    bool endless = true;
    bool still = false;
    int seed = 20261218;
    bool headless = false;
    bool menu = true;
    bool fullscreen = false;
    bool selfTest = false;
    int auditSeeds = 0;
    std::string levelMode = "proc";
    std::string planPath;
};

Args parseArgs(int argc, char** argv) {
    Args a;
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        auto next = [&](const char* def) -> const char* { return (i + 1 < argc) ? argv[++i] : def; };
        if (arg == "--bench") a.benchFrames = std::atoi(next("300"));
        else if (arg == "--shots") a.shotDir = next("shots");
        else if (arg == "--width") a.width = std::atoi(next("1280"));
        else if (arg == "--height") a.height = std::atoi(next("720"));
        else if (arg == "--preset") a.preset = std::atoi(next("0"));
        else if (arg == "--seed") a.seed = std::atoi(next("20261218"));
        else if (arg == "--headless") a.headless = true;
        else if (arg == "--play") a.menu = false;
        else if (arg == "--fullscreen") a.fullscreen = true;
        else if (arg == "--selftest") a.selfTest = true;
        else if (arg == "--level") a.levelMode = next("proc");
        else if (arg == "--endless") a.endless = true;
        else if (arg == "--bounded") a.endless = false;
        else if (arg == "--walk") a.walkSeconds = std::atoi(next("600"));
        else if (arg == "--walk-all") a.walkRenderAll = true;
        else if (arg == "--still") a.still = true;
        else if (arg == "--plan") a.planPath = next("plan.png");
        else if (arg == "--audit") a.auditSeeds = std::atoi(next("100"));
    }
    return a;
}

#ifdef _WIN32
void installCrashHandler() {
    SetUnhandledExceptionFilter([](EXCEPTION_POINTERS* info) -> LONG {
        char msg[512];
        std::snprintf(msg, sizeof(msg),
                      "UNHANDLED EXCEPTION code=0x%08lx address=%p - see the log file for the last action",
                      info && info->ExceptionRecord ? info->ExceptionRecord->ExceptionCode : 0ul,
                      info && info->ExceptionRecord ? (void*)info->ExceptionRecord->ExceptionAddress : nullptr);
        LOG_ERROR("%s", msg);
        logShutdown();
        return EXCEPTION_EXECUTE_HANDLER;
    });
}
#endif

#ifdef _WIN32
void fatalMessage(const char* text) {
    MessageBoxA(nullptr, text, "THE BACKROOMS: LEVEL 0", MB_OK | MB_ICONERROR);
}
#else
void fatalMessage(const char*) {}
#endif

int runGame(int argc, char** argv) {
    Args args = parseArgs(argc, argv);
    logInit("backrooms-log.txt");
#ifdef _WIN32
    installCrashHandler();
#endif
    std::set_terminate([] {
        LOG_ERROR("std::terminate called");
        logShutdown();
        std::abort();
    });

    LOG_INFO("build: %s %s", __DATE__, __TIME__);

    Settings saved;
    saved.load("configs/settings.cfg");
    saved.load("settings.cfg");

    PlatformConfig cfg;
    cfg.width = saved.width;
    cfg.height = saved.height;
    cfg.fullscreen = saved.fullscreen;
    cfg.vsync = saved.vsync;
    if (args.width > 0) cfg.width = args.width;
    if (args.height > 0) cfg.height = args.height;
    if (args.fullscreen) cfg.fullscreen = true;
    cfg.headless = args.headless;
    cfg.title = "THE BACKROOMS: LEVEL 0";

    // The headless harness aliases createPlatform() to the offscreen context,
    // so a single factory keeps both builds working.
    Platform* platform = createPlatform();
    if (args.headless && !platform->isHeadless()) {
        LOG_WARN("--headless ignored: this build has a window system");
    }
    if (!platform->init(cfg)) {
        LOG_ERROR("platform init failed");
        fatalMessage("Could not create the game window.\n\n"
                     "This needs a GPU driver with OpenGL 3.3.\n"
                     "Update your NVIDIA driver and try again.\n\n"
                     "Details are in backrooms-log.txt next to the exe.");
        logShutdown();
        delete platform;
        return 1;
    }

    GameOptions options;
    options.benchFrames = args.benchFrames;
    options.preset = args.preset;
    options.walkSeconds = args.walkSeconds;
    options.walkRenderAll = args.walkRenderAll;
    options.still = args.still;
    options.shotDir = args.shotDir;
    options.seed = args.seed;
    options.startInMenu = args.menu;
    options.fixedLevel = (args.levelMode == "fixed");
    options.endless = args.endless && !options.fixedLevel;

    Game game;
    if (!game.init(platform, options)) {
        LOG_ERROR("game init failed");
        fatalMessage("The game failed to start.\n\n"
                     "Details are in backrooms-log.txt next to the exe.");
        platform->shutdown();
        logShutdown();
        delete platform;
        return 1;
    }

    if (args.auditSeeds > 0) {
        int bad = 0, reseeds = 0, rooms = 0;
        for (int i = 0; i < args.auditSeeds; i++) {
            int seed = 1000 + i * 37;
            Layout L;
            std::string why;
            if (!generateLayout(seed, L, &why)) {
                bad++;
                LOG_WARN("AUDIT seed %d: generator failed (%s)", seed, why.c_str());
                continue;
            }
            rooms += (int)L.rooms.size();
            if (L.seed != seed) reseeds++;
        }
        LOG_INFO("AUDIT %d seeds: %d generator failures, %d reseeded, %.1f rooms on average", args.auditSeeds, bad,
                 reseeds, args.auditSeeds ? (float)rooms / (float)args.auditSeeds : 0.0f);
        return bad == 0 ? 0 : 1;
    }

    if (args.selfTest) {
        int failures = game.runSelfTest();
        game.shutdown();
        platform->shutdown();
        delete platform;
        logShutdown();
        return failures == 0 ? 0 : 2;
    }
    if (!args.planPath.empty()) {
        game.runPlanRender(args.planPath);
        game.shutdown();
        platform->shutdown();
        delete platform;
        logShutdown();
        return 0;
    }
    if (args.walkSeconds > 0) {
        game.runWalkTest(args.walkSeconds);
    } else if (args.benchFrames > 0) {
        game.runBenchmark(args.benchFrames);
    } else if (!args.shotDir.empty()) {
        game.runShotCapture(args.shotDir);
    } else {
        game.run();
    }

    game.shutdown();
    platform->shutdown();
    delete platform;
    LOG_INFO("clean exit");
    logShutdown();
    return 0;
}

} // namespace

#ifdef _WIN32
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    return runGame(__argc, __argv);
}
#else
int main(int argc, char** argv) { return runGame(argc, argv); }
#endif
