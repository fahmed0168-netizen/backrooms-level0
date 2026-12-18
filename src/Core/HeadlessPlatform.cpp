// Offscreen OpenGL 3.3 core context through EGL (Mesa surfaceless / llvmpipe).
// Used by the verification harness: renders real frames with no display.
#include "Platform.h"
#include "GL.h"
#include "Log.h"

#include <dlfcn.h>
#include <cstring>
#include <cstdlib>

namespace {

typedef void* EGLDisplay;
typedef void* EGLConfig;
typedef void* EGLContext;
typedef void* EGLSurface;
typedef unsigned int EGLBoolean;
typedef int EGLint;
typedef unsigned int EGLenum;

enum {
    EGL_SUCCESS = 0x3000,
    EGL_NO_DISPLAY = 0,
    EGL_NO_CONTEXT = 0,
    EGL_NO_SURFACE = 0,
    EGL_DEFAULT_DISPLAY = 0,
    EGL_SURFACE_TYPE = 0x3033,
    EGL_PBUFFER_BIT = 0x0001,
    EGL_RENDERABLE_TYPE = 0x3040,
    EGL_OPENGL_BIT = 0x0008,
    EGL_RED_SIZE = 0x3024,
    EGL_GREEN_SIZE = 0x3023,
    EGL_BLUE_SIZE = 0x3022,
    EGL_ALPHA_SIZE = 0x3021,
    EGL_DEPTH_SIZE = 0x3025,
    EGL_WIDTH = 0x3057,
    EGL_HEIGHT = 0x3056,
    EGL_CONTEXT_MAJOR_VERSION = 0x3098,
    EGL_CONTEXT_MINOR_VERSION = 0x30FB,
    EGL_CONTEXT_OPENGL_PROFILE_MASK = 0x30FD,
    EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT = 0x0001,
    EGL_PLATFORM_SURFACELESS_MESA = 0x31DD,
    EGL_OPENGL_API = 0x30A2
};

typedef EGLDisplay (*PFN_eglGetDisplay)(void*);
typedef EGLDisplay (*PFN_eglGetPlatformDisplayEXT)(EGLenum, void*, const EGLint*);
typedef EGLBoolean (*PFN_eglInitialize)(EGLDisplay, EGLint*, EGLint*);
typedef EGLBoolean (*PFN_eglChooseConfig)(EGLDisplay, const EGLint*, EGLConfig*, EGLint, EGLint*);
typedef EGLContext (*PFN_eglCreateContext)(EGLDisplay, EGLConfig, EGLContext, const EGLint*);
typedef EGLSurface (*PFN_eglCreatePbufferSurface)(EGLDisplay, EGLConfig, const EGLint*);
typedef EGLBoolean (*PFN_eglMakeCurrent)(EGLDisplay, EGLSurface, EGLSurface, EGLContext);
typedef EGLBoolean (*PFN_eglBindAPI)(EGLenum);
typedef void* (*PFN_eglGetProcAddress)(const char*);

// Set once at init so the GL loader callback can stay a plain function pointer.
PFN_eglGetProcAddress g_eglGetProcAddress = nullptr;

class HeadlessPlatform : public Platform {
public:
    bool init(const PlatformConfig& cfg) override {
        width_ = cfg.width;
        height_ = cfg.height;

        eglLib_ = dlopen("libEGL.so.1", RTLD_NOW | RTLD_GLOBAL);
        if (!eglLib_) eglLib_ = dlopen("libEGL.so", RTLD_NOW | RTLD_GLOBAL);
        glLib_ = dlopen("libGL.so.1", RTLD_NOW | RTLD_GLOBAL);
        if (!eglLib_ || !glLib_) { LOG_ERROR("headless: libEGL/libGL not available"); return false; }

        auto sym = [&](const char* n) -> void* { return dlsym(eglLib_, n); };
        eglGetDisplay = (PFN_eglGetDisplay)sym("eglGetDisplay");
        eglGetPlatformDisplayEXT = (PFN_eglGetPlatformDisplayEXT)sym("eglGetPlatformDisplayEXT");
        eglInitialize = (PFN_eglInitialize)sym("eglInitialize");
        eglChooseConfig = (PFN_eglChooseConfig)sym("eglChooseConfig");
        eglCreateContext = (PFN_eglCreateContext)sym("eglCreateContext");
        eglCreatePbufferSurface = (PFN_eglCreatePbufferSurface)sym("eglCreatePbufferSurface");
        eglMakeCurrent = (PFN_eglMakeCurrent)sym("eglMakeCurrent");
        eglBindAPI = (PFN_eglBindAPI)sym("eglBindAPI");
        eglGetProcAddressFn = (PFN_eglGetProcAddress)sym("eglGetProcAddress");
        g_eglGetProcAddress = eglGetProcAddressFn;
        // Platform display is an extension entry point: it is not exported by
        // the library, only reachable through eglGetProcAddress.
        if (!eglGetPlatformDisplayEXT && eglGetProcAddressFn) {
            eglGetPlatformDisplayEXT =
                (PFN_eglGetPlatformDisplayEXT)(void*)eglGetProcAddressFn("eglGetPlatformDisplayEXT");
        }
        if (!eglGetDisplay || !eglInitialize || !eglChooseConfig || !eglCreateContext || !eglMakeCurrent) {
            LOG_ERROR("headless: EGL entry points missing");
            return false;
        }

        dpy_ = nullptr;
        if (eglGetPlatformDisplayEXT) dpy_ = eglGetPlatformDisplayEXT(EGL_PLATFORM_SURFACELESS_MESA, (void*)0, nullptr);
        if (!dpy_) dpy_ = eglGetDisplay((void*)0);
        if (!dpy_ || !eglInitialize(dpy_, nullptr, nullptr)) {
            LOG_ERROR("headless: eglInitialize failed");
            return false;
        }
        eglBindAPI(EGL_OPENGL_API);

        const EGLint cfgAttribs[] = {
            EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
            EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
            EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
            EGL_DEPTH_SIZE, 24,
            0x3038 /* EGL_NONE */
        };
        EGLConfig config = nullptr;
        EGLint numConfigs = 0;
        if (!eglChooseConfig(dpy_, cfgAttribs, &config, 1, &numConfigs) || numConfigs < 1) {
            LOG_ERROR("headless: eglChooseConfig found no usable config");
            return false;
        }
        const EGLint ctxAttribs[] = {
            EGL_CONTEXT_MAJOR_VERSION, 3,
            EGL_CONTEXT_MINOR_VERSION, 3,
            EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
            0x3038
        };
        ctx_ = eglCreateContext(dpy_, config, nullptr, ctxAttribs);
        if (!ctx_) { LOG_ERROR("headless: eglCreateContext(3.3 core) failed"); return false; }

        if (!eglMakeCurrent(dpy_, nullptr, nullptr, ctx_)) {
            const EGLint pbAttribs[] = { EGL_WIDTH, width_, EGL_HEIGHT, height_, 0x3038 };
            surf_ = eglCreatePbufferSurface(dpy_, config, pbAttribs);
            if (!surf_ || !eglMakeCurrent(dpy_, surf_, surf_, ctx_)) {
                LOG_ERROR("headless: eglMakeCurrent failed");
                return false;
            }
        }

        if (!glLoadFunctions([](const char* n) -> void* {
                void* p = g_eglGetProcAddress ? (void*)g_eglGetProcAddress(n) : nullptr;
                if (!p) p = dlsym(RTLD_DEFAULT, n);
                return p;
            })) {
            return false;
        }
        LOG_INFO("headless GL %s / %s", (const char*)glGetString(GL_VERSION), (const char*)glGetString(GL_RENDERER));
        return true;
    }

    void shutdown() override {
        if (eglMakeCurrent && dpy_) eglMakeCurrent(dpy_, nullptr, nullptr, nullptr);
    }

    void pollEvents() override { input_.clearTransitions(); }
    void swapBuffers() override {}
    double timeSeconds() const override { return time_; }
    void setCursorCaptured(bool c) override { cursorCaptured_ = c; }
    bool cursorCaptured() const override { return cursorCaptured_; }
    void applyVideoMode(int w, int h, bool, bool) override { width_ = w; height_ = h; }
    int width() const override { return width_; }
    int height() const override { return height_; }
    void* procAddress(const char* name) override {
        void* p = eglGetProcAddressFn ? (void*)eglGetProcAddressFn(name) : nullptr;
        if (!p) p = dlsym(RTLD_DEFAULT, name);
        return p;
    }
    const InputState& input() const override { return input_; }
    InputState& mutableInput() override { return input_; }
    bool shouldClose() const override { return close_; }
    void requestClose() override { close_ = true; }
    bool isHeadless() const override { return true; }
    void setTime(double t) { time_ = t; }

private:
    void* eglLib_ = nullptr;
    void* glLib_ = nullptr;
    EGLDisplay dpy_ = nullptr;
    EGLContext ctx_ = nullptr;
    EGLSurface surf_ = nullptr;
    PFN_eglGetDisplay eglGetDisplay = nullptr;
    PFN_eglGetPlatformDisplayEXT eglGetPlatformDisplayEXT = nullptr;
    PFN_eglInitialize eglInitialize = nullptr;
    PFN_eglChooseConfig eglChooseConfig = nullptr;
    PFN_eglCreateContext eglCreateContext = nullptr;
    PFN_eglCreatePbufferSurface eglCreatePbufferSurface = nullptr;
    PFN_eglMakeCurrent eglMakeCurrent = nullptr;
    PFN_eglBindAPI eglBindAPI = nullptr;
    PFN_eglGetProcAddress eglGetProcAddressFn = nullptr;

    InputState input_;
    int width_ = 1280, height_ = 720;
    bool cursorCaptured_ = false, close_ = false;
    double time_ = 0.0;
};

} // namespace

Platform* createHeadlessPlatform() { return new HeadlessPlatform(); }

// The verification harness is the only platform in this build, so the normal
// factory falls back to it.
#if !defined(_WIN32)
Platform* createPlatform() { return createHeadlessPlatform(); }
#endif
