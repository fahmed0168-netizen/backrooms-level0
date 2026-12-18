#pragma once
#include "../Renderer/Mesh.h"
#include "../Physics/Collision.h"
#include <glm/glm.hpp>
#include <vector>

// Collects quads into one static batch. UVs are world-space so neighbouring
// pieces line up instead of each quad restarting the texture.
class GeometryBuilder {
public:
    void clear();

    // Axis-aligned box; collision box added too when requested.
    void addBox(const glm::vec3& min, const glm::vec3& max, float uvPerMetre, bool collide, int faceMask = 0x3F);

    // Horizontal surface (floor facing up, ceiling facing down).
    void addFloor(float x0, float z0, float x1, float z1, float y, float uvPerMetre, bool collide = true);
    void addCeiling(float x0, float z0, float x1, float z1, float y, float uvPerMetre, bool collide = true);

    // Wall along the X axis (constant z) or Z axis (constant x).
    void addWallX(float x0, float x1, float z, float y0, float y1, float thickness, float uvPerMetre, bool collide);
    void addWallZ(float z0, float z1, float x, float y0, float y1, float thickness, float uvPerMetre, bool collide);

    Mesh build();
    const std::vector<AABB>& collisionBoxes() const { return collisions_; }
    size_t vertexCount() const { return vertices_.size(); }

private:
    void quad(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d,
              const glm::vec3& normal, const glm::vec2& uva, const glm::vec2& uvb,
              const glm::vec2& uvc, const glm::vec2& uvd);

    std::vector<Vertex> vertices_;
    std::vector<uint32_t> indices_;
    std::vector<AABB> collisions_;
};
