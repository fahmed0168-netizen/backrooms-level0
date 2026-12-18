#pragma once
#include "../Core/GL.h"
#include "../Core/Input.h"
#include "../Renderer/Shader.h"
#include <glm/glm.hpp>
#include <string>
#include <vector>

struct Rect {
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    bool contains(float px, float py) const {
        return px >= x && py >= y && px <= x + w && py <= y + h;
    }
};

enum TextAlign { ALIGN_LEFT = 0, ALIGN_CENTER = 1, ALIGN_RIGHT = 2 };

// Immediate-mode UI: one vertex buffer, one texture atlas (font glyphs plus a
// white texel), mouse-driven widgets, scaled text rendered from a real font.
class UIRenderer {
public:
    bool init(const unsigned char* ttfData, size_t ttfSize, float glyphPixels = 44.0f);
    void shutdown();

    void begin(int screenWidth, int screenHeight, const InputState& input);
    void end();

    void rect(const Rect& r, const glm::vec4& color);
    void rectGradientV(const Rect& r, const glm::vec4& top, const glm::vec4& bottom);
    void rectOutline(const Rect& r, const glm::vec4& color, float thickness = 1.0f);

    void text(float x, float y, float pixelSize, const glm::vec4& color, const std::string& s,
              int align = ALIGN_LEFT);
    float textWidth(float pixelSize, const std::string& s) const;
    float lineHeight(float pixelSize) const { return pixelSize * 1.32f; }

    // Widgets. Return true when the user changed something this frame.
    bool button(int id, const Rect& r, const std::string& label, float fontSize = 17.0f,
                bool highlighted = false);
    bool slider(int id, const Rect& r, const std::string& label, float& value, float minValue,
                float maxValue, const std::string& valueText);
    bool toggle(int id, const Rect& r, const std::string& label, bool& value);

    void drawCursor(const glm::vec4& color);

    int screenWidth() const { return screenW_; }
    int screenHeight() const { return screenH_; }
    float mouseX() const { return mouseX_; }
    float mouseY() const { return mouseY_; }
    int drawCallCount() const { return drawCalls_; }

private:
    struct Glyph {
        float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
        float xoff = 0, yoff = 0, w = 0, h = 0, advance = 0;
    };
    struct UIVertex {
        glm::vec2 pos;
        glm::vec2 uv;
        glm::vec4 color;
    };

    void pushQuad(const Rect& r, const glm::vec4& color, const glm::vec4& uvRect);
    void flush();
    void buildFont(const unsigned char* ttfData, size_t ttfSize, float glyphPixels);

    Shader shader_;
    GLuint vao_ = 0, vbo_ = 0, tex_ = 0;
    std::vector<UIVertex> verts_;
    Glyph glyphs_[256];
    float ascent_ = 0.0f, descent_ = 0.0f, lineGap_ = 0.0f, glyphPx_ = 44.0f;
    int screenW_ = 1280, screenH_ = 720;
    float mouseX_ = 0.0f, mouseY_ = 0.0f;
    bool mouseDown_ = false, mousePressed_ = false, mouseReleased_ = false;
    int hotId_ = -1, activeId_ = -1;
    int drawCalls_ = 0;
};
