#pragma once
#include <glm/glm.hpp>
#include <vector>

struct AABB {
    glm::vec3 min{0.0f};
    glm::vec3 max{0.0f};
    bool overlaps(const AABB& o) const {
        return (min.x < o.max.x && max.x > o.min.x) &&
               (min.y < o.max.y && max.y > o.min.y) &&
               (min.z < o.max.z && max.z > o.min.z);
    }
};

struct RayHit {
    bool hit = false;
    float distance = 0.0f;
    glm::vec3 point{0.0f};
    glm::vec3 normal{0.0f};
    int boxIndex = -1;
};

struct MoveResult {
    glm::vec3 position{0.0f};
    bool grounded = false;
    bool hitWall = false;
    bool hitCeiling = false;
    float steppedUp = 0.0f;
};

// Axis-aligned static collision. Everything in Level 0 is built from boxes, so
// a per-axis sweep with push-out is exact and cheap, and sliding along walls
// falls out of it naturally.
class CollisionWorld {
public:
    void clear() { boxes_.clear(); }
    void add(const AABB& box) { boxes_.push_back(box); }
    const std::vector<AABB>& boxes() const { return boxes_; }
    std::vector<AABB>& boxes() { return boxes_; }

    // Moves a vertical cylinder (radius, height) by delta from pos.
    MoveResult move(glm::vec3 pos, float radius, float height, const glm::vec3& delta, float stepHeight = 0.28f) const;

    // Vertical probe used for ground detection and spawning.
    bool groundHeight(float x, float z, float radius, float fromY, float& outY) const;
    bool overlapsAnything(const glm::vec3& pos, float radius, float height) const;

    RayHit raycast(const glm::vec3& origin, const glm::vec3& dir, float maxDistance, int ignoreBox = -1) const;

private:
    std::vector<AABB> boxes_;
};
