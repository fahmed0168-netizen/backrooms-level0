// Real window + OpenGL 3.3 core context + input through GLFW.
#include "Platform.h"
#include "GL.h"
#include "Log.h"

#define GLFW_INCLUDE_NONE
#include "../../third_party/glfw_include/glfw3.h"

#include <cstring>

namespace {

void glfwErrorCallback(int code, const char* desc) {
    LOG_ERROR("GLFW error %d: %s", code, desc);
}

class GLFWPlatform : public Platform {
public:
    bool init(const PlatformConfig& cfg) override {
        glfwSetErrorCallback(glfwErrorCallback);
        if (!glfwInit()) { LOG_ERROR("glfwInit failed"); return false; }

        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_FALSE);
        glfwWindowHint(GLFW_SAMPLES, cfg.samples);
        glfwWindowHint(GLFW_RESIZABLE, cfg.resizable ? GLFW_TRUE : GLFW_FALSE);
        glfwWindowHint(GLFW_VISIBLE, GLFW_TRUE);
        glfwWindowHint(GLFW_DOUBLEBUFFER, GLFW_TRUE);
        glfwWindowHint(GLFW_DEPTH_BITS, 24);
        glfwWindowHint(GLFW_STENCIL_BITS, 8);

        window_ = glfwCreateWindow(cfg.width, cfg.height, cfg.title, nullptr, nullptr);
        if (!window_) {
            // Some older drivers refuse a core profile but still provide 3.3.
            LOG_WARN("3.3 core context refused, retrying without the core profile flag");
            glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_ANY_PROFILE);
            window_ = glfwCreateWindow(cfg.width, cfg.height, cfg.title, nullptr, nullptr);
        }
        if (!window_) {
            LOG_ERROR("glfwCreateWindow failed - this GPU/driver has no OpenGL 3.3 context");
            glfwTerminate();
            return false;
        }
        glfwMakeContextCurrent(window_);
        glfwSwapInterval(cfg.vsync ? 1 : 0);

        if (!glLoadFunctions([](const char* n) -> void* { return (void*)glfwGetProcAddress(n); })) {
            LOG_ERROR("Could not resolve the OpenGL 3.3 entry points");
            return false;
        }

        glfwSetWindowUserPointer(window_, this);
        glfwSetKeyCallback(window_, keyCallback);
        glfwSetCharCallback(window_, nullptr);
        glfwSetMouseButtonCallback(window_, mouseButtonCallback);
        glfwSetCursorPosCallback(window_, cursorPosCallback);
        glfwSetScrollCallback(window_, scrollCallback);
        glfwSetFramebufferSizeCallback(window_, framebufferSizeCallback);

        int fbw = 0, fbh = 0;
        glfwGetFramebufferSize(window_, &fbw, &fbh);
        width_ = fbw; height_ = fbh;
        fullscreen_ = cfg.fullscreen;
        vsync_ = cfg.vsync;
        if (cfg.fullscreen) applyVideoMode(width_, height_, true, cfg.vsync);

        LOG_INFO("GLFW window %dx%d, GL %s / %s", width_, height_,
                 (const char*)glGetString(GL_VERSION), (const char*)glGetString(GL_RENDERER));
        return true;
    }

    void shutdown() override {
        if (window_) { glfwDestroyWindow(window_); window_ = nullptr; }
        glfwTerminate();
    }

    void pollEvents() override {
        input_.clearTransitions();
        glfwPollEvents();
        if (cursorCaptured_) {
            // Delta accumulates from the cursor callback; keep an absolute
            // position too so the UI can still read something sane.
            input_.mouseX += input_.mouseDX;
            input_.mouseY += input_.mouseDY;
            if (input_.mouseX < 0) input_.mouseX = 0;
            if (input_.mouseY < 0) input_.mouseY = 0;
            if (input_.mouseX > width_) input_.mouseX = (float)width_;
            if (input_.mouseY > height_) input_.mouseY = (float)height_;
        }
    }

    void swapBuffers() override {
        glfwSwapBuffers(window_);
    }

    double timeSeconds() const override { return glfwGetTime(); }

    void setCursorCaptured(bool captured) override {
        if (captured == cursorCaptured_) return;
        cursorCaptured_ = captured;
        if (captured) {
            glfwSetInputMode(window_, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
            if (glfwRawMouseMotionSupported()) glfwSetInputMode(window_, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
        } else {
            if (glfwRawMouseMotionSupported()) glfwSetInputMode(window_, GLFW_RAW_MOUSE_MOTION, GLFW_FALSE);
            glfwSetInputMode(window_, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            double mx = 0, my = 0;
            glfwGetCursorPos(window_, &mx, &my);
            input_.mouseX = (float)mx; input_.mouseY = (float)my;
        }
    }

    bool cursorCaptured() const override { return cursorCaptured_; }

    void applyVideoMode(int w, int h, bool fullscreen, bool vsync) override {
        if (fullscreen && !fullscreen_) {
            GLFWmonitor* mon = glfwGetPrimaryMonitor();
            const GLFWvidmode* mode = mon ? glfwGetVideoMode(mon) : nullptr;
            if (mode) {
                glfwSetWindowMonitor(window_, mon, 0, 0, mode->width, mode->height, mode->refreshRate);
                fullscreen_ = true;
            }
        } else if (!fullscreen && fullscreen_) {
            glfwSetWindowMonitor(window_, nullptr, 100, 100, w, h, GLFW_DONT_CARE);
            fullscreen_ = false;
        } else if (!fullscreen) {
            glfwSetWindowSize(window_, w, h);
        }
        glfwSwapInterval(vsync ? 1 : 0);
        vsync_ = vsync;
        int fbw = 0, fbh = 0;
        glfwGetFramebufferSize(window_, &fbw, &fbh);
        width_ = fbw; height_ = fbh;
    }

    int width() const override { return width_; }
    int height() const override { return height_; }
    void* procAddress(const char* name) override { return (void*)glfwGetProcAddress(name); }
    const InputState& input() const override { return input_; }
    InputState& mutableInput() override { return input_; }
    bool shouldClose() const override { return glfwWindowShouldClose(window_) != 0; }
    void requestClose() override { glfwSetWindowShouldClose(window_, GLFW_TRUE); }

private:
    static GLFWPlatform* self(GLFWwindow* w) { return (GLFWPlatform*)glfwGetWindowUserPointer(w); }

    static void keyCallback(GLFWwindow* w, int key, int scancode, int action, int mods) {
        (void)scancode; (void)mods;
        GLFWPlatform* p = self(w);
        if (!p || key < 0 || key >= KEY_COUNT) return;
        if (action == GLFW_PRESS) { p->input_.down[key] = true; p->input_.pressed[key] = true; }
        else if (action == GLFW_RELEASE) { p->input_.down[key] = false; p->input_.released[key] = true; }
    }

    static void mouseButtonCallback(GLFWwindow* w, int button, int action, int mods) {
        (void)mods;
        GLFWPlatform* p = self(w);
        if (!p || button < 0 || button >= MOUSE_COUNT) return;
        if (action == GLFW_PRESS) { p->input_.mouseDown[button] = true; p->input_.mousePressed[button] = true; }
        else if (action == GLFW_RELEASE) { p->input_.mouseDown[button] = false; p->input_.mouseReleased[button] = true; }
    }

    static void cursorPosCallback(GLFWwindow* w, double x, double y) {
        GLFWPlatform* p = self(w);
        if (!p) return;
        if (p->cursorCaptured_) {
            p->input_.mouseDX += (float)(x - p->lastCursorX_);
            p->input_.mouseDY += (float)(y - p->lastCursorY_);
        } else {
            p->input_.mouseX = (float)x;
            p->input_.mouseY = (float)y;
        }
        p->lastCursorX_ = x;
        p->lastCursorY_ = y;
    }

    static void scrollCallback(GLFWwindow* w, double dx, double dy) {
        (void)dx;
        GLFWPlatform* p = self(w);
        if (p) p->input_.scroll += (float)dy;
    }

    static void framebufferSizeCallback(GLFWwindow* w, int width, int height) {
        GLFWPlatform* p = self(w);
        if (p) { p->width_ = width; p->height_ = height; }
    }

    GLFWwindow* window_ = nullptr;
    InputState input_;
    int width_ = 1280, height_ = 720;
    bool fullscreen_ = false, vsync_ = true, cursorCaptured_ = false;
    double lastCursorX_ = 0.0, lastCursorY_ = 0.0;
};

} // namespace

Platform* createPlatform() { return new GLFWPlatform(); }
