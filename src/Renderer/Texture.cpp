#include "Texture.h"
#include <glm/glm.hpp>
#include "../Core/Log.h"
#include <algorithm>
#include <cmath>

bool Texture::create(const Image& img, bool repeat, bool mipmaps, const char* debugName) {
    if (img.width <= 0 || img.height <= 0 || img.pixels.empty()) return false;
    glGenTextures(1, &id_);
    glBindTexture(GL_TEXTURE_2D, id_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, img.width, img.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, img.pixels.data());
    GLenum wrap = repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, (GLint)wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, (GLint)wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, (GLint)(mipmaps ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    if (mipmaps) glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
    width_ = img.width;
    height_ = img.height;
    (void)debugName;
    return true;
}

void Texture::destroy() { if (id_) { glDeleteTextures(1, &id_); id_ = 0; } }

namespace imageops {

Image solid(int w, int h, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    Image img;
    img.width = w; img.height = h;
    img.pixels.resize((size_t)w * h * 4);
    for (size_t i = 0; i < (size_t)w * h; i++) {
        img.pixels[i * 4 + 0] = r; img.pixels[i * 4 + 1] = g;
        img.pixels[i * 4 + 2] = b; img.pixels[i * 4 + 3] = a;
    }
    return img;
}

Image normalFromHeight(const Image& height, float strength) {
    Image out;
    out.width = height.width; out.height = height.height;
    out.pixels.resize(height.pixels.size());
    auto lum = [&](int x, int y) {
        x = std::max(0, std::min(height.width - 1, x));
        y = std::max(0, std::min(height.height - 1, y));
        size_t i = ((size_t)y * height.width + x) * 4;
        return (height.pixels[i] / 255.0f) * 0.299f + (height.pixels[i + 1] / 255.0f) * 0.587f +
               (height.pixels[i + 2] / 255.0f) * 0.114f;
    };
    for (int y = 0; y < height.height; y++) {
        for (int x = 0; x < height.width; x++) {
            float dx = (lum(x + 1, y) - lum(x - 1, y)) * strength;
            float dy = (lum(x, y + 1) - lum(x, y - 1)) * strength;
            glm::vec3 n = glm::normalize(glm::vec3(-dx, -dy, 1.0f));
            size_t i = ((size_t)y * height.width + x) * 4;
            out.pixels[i + 0] = (uint8_t)((n.x * 0.5f + 0.5f) * 255.0f);
            out.pixels[i + 1] = (uint8_t)((n.y * 0.5f + 0.5f) * 255.0f);
            out.pixels[i + 2] = (uint8_t)((n.z * 0.5f + 0.5f) * 255.0f);
            out.pixels[i + 3] = 255;
        }
    }
    return out;
}

Image grayscale(int w, int h, float value) {
    uint8_t v = (uint8_t)std::max(0.0f, std::min(1.0f, value)) * 255;
    return solid(w, h, v, v, v, 255);
}

} // namespace imageops
