#include "Collision.h"
#include <algorithm>
#include <cmath>

namespace {
inline AABB playerBox(const glm::vec3& pos, float radius, float height) {
    AABB b;
    b.min = glm::vec3(pos.x - radius, pos.y, pos.z - radius);
    b.max = glm::vec3(pos.x + radius, pos.y + height, pos.z + radius);
    return b;
}
} // namespace

MoveResult CollisionWorld::move(glm::vec3 pos, float radius, float height, const glm::vec3& delta,
                                float stepHeight) const {
    MoveResult res;
    res.position = pos;

    // Horizontal passes use a vertically inset box so a floor slab the feet
    // rest on (or a ceiling exactly at head height) never counts as a wall.
    const float kFeetInset = 0.03f;
    if (delta.x != 0.0f) {
        res.position.x += delta.x;
        AABB pb = playerBox(res.position, radius, height);
        pb.min.y += kFeetInset;
        pb.max.y -= kFeetInset;
        for (const AABB& b : boxes_) {
            if (!pb.overlaps(b)) continue;
            float target = (delta.x > 0) ? b.min.x - radius - 0.0005f : b.max.x + radius + 0.0005f;
            // Resolve shallow overlaps only; a deep one means we are inside a
            // slab, and snapping to its far edge would teleport the player.
            if (std::fabs(target - res.position.x) > 0.75f) continue;
            res.position.x = target;
            res.hitWall = true;
            pb = playerBox(res.position, radius, height);
            pb.min.y += kFeetInset;
            pb.max.y -= kFeetInset;
        }
    }

    if (delta.z != 0.0f) {
        res.position.z += delta.z;
        AABB pb = playerBox(res.position, radius, height);
        pb.min.y += kFeetInset;
        pb.max.y -= kFeetInset;
        for (const AABB& b : boxes_) {
            if (!pb.overlaps(b)) continue;
            float target = (delta.z > 0) ? b.min.z - radius - 0.0005f : b.max.z + radius + 0.0005f;
            if (std::fabs(target - res.position.z) > 0.75f) continue;
            res.position.z = target;
            res.hitWall = true;
            pb = playerBox(res.position, radius, height);
            pb.min.y += kFeetInset;
            pb.max.y -= kFeetInset;
        }
    }

    if (delta.y != 0.0f) {
        res.position.y += delta.y;
        AABB pb = playerBox(res.position, radius, height);
        for (const AABB& b : boxes_) {
            if (!pb.overlaps(b)) continue;
            if (delta.y <= 0) {
                res.position.y = b.max.y;
                res.grounded = true;
            } else {
                res.position.y = b.min.y - height - 0.0005f;
                res.hitCeiling = true;
            }
            pb = playerBox(res.position, radius, height);
        }
    }

    if (res.hitWall && stepHeight > 0.0f) {
        glm::vec3 lifted = pos;
        lifted.y += stepHeight;
        if (!overlapsAnything(lifted, radius * 0.98f, height * 0.98f)) {
            glm::vec3 candidate = lifted;
            candidate.x += delta.x;
            candidate.z += delta.z;
            if (!overlapsAnything(candidate, radius * 0.98f, height * 0.98f)) {
                float gy = 0.0f;
                if (groundHeight(candidate.x, candidate.z, radius * 0.98f, candidate.y + 0.01f, gy) &&
                    gy >= pos.y - 0.01f && gy <= pos.y + stepHeight + 0.01f) {
                    res.position.x = candidate.x;
                    res.position.z = candidate.z;
                    res.position.y = gy;
                    res.steppedUp = gy - pos.y;
                    res.hitWall = false;
                }
            }
        }
    }

    if (!res.grounded) {
        AABB pb = playerBox(res.position, radius * 0.95f, height);
        pb.min.y -= 0.04f;
        for (const AABB& b : boxes_) {
            if (pb.overlaps(b) && b.max.y <= res.position.y + 0.06f && b.max.y >= res.position.y - 0.06f) {
                res.grounded = true;
                res.position.y = b.max.y;
                break;
            }
        }
    }
    return res;
}

bool CollisionWorld::groundHeight(float x, float z, float radius, float fromY, float& outY) const {
    bool found = false;
    float best = -1e9f;
    for (const AABB& b : boxes_) {
        if (x + radius < b.min.x || x - radius > b.max.x) continue;
        if (z + radius < b.min.z || z - radius > b.max.z) continue;
        if (b.max.y > fromY + 0.001f) continue;
        if (b.max.y > best) { best = b.max.y; found = true; }
    }
    if (found) outY = best;
    return found;
}

bool CollisionWorld::overlapsAnything(const glm::vec3& pos, float radius, float height) const {
    AABB pb = playerBox(pos, radius, height);
    for (const AABB& b : boxes_) if (pb.overlaps(b)) return true;
    return false;
}

RayHit CollisionWorld::raycast(const glm::vec3& origin, const glm::vec3& dir, float maxDistance, int ignoreBox) const {
    RayHit best;
    best.distance = maxDistance;
    for (size_t i = 0; i < boxes_.size(); i++) {
        if ((int)i == ignoreBox) continue;
        const AABB& b = boxes_[i];
        float tmin = 0.0f, tmax = maxDistance;
        glm::vec3 n(0.0f);
        bool ok = true;
        for (int a = 0; a < 3; a++) {
            float d = dir[a];
            float o = origin[a];
            if (std::fabs(d) < 1e-7f) {
                if (o < b.min[a] || o > b.max[a]) { ok = false; break; }
            } else {
                float t1 = (b.min[a] - o) / d;
                float t2 = (b.max[a] - o) / d;
                float sign = -1.0f;
                if (t1 > t2) { std::swap(t1, t2); sign = 1.0f; }
                if (t1 > tmin) {
                    tmin = t1;
                    n = glm::vec3(0.0f);
                    n[a] = sign;
                }
                if (t2 < tmax) tmax = t2;
                if (tmin > tmax) { ok = false; break; }
            }
        }
        if (!ok || tmin <= 0.0f || tmin >= best.distance) continue;
        best.hit = true;
        best.distance = tmin;
        best.point = origin + dir * tmin;
        best.normal = n;
        best.boxIndex = (int)i;
    }
    return best;
}
