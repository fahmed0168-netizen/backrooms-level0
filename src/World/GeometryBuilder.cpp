#include "GeometryBuilder.h"

void GeometryBuilder::clear() {
    vertices_.clear();
    indices_.clear();
    collisions_.clear();
}

void GeometryBuilder::quad(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d,
                           const glm::vec3& normal, const glm::vec2& uva, const glm::vec2& uvb,
                           const glm::vec2& uvc, const glm::vec2& uvd) {
    uint32_t base = (uint32_t)vertices_.size();
    vertices_.push_back({a, normal, uva});
    vertices_.push_back({b, normal, uvb});
    vertices_.push_back({c, normal, uvc});
    vertices_.push_back({d, normal, uvd});
    indices_.push_back(base + 0); indices_.push_back(base + 1); indices_.push_back(base + 2);
    indices_.push_back(base + 0); indices_.push_back(base + 2); indices_.push_back(base + 3);
}

void GeometryBuilder::addBox(const glm::vec3& mn, const glm::vec3& mx, float uv, bool collide, int faceMask) {
    const float s = 1.0f / uv;
    // +X
    if (faceMask & 1)
        quad({mx.x, mn.y, mx.z}, {mx.x, mn.y, mn.z}, {mx.x, mx.y, mn.z}, {mx.x, mx.y, mx.z},
             {1, 0, 0}, {-mx.z * s, mn.y * s}, {-mn.z * s, mn.y * s}, {-mn.z * s, mx.y * s}, {-mx.z * s, mx.y * s});
    // -X
    if (faceMask & 2)
        quad({mn.x, mn.y, mn.z}, {mn.x, mn.y, mx.z}, {mn.x, mx.y, mx.z}, {mn.x, mx.y, mn.z},
             {-1, 0, 0}, {mn.z * s, mn.y * s}, {mx.z * s, mn.y * s}, {mx.z * s, mx.y * s}, {mn.z * s, mx.y * s});
    // +Z
    if (faceMask & 4)
        quad({mn.x, mn.y, mx.z}, {mx.x, mn.y, mx.z}, {mx.x, mx.y, mx.z}, {mn.x, mx.y, mx.z},
             {0, 0, 1}, {mn.x * s, mn.y * s}, {mx.x * s, mn.y * s}, {mx.x * s, mx.y * s}, {mn.x * s, mx.y * s});
    // -Z
    if (faceMask & 8)
        quad({mx.x, mn.y, mn.z}, {mn.x, mn.y, mn.z}, {mn.x, mx.y, mn.z}, {mx.x, mx.y, mn.z},
             {0, 0, -1}, {-mx.x * s, mn.y * s}, {-mn.x * s, mn.y * s}, {-mn.x * s, mx.y * s}, {-mx.x * s, mx.y * s});
    // +Y (top)
    if (faceMask & 16)
        quad({mn.x, mx.y, mx.z}, {mx.x, mx.y, mx.z}, {mx.x, mx.y, mn.z}, {mn.x, mx.y, mn.z},
             {0, 1, 0}, {mn.x * s, mx.z * s}, {mx.x * s, mx.z * s}, {mx.x * s, mn.z * s}, {mn.x * s, mn.z * s});
    // -Y (bottom)
    if (faceMask & 32)
        quad({mn.x, mn.y, mn.z}, {mx.x, mn.y, mn.z}, {mx.x, mn.y, mx.z}, {mn.x, mn.y, mx.z},
             {0, -1, 0}, {mn.x * s, mn.z * s}, {mx.x * s, mn.z * s}, {mx.x * s, mx.z * s}, {mn.x * s, mx.z * s});

    if (collide) collisions_.push_back({mn, mx});
}

void GeometryBuilder::addFloor(float x0, float z0, float x1, float z1, float y, float uv, bool collide) {
    const float s = 1.0f / uv;
    quad({x0, y, z1}, {x1, y, z1}, {x1, y, z0}, {x0, y, z0}, {0, 1, 0},
         {x0 * s, z1 * s}, {x1 * s, z1 * s}, {x1 * s, z0 * s}, {x0 * s, z0 * s});
    if (collide) collisions_.push_back({{x0, y - 0.4f, z0}, {x1, y, z1}});
}

void GeometryBuilder::addCeiling(float x0, float z0, float x1, float z1, float y, float uv, bool collide) {
    const float s = 1.0f / uv;
    quad({x0, y, z0}, {x1, y, z0}, {x1, y, z1}, {x0, y, z1}, {0, -1, 0},
         {x0 * s, z0 * s}, {x1 * s, z0 * s}, {x1 * s, z1 * s}, {x0 * s, z1 * s});
    if (collide) collisions_.push_back({{x0, y, z0}, {x1, y + 0.3f, z1}});
}

void GeometryBuilder::addWallX(float x0, float x1, float z, float y0, float y1, float thickness, float uv, bool collide) {
    float h = thickness * 0.5f;
    addBox({x0, y0, z - h}, {x1, y1, z + h}, uv, collide, 0x3F);
}

void GeometryBuilder::addWallZ(float z0, float z1, float x, float y0, float y1, float thickness, float uv, bool collide) {
    float h = thickness * 0.5f;
    addBox({x - h, y0, z0}, {x + h, y1, z1}, uv, collide, 0x3F);
}

Mesh GeometryBuilder::build() {
    Mesh m;
    m.upload(vertices_, indices_);
    return m;
}
