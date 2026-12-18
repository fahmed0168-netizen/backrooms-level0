#include "UIRenderer.h"
#include "../Core/Log.h"
#include "../Renderer/ShaderSources.h"
#include <algorithm>
#include <cmath>
#include <cstring>

#define STB_TRUETYPE_IMPLEMENTATION
#include "../../third_party/stb/stb_truetype.h"

namespace {
constexpr int kAtlasSize = 1024;
}

void UIRenderer::buildFont(const unsigned char* ttfData, size_t ttfSize, float glyphPixels) {
    glyphPx_ = glyphPixels;
    std::vector<unsigned char> atlas((size_t)kAtlasSize * kAtlasSize, 0);

    stbtt_fontinfo font;
    if (!stbtt_InitFont(&font, ttfData, stbtt_GetFontOffsetForIndex(ttfData, 0))) {
        LOG_ERROR("UI font: stbtt_InitFont failed");
        return;
    }
    float scale = stbtt_ScaleForPixelHeight(&font, glyphPixels);
    int ascent = 0, descent = 0, lineGap = 0;
    stbtt_GetFontVMetrics(&font, &ascent, &descent, &lineGap);
    ascent_ = ascent * scale;
    descent_ = descent * scale;
    lineGap_ = lineGap * scale;

    int penX = 2, penY = 2, rowHeight = (int)std::ceil(glyphPixels * 1.4f);
    for (int c = 32; c < 127; c++) {
        int advance = 0, lsb = 0;
        stbtt_GetCodepointHMetrics(&font, c, &advance, &lsb);
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        stbtt_GetCodepointBitmapBox(&font, c, scale, scale, &x0, &y0, &x1, &y1);
        int gw = x1 - x0, gh = y1 - y0;
        if (gw <= 0 || gh <= 0) {
            glyphs_[c].advance = advance * scale;
            glyphs_[c].w = glyphs_[c].h = 0.0f;
            continue;
        }
        if (penX + gw + 2 >= kAtlasSize) { penX = 2; penY += rowHeight; }
        if (penY + gh + 2 >= kAtlasSize) { LOG_WARN("UI font atlas full at char %d", c); break; }
        std::vector<unsigned char> bitmap((size_t)gw * gh);
        stbtt_MakeCodepointBitmap(&font, bitmap.data(), gw, gh, gw, scale, scale, c);
        for (int y = 0; y < gh; y++) {
            std::memcpy(&atlas[(size_t)(penY + y) * kAtlasSize + penX], &bitmap[(size_t)y * gw], (size_t)gw);
        }
        Glyph& g = glyphs_[c];
        g.u0 = (float)penX / kAtlasSize;
        g.v0 = (float)penY / kAtlasSize;
        g.u1 = (float)(penX + gw) / kAtlasSize;
        g.v1 = (float)(penY + gh) / kAtlasSize;
        g.xoff = (float)x0;
        g.yoff = (float)y0;
        g.w = (float)gw;
        g.h = (float)gh;
        g.advance = advance * scale;
        penX += gw + 2;
    }

    // Expand single-channel coverage to RGBA and put a white texel in the corner.
    std::vector<unsigned char> rgba((size_t)kAtlasSize * kAtlasSize * 4);
    for (size_t i = 0; i < (size_t)kAtlasSize * kAtlasSize; i++) {
        unsigned char a = atlas[i];
        rgba[i * 4 + 0] = 255;
        rgba[i * 4 + 1] = 255;
        rgba[i * 4 + 2] = 255;
        rgba[i * 4 + 3] = a;
    }
    // White block at the very top-left, used for solid rectangles.
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++) {
            size_t i = ((size_t)y * kAtlasSize + x) * 4;
            rgba[i + 0] = rgba[i + 1] = rgba[i + 2] = rgba[i + 3] = 255;
        }

    glGenTextures(1, &tex_);
    glBindTexture(GL_TEXTURE_2D, tex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kAtlasSize, kAtlasSize, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
}

bool UIRenderer::init(const unsigned char* ttfData, size_t ttfSize, float glyphPixels) {
    if (!shader_.build(kUIVertexSrc, kUIFragmentSrc, "ui")) return false;
    buildFont(ttfData, ttfSize, glyphPixels);

    glGenVertexArrays(1, &vao_);
    glBindVertexArray(vao_);
    glGenBuffers(1, &vbo_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, 0, nullptr, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(UIVertex), (const void*)offsetof(UIVertex, pos));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(UIVertex), (const void*)offsetof(UIVertex, uv));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(UIVertex), (const void*)offsetof(UIVertex, color));
    glBindVertexArray(0);
    return true;
}

void UIRenderer::shutdown() {
    if (vbo_) { glDeleteBuffers(1, &vbo_); vbo_ = 0; }
    if (vao_) { glDeleteVertexArrays(1, &vao_); vao_ = 0; }
    if (tex_) { glDeleteTextures(1, &tex_); tex_ = 0; }
    shader_.destroy();
}

void UIRenderer::begin(int screenWidth, int screenHeight, const InputState& input) {
    screenW_ = std::max(1, screenWidth);
    screenH_ = std::max(1, screenHeight);
    mouseX_ = input.mouseX;
    mouseY_ = input.mouseY;
    mouseDown_ = input.mouseHeld(MOUSE_LEFT);
    mousePressed_ = input.mouseClicked(MOUSE_LEFT);
    mouseReleased_ = input.mouseReleased[MOUSE_LEFT];
    hotId_ = -1;
    verts_.clear();
    verts_.reserve(8192);
    drawCalls_ = 0;
}

void UIRenderer::pushQuad(const Rect& r, const glm::vec4& color, const glm::vec4& uv) {
    UIVertex a{{r.x, r.y}, {uv.x, uv.y}, color};
    UIVertex b{{r.x + r.w, r.y}, {uv.z, uv.y}, color};
    UIVertex c{{r.x + r.w, r.y + r.h}, {uv.z, uv.w}, color};
    UIVertex d{{r.x, r.y + r.h}, {uv.x, uv.w}, color};
    verts_.push_back(a); verts_.push_back(b); verts_.push_back(c);
    verts_.push_back(a); verts_.push_back(c); verts_.push_back(d);
}

void UIRenderer::rect(const Rect& r, const glm::vec4& color) {
    if (color.a <= 0.001f) return;
    pushQuad(r, color, glm::vec4(0.0005f, 0.0005f, 0.0035f, 0.0035f));
}

void UIRenderer::rectGradientV(const Rect& r, const glm::vec4& top, const glm::vec4& bottom) {
    const glm::vec4 uv(0.0005f, 0.0005f, 0.0035f, 0.0035f);
    UIVertex a{{r.x, r.y}, {uv.x, uv.y}, top};
    UIVertex b{{r.x + r.w, r.y}, {uv.z, uv.y}, top};
    UIVertex c{{r.x + r.w, r.y + r.h}, {uv.z, uv.w}, bottom};
    UIVertex d{{r.x, r.y + r.h}, {uv.x, uv.w}, bottom};
    verts_.push_back(a); verts_.push_back(b); verts_.push_back(c);
    verts_.push_back(a); verts_.push_back(c); verts_.push_back(d);
}

void UIRenderer::rectOutline(const Rect& r, const glm::vec4& color, float thickness) {
    rect({r.x, r.y, r.w, thickness}, color);
    rect({r.x, r.y + r.h - thickness, r.w, thickness}, color);
    rect({r.x, r.y, thickness, r.h}, color);
    rect({r.x + r.w - thickness, r.y, thickness, r.h}, color);
}

float UIRenderer::textWidth(float pixelSize, const std::string& s) const {
    float scale = pixelSize / glyphPx_;
    float w = 0.0f;
    for (unsigned char c : s) {
        if (c < 32 || c > 126) { w += glyphs_[(int)' '].advance * scale; continue; }
        w += glyphs_[(int)c].advance * scale;
    }
    return w;
}

void UIRenderer::text(float x, float y, float pixelSize, const glm::vec4& color, const std::string& s,
                      int align) {
    float scale = pixelSize / glyphPx_;
    float width = textWidth(pixelSize, s);
    float penX = x;
    if (align == ALIGN_CENTER) penX -= width * 0.5f;
    else if (align == ALIGN_RIGHT) penX -= width;

    float baseline = y + ascent_ * scale;
    for (unsigned char c : s) {
        if (c == '\n') continue;
        if (c < 32 || c > 126) c = ' ';
        const Glyph& g = glyphs_[(int)c];
        if (g.w > 0.0f) {
            Rect r{penX + g.xoff * scale, baseline + g.yoff * scale, g.w * scale, g.h * scale};
            pushQuad(r, color, glm::vec4(g.u0, g.v0, g.u1, g.v1));
        }
        penX += g.advance * scale;
    }
}

bool UIRenderer::button(int id, const Rect& r, const std::string& label, float fontSize, bool highlighted) {
    bool hovered = r.contains(mouseX_, mouseY_);
    if (hovered) hotId_ = id;
    bool clicked = false;
    if (hovered && mousePressed_) activeId_ = id;
    if (activeId_ == id && mouseReleased_) {
        if (hovered) clicked = true;
        activeId_ = -1;
    }

    float base = highlighted ? 0.10f : 0.055f;
    if (hovered) base = highlighted ? 0.17f : 0.11f;
    if (activeId_ == id) base = 0.035f;
    glm::vec4 fill(base, base * 0.97f, base * 0.88f, 0.92f);
    rect(r, fill);
    glm::vec4 border = hovered ? glm::vec4(0.78f, 0.68f, 0.42f, 0.95f)
                               : glm::vec4(0.42f, 0.38f, 0.28f, 0.75f);
    rectOutline(r, border, 1.0f);
    // A short accent bar on the left edge marks the focused row.
    if (hovered) rect({r.x, r.y, 3.0f, r.h}, glm::vec4(0.88f, 0.74f, 0.40f, 1.0f));

    glm::vec4 textColor = hovered ? glm::vec4(1.0f, 0.97f, 0.88f, 1.0f)
                                  : glm::vec4(0.82f, 0.79f, 0.70f, 1.0f);
    float ty = r.y + (r.h - lineHeight(fontSize)) * 0.5f;
    text(r.x + 18.0f, ty, fontSize, textColor, label, ALIGN_LEFT);
    return clicked;
}

bool UIRenderer::slider(int id, const Rect& r, const std::string& label, float& value, float minValue,
                        float maxValue, const std::string& valueText) {
    bool hovered = r.contains(mouseX_, mouseY_);
    if (hovered) hotId_ = id;
    if (hovered && mousePressed_) activeId_ = id;
    if (activeId_ == id && mouseReleased_) activeId_ = -1;

    bool changed = false;
    if (activeId_ == id && mouseDown_) {
        float trackX = r.x + r.w * 0.52f;
        float trackW = r.w * 0.40f;
        float t = (mouseX_ - trackX) / std::max(1.0f, trackW);
        t = std::max(0.0f, std::min(1.0f, t));
        float newValue = minValue + t * (maxValue - minValue);
        if (std::fabs(newValue - value) > 1e-5f) { value = newValue; changed = true; }
    }

    glm::vec4 labelColor = hovered ? glm::vec4(1.0f, 0.97f, 0.88f, 1.0f)
                                   : glm::vec4(0.78f, 0.76f, 0.68f, 1.0f);
    float fontSize = 16.0f;
    float ty = r.y + (r.h - lineHeight(fontSize)) * 0.5f;
    text(r.x + 6.0f, ty, fontSize, labelColor, label, ALIGN_LEFT);

    float trackX = r.x + r.w * 0.52f;
    float trackW = r.w * 0.40f;
    float cy = r.y + r.h * 0.5f;
    rect({trackX, cy - 2.0f, trackW, 4.0f}, glm::vec4(0.16f, 0.15f, 0.12f, 0.95f));
    float t = (maxValue > minValue) ? (value - minValue) / (maxValue - minValue) : 0.0f;
    t = std::max(0.0f, std::min(1.0f, t));
    rect({trackX, cy - 2.0f, trackW * t, 4.0f}, glm::vec4(0.80f, 0.66f, 0.34f, 1.0f));
    float knobX = trackX + trackW * t;
    glm::vec4 knob = hovered ? glm::vec4(1.0f, 0.93f, 0.72f, 1.0f) : glm::vec4(0.88f, 0.82f, 0.62f, 1.0f);
    rect({knobX - 5.0f, cy - 7.0f, 10.0f, 14.0f}, knob);

    text(r.x + r.w - 6.0f, ty, fontSize, glm::vec4(0.70f, 0.68f, 0.60f, 1.0f), valueText, ALIGN_RIGHT);
    return changed;
}

bool UIRenderer::toggle(int id, const Rect& r, const std::string& label, bool& value) {
    bool hovered = r.contains(mouseX_, mouseY_);
    if (hovered) hotId_ = id;
    bool clicked = false;
    if (hovered && mousePressed_) activeId_ = id;
    if (activeId_ == id && mouseReleased_) {
        if (hovered) { value = !value; clicked = true; }
        activeId_ = -1;
    }
    glm::vec4 labelColor = hovered ? glm::vec4(1.0f, 0.97f, 0.88f, 1.0f)
                                   : glm::vec4(0.78f, 0.76f, 0.68f, 1.0f);
    float fontSize = 16.0f;
    float ty = r.y + (r.h - lineHeight(fontSize)) * 0.5f;
    text(r.x + 6.0f, ty, fontSize, labelColor, label, ALIGN_LEFT);
    float boxSize = 16.0f;
    Rect box{r.x + r.w - boxSize - 8.0f, r.y + (r.h - boxSize) * 0.5f, boxSize, boxSize};
    rect(box, value ? glm::vec4(0.80f, 0.66f, 0.34f, 1.0f) : glm::vec4(0.14f, 0.13f, 0.11f, 1.0f));
    rectOutline(box, glm::vec4(0.60f, 0.55f, 0.40f, 0.9f), 1.0f);
    if (value) text(box.x + boxSize * 0.5f, box.y - 1.0f, 15.0f, glm::vec4(0.06f, 0.05f, 0.04f, 1.0f), "x",
                    ALIGN_CENTER);
    return clicked;
}

void UIRenderer::drawCursor(const glm::vec4& color) {
    float s = 2.0f;
    rect({mouseX_ - s * 0.5f, mouseY_ - 7.0f, s, 14.0f}, color);
    rect({mouseX_ - 7.0f, mouseY_ - s * 0.5f, 14.0f, s}, color);
}

void UIRenderer::end() {
    if (verts_.empty()) return;
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    shader_.use();
    shader_.setVec2("uScreen", glm::vec2((float)screenW_, (float)screenH_));
    shader_.setInt("uTex", 0);
    shader_.setInt("uUseTexture", 1);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex_);

    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(verts_.size() * sizeof(UIVertex)), verts_.data(), GL_DYNAMIC_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)verts_.size());
    glBindVertexArray(0);

    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    drawCalls_++;
    verts_.clear();
}
