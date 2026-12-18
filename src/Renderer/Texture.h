#pragma once
#include "../Core/GL.h"
#include <cstdint>
#include <string>
#include <vector>

struct Image {
    int width = 0, height = 0;
    std::vector<uint8_t> pixels;   // RGBA8
};

class Texture {
public:
    bool create(const Image& img, bool repeat = true, bool mipmaps = true, const char* debugName = "");
    void destroy();
    GLuint id() const { return id_; }
    int width() const { return width_; }
    int height() const { return height_; }

private:
    GLuint id_ = 0;
    int width_ = 0, height_ = 0;
};

// Small image helpers shared by the procedural texture set.
namespace imageops {
Image solid(int w, int h, uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255);
// Builds a tangent-space normal map from the luminance of `height`.
Image normalFromHeight(const Image& height, float strength);
Image grayscale(int w, int h, float value);
}
