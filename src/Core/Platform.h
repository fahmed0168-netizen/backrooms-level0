#pragma once
#include "Input.h"
#include <string>

struct PlatformConfig {
    int width = 1280;
    int height = 720;
    const char* title = "THE BACKROOMS: LEVEL 0";
    bool fullscreen = false;
    bool vsync = true;
    bool resizable = true;
    bool headless = false;
    int  samples = 0;   // MSAA for the default framebuffer (0 = off)
};

// One interface for the real window (GLFW on Windows/Linux) and the offscreen
// harness used to render verification frames without a display.
class Platform {
public:
    virtual ~Platform() {}
    virtual bool init(const PlatformConfig& cfg) = 0;
    virtual void shutdown() = 0;
    virtual void pollEvents() = 0;
    virtual void swapBuffers() = 0;
    virtual double timeSeconds() const = 0;
    virtual void setCursorCaptured(bool captured) = 0;
    virtual bool cursorCaptured() const = 0;
    virtual void applyVideoMode(int width, int height, bool fullscreen, bool vsync) = 0;
    virtual int width() const = 0;
    virtual int height() const = 0;
    virtual void* procAddress(const char* name) = 0;
    virtual const InputState& input() const = 0;
    virtual InputState& mutableInput() = 0;
    virtual bool shouldClose() const = 0;
    virtual void requestClose() = 0;
    virtual bool isHeadless() const { return false; }
    // Headless only: read the current default framebuffer into RGBA8 pixels.
    virtual void readPixels(int w, int h, unsigned char* rgba) {}
    virtual double lastFrameTimeMs() const { return 0.0; }
};

Platform* createPlatform();
Platform* createHeadlessPlatform();   // offscreen EGL harness (verification builds)
