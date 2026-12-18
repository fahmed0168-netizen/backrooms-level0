#include "Generator.h"
#include "../Core/Log.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <queue>
#include <set>

namespace {

constexpr float kCorridorWidth = 3.2f;
constexpr float kWallThickness = 0.2f;
constexpr float kDoorWidth = 1.6f;
constexpr float kCeiling = 3.2f;

struct Rng {
    uint32_t s;
    explicit Rng(uint32_t seed) : s(seed ? seed : 0x9e3779b9u) {}
    uint32_t next() {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        return s;
    }
    float unit() { return (float)(next() & 0xffffff) / (float)0xffffff; }
    float range(float a, float b) { return a + (b - a) * unit(); }
    int rangeI(int a, int b) { return a + (int)(unit() * (float)(b - a + 1)); }
};

inline bool rectsOverlap(const RoomRect& a, const RoomRect& b, float pad) {
    return !(a.x1 + pad <= b.x0 || b.x1 + pad <= a.x0 || a.z1 + pad <= b.z0 || b.z1 + pad <= a.z0);
}

inline bool corridorHitsRoom(const CorridorRect& c, const RoomRect& r) {
    return !(c.x1 <= r.x0 || r.x1 <= c.x0 || c.z1 <= r.z0 || r.z1 <= c.z0);
}

inline bool corridorsOverlap(const CorridorRect& a, const CorridorRect& b) {
    return !(a.x1 <= b.x0 || b.x1 <= a.x0 || a.z1 <= b.z0 || b.z1 <= a.z0);
}

inline float rectCenterX(const RoomRect& r) { return (r.x0 + r.x1) * 0.5f; }
inline float rectCenterZ(const RoomRect& r) { return (r.z0 + r.z1) * 0.5f; }

// Adds an opening to the wall of `room` that faces the given corridor.
void cutOpening(RoomRect room, CorridorRect corridor, std::vector<WallRun>& walls) {
    // Which side of the room does the corridor touch?
    for (size_t i = 0; i < walls.size(); i++) {
        WallRun& w = walls[i];
        bool sameAxis = (w.alongX && corridor.alongX);
        bool touches = false;
        if (w.alongX) {
            // Wall along X at z = w.fixed: the corridor must meet it end-on.
            bool onWall = std::fabs(corridor.z0 - w.fixed) < 0.01f || std::fabs(corridor.z1 - w.fixed) < 0.01f ||
                          (corridor.z0 <= w.fixed && corridor.z1 >= w.fixed);
            if (!onWall) continue;
            float cx0 = std::max(corridor.x0, w.a);
            float cx1 = std::min(corridor.x1, w.b);
            if (cx1 - cx0 > 0.3f) {
                float mid = (cx0 + cx1) * 0.5f;
                float half = std::min(kDoorWidth, cx1 - cx0) * 0.5f;
                float top = (cx1 - cx0 >= 2.8f) ? w.height : 2.2f;
                w.openings.push_back({mid - half, mid + half, top});
                touches = true;
            }
        } else {
            bool onWall = std::fabs(corridor.x0 - w.fixed) < 0.01f || std::fabs(corridor.x1 - w.fixed) < 0.01f ||
                          (corridor.x0 <= w.fixed && corridor.x1 >= w.fixed);
            if (!onWall) continue;
            float cz0 = std::max(corridor.z0, w.a);
            float cz1 = std::min(corridor.z1, w.b);
            if (cz1 - cz0 > 0.3f) {
                float mid = (cz0 + cz1) * 0.5f;
                float half = std::min(kDoorWidth, cz1 - cz0) * 0.5f;
                float top = (cz1 - cz0 >= 2.8f) ? w.height : 2.2f;
                w.openings.push_back({mid - half, mid + half, top});
                touches = true;
            }
        }
        (void)sameAxis;
        if (touches) return;
    }
}

// Builds the four wall runs of a room.
void addRoomWalls(const RoomRect& r, std::vector<WallRun>& walls) {
    walls.push_back({true, r.x0, r.x1, r.z0, r.height, {}});
    walls.push_back({true, r.x0, r.x1, r.z1, r.height, {}});
    walls.push_back({false, r.z0, r.z1, r.x0, r.height, {}});
    walls.push_back({false, r.z0, r.z1, r.x1, r.height, {}});
}

// Corridor walls: both long sides, split at the ends so rooms stay open.
void addCorridorWalls(const CorridorRect& c, std::vector<WallRun>& walls) {
    if (c.alongX) {
        walls.push_back({true, c.x0, c.x1, c.z0, kCeiling, {}});
        walls.push_back({true, c.x0, c.x1, c.z1, kCeiling, {}});
    } else {
        walls.push_back({false, c.z0, c.z1, c.x0, kCeiling, {}});
        walls.push_back({false, c.z0, c.z1, c.x1, kCeiling, {}});
    }
}

bool corridorFree(const CorridorRect& c, const std::vector<RoomRect>& rooms, size_t ignoreA, size_t ignoreB,
                  const std::vector<CorridorRect>& existing) {
    for (size_t i = 0; i < rooms.size(); i++) {
        if (i == ignoreA || i == ignoreB) continue;
        if (corridorHitsRoom(c, rooms[i])) return false;
    }
    // Corridors may cross each other: that is what produces the unexpected
    // intersections and loops Level 0 is supposed to have.
    (void)existing;
    return true;
}

} // namespace

bool Layout::roomsConnected() const { return reachableRoomCount() == (int)rooms.size(); }

int Layout::reachableRoomCount() const {
    if (rooms.empty()) return 0;
    // Graph nodes: rooms [0, R) then corridor segments [R, R + C).
    const int R = (int)rooms.size();
    const int C = (int)corridors.size();
    std::vector<std::vector<int>> links(R + C);
    for (int i = 0; i < R; i++) {
        for (int j = 0; j < C; j++) {
            if (corridorHitsRoom(corridors[j], rooms[i])) {
                links[i].push_back(R + j);
                links[R + j].push_back(i);
            }
        }
    }
    for (int i = 0; i < C; i++) {
        for (int j = i + 1; j < C; j++) {
            if (corridorsOverlap(corridors[i], corridors[j])) {
                links[R + i].push_back(R + j);
                links[R + j].push_back(R + i);
            }
        }
    }
    std::vector<bool> seen(R + C, false);
    std::queue<int> q;
    q.push(0);
    seen[0] = true;
    int count = 0;
    while (!q.empty()) {
        int n = q.front(); q.pop();
        if (n < R) count++;
        for (int m : links[n]) if (!seen[m]) { seen[m] = true; q.push(m); }
    }
    return count;
}

bool generateLayout(int seed, Layout& out, std::string* reason) {
    Rng rng((uint32_t)seed * 2654435761u + 12345u);
    out = Layout{};
    out.seed = seed;

    // ------------------------------------------------------------ rooms
    const int targetRooms = rng.rangeI(8, 11);
    int attempts = 0;
    while ((int)out.rooms.size() < targetRooms && attempts < 400) {
        attempts++;
        float w = rng.range(4.0f, 9.0f);
        float h = rng.range(4.0f, 8.0f);
        float x = rng.range(-44.0f, 44.0f - w);
        float z = rng.range(-44.0f, 44.0f - h);
        RoomRect r{x, z, x + w, z + h, kCeiling};
        bool clash = false;
        for (const RoomRect& other : out.rooms) {
            if (rectsOverlap(r, other, 9.0f)) { clash = true; break; }
        }
        if (clash) continue;
        out.rooms.push_back(r);
    }
    if (out.rooms.size() < 6) {
        if (reason) *reason = "could not place enough rooms";
        return false;
    }

    // ------------------------------------------------------- corridors
    // Spanning tree over room centres (Prim), plus a few extra loops.
    size_t n = out.rooms.size();
    std::vector<bool> inTree(n, false);
    inTree[0] = true;
    struct Edge { int a, b; };
    std::vector<Edge> edges;
    for (size_t added = 1; added < n; added++) {
        float best = 1e9f;
        int ba = -1, bb = -1;
        for (size_t i = 0; i < n; i++) {
            if (!inTree[i]) continue;
            for (size_t j = 0; j < n; j++) {
                if (inTree[j]) continue;
                float dx = rectCenterX(out.rooms[i]) - rectCenterX(out.rooms[j]);
                float dz = rectCenterZ(out.rooms[i]) - rectCenterZ(out.rooms[j]);
                float d = dx * dx + dz * dz;
                if (d < best) { best = d; ba = (int)i; bb = (int)j; }
            }
        }
        if (ba < 0) break;
        inTree[bb] = true;
        edges.push_back({ba, bb});
    }
    // Loops: connect a couple of extra pairs so the map is not a pure tree.
    int extra = rng.rangeI(1, 3);
    for (int k = 0; k < extra; k++) {
        int a = rng.rangeI(0, (int)n - 1);
        int b = rng.rangeI(0, (int)n - 1);
        if (a == b) continue;
        edges.push_back({a, b});
    }

    // Corridors start inside each room on the side facing the other room, so
    // they never have to cross a third room to get out.
    auto edgePoint = [](const RoomRect& r, float towardX, float towardZ) {
        float cx = rectCenterX(r), cz = rectCenterZ(r);
        float minx = r.x0 + 1.2f, maxx = r.x1 - 1.2f;
        float minz = r.z0 + 1.2f, maxz = r.z1 - 1.2f;
        if (maxx < minx) { minx = r.x0 + 0.2f; maxx = r.x1 - 0.2f; }
        if (maxz < minz) { minz = r.z0 + 0.2f; maxz = r.z1 - 0.2f; }
        float px = cx, pz = cz;
        if (towardX > cx + 0.01f) px = maxx; else if (towardX < cx - 0.01f) px = minx;
        if (towardZ > cz + 0.01f) pz = maxz; else if (towardZ < cz - 0.01f) pz = minz;
        return glm::vec2(px, pz);
    };

    for (const Edge& e : edges) {
        const RoomRect& A = out.rooms[e.a];
        const RoomRect& B = out.rooms[e.b];
        glm::vec2 pa = edgePoint(A, rectCenterX(B), rectCenterZ(B));
        glm::vec2 pb = edgePoint(B, rectCenterX(A), rectCenterZ(A));
        float ax = pa.x, az = pa.y;
        float bx = pb.x, bz = pb.y;

        // Two L options; try both, keep the first that fits.
        for (int variant = 0; variant < 2; variant++) {
            std::vector<CorridorRect> made;
            if (variant == 0) {
                // horizontal first, then vertical
                float zc = az;
                made.push_back({std::min(ax, bx) - kCorridorWidth * 0.5f, zc - kCorridorWidth * 0.5f,
                                std::max(ax, bx) + kCorridorWidth * 0.5f, zc + kCorridorWidth * 0.5f, true});
                float xc = bx;
                made.push_back({xc - kCorridorWidth * 0.5f, std::min(az, bz) - kCorridorWidth * 0.5f,
                                xc + kCorridorWidth * 0.5f, std::max(az, bz) + kCorridorWidth * 0.5f, false});
            } else {
                float xc = ax;
                made.push_back({xc - kCorridorWidth * 0.5f, std::min(az, bz) - kCorridorWidth * 0.5f,
                                xc + kCorridorWidth * 0.5f, std::max(az, bz) + kCorridorWidth * 0.5f, false});
                float zc = bz;
                made.push_back({std::min(ax, bx) - kCorridorWidth * 0.5f, zc - kCorridorWidth * 0.5f,
                                std::max(ax, bx) + kCorridorWidth * 0.5f, zc + kCorridorWidth * 0.5f, true});
            }

            bool ok = true;
            std::vector<CorridorRect> accepted;
            for (const CorridorRect& c : made) {
                // The two segments of one L share a corner, so only check
                // against corridors that belong to other connections.
                if (!corridorFree(c, out.rooms, (size_t)e.a, (size_t)e.b, out.corridors)) {
                    ok = false;
                    break;
                }
                accepted.push_back(c);
            }
            if (!ok) continue;
            for (const CorridorRect& c : accepted) out.corridors.push_back(c);
            break;
        }
    }

    // ------------------------------------------------------------ walls
    for (const RoomRect& r : out.rooms) addRoomWalls(r, out.walls);
    for (const CorridorRect& c : out.corridors) addCorridorWalls(c, out.walls);
    for (const CorridorRect& c : out.corridors) {
        for (size_t i = 0; i < out.rooms.size(); i++) {
            if (corridorHitsRoom(c, out.rooms[i])) {
                // Rebuild this room's wall list with the opening cut in.
                cutOpening(out.rooms[i], c, out.walls);
            }
        }
    }

    // -------------------------------------------------------- fixtures
    for (const RoomRect& r : out.rooms) {
        for (float x = r.x0 + 2.0f; x < r.x1 - 1.0f; x += 4.0f)
            for (float z = r.z0 + 2.0f; z < r.z1 - 1.0f; z += 4.0f)
                out.fixtures.push_back(glm::vec3(x, kCeiling - 0.16f, z));
    }
    for (const CorridorRect& c : out.corridors) {
        float len = c.alongX ? (c.x1 - c.x0) : (c.z1 - c.z0);
        for (float t = 2.0f; t < len - 1.0f; t += 4.0f) {
            float x = c.alongX ? c.x0 + t : (c.x0 + c.x1) * 0.5f;
            float z = c.alongX ? (c.z0 + c.z1) * 0.5f : c.z0 + t;
            out.fixtures.push_back(glm::vec3(x, kCeiling - 0.16f, z));
        }
    }

    // ------------------------------------------------------- navigation
    // Nodes at room centres plus one per corridor, linked when they touch.
    for (const RoomRect& r : out.rooms) {
        NavNode node;
        node.pos = glm::vec3(rectCenterX(r), 0.0f, rectCenterZ(r));
        out.nav.push_back(node);
    }
    for (const CorridorRect& c : out.corridors) {
        NavNode node;
        node.pos = glm::vec3((c.x0 + c.x1) * 0.5f, 0.0f, (c.z0 + c.z1) * 0.5f);
        out.nav.push_back(node);
    }
    for (size_t i = 0; i < out.nav.size(); i++) {
        for (size_t j = i + 1; j < out.nav.size(); j++) {
            glm::vec3 a = out.nav[i].pos, b = out.nav[j].pos;
            bool linked = false;
            for (const CorridorRect& c : out.corridors) {
                bool inA = a.x >= c.x0 - 0.1f && a.x <= c.x1 + 0.1f && a.z >= c.z0 - 0.1f && a.z <= c.z1 + 0.1f;
                bool inB = b.x >= c.x0 - 0.1f && b.x <= c.x1 + 0.1f && b.z >= c.z0 - 0.1f && b.z <= c.z1 + 0.1f;
                if (inA && inB) { linked = true; break; }
            }
            if (!linked) {
                for (size_t r = 0; r < out.rooms.size(); r++) {
                    const RoomRect& rr = out.rooms[r];
                    bool inA = a.x >= rr.x0 - 0.1f && a.x <= rr.x1 + 0.1f && a.z >= rr.z0 - 0.1f && a.z <= rr.z1 + 0.1f;
                    bool inB = b.x >= rr.x0 - 0.1f && b.x <= rr.x1 + 0.1f && b.z >= rr.z0 - 0.1f && b.z <= rr.z1 + 0.1f;
                    if (inA && inB) { linked = true; break; }
                }
            }
            if (linked && glm::distance(a, b) < 14.0f) {
                out.nav[i].links.push_back((int)j);
                out.nav[j].links.push_back((int)i);
            }
        }
    }

    // ---------------------------------------------- spawn, exit, bounds
    if (!out.roomsConnected()) {
        if (reason) *reason = "layout is not fully connected";
        return false;
    }
    // Spawn in the room nearest the map edge, exit in the room farthest from it.
    int spawnRoom = 0;
    float bestEdge = 1e9f;
    for (size_t i = 0; i < out.rooms.size(); i++) {
        float cx = std::fabs(rectCenterX(out.rooms[i]));
        float cz = std::fabs(rectCenterZ(out.rooms[i]));
        float edge = std::max(cx, cz);
        if (edge < bestEdge) { bestEdge = edge; spawnRoom = (int)i; }
    }
    int exitRoom = spawnRoom;
    float bestDist = -1.0f;
    for (size_t i = 0; i < out.rooms.size(); i++) {
        float dx = rectCenterX(out.rooms[i]) - rectCenterX(out.rooms[spawnRoom]);
        float dz = rectCenterZ(out.rooms[i]) - rectCenterZ(out.rooms[spawnRoom]);
        float d = dx * dx + dz * dz;
        if (d > bestDist) { bestDist = d; exitRoom = (int)i; }
    }
    out.spawnRoom = spawnRoom;
    out.exitRoom = exitRoom;
    const RoomRect& sr = out.rooms[spawnRoom];
    out.spawn = glm::vec3((sr.x0 + sr.x1) * 0.5f, 0.0f, (sr.z0 + sr.z1) * 0.5f);
    const RoomRect& er = out.rooms[exitRoom];
    out.exitPos = glm::vec3((er.x0 + er.x1) * 0.5f, 0.0f, (er.z0 + er.z1) * 0.5f);
    // Face the spawn towards the room's nearest corridor mouth.
    out.spawnYaw = 0.0f;
    for (const CorridorRect& c : out.corridors) {
        if (corridorHitsRoom(c, sr)) {
            glm::vec3 target((c.x0 + c.x1) * 0.5f, 0.0f, (c.z0 + c.z1) * 0.5f);
            glm::vec3 d = target - out.spawn;
            out.spawnYaw = std::atan2(d.z, d.x);
            break;
        }
    }

    out.boundsMin = glm::vec2(1e9f);
    out.boundsMax = glm::vec2(-1e9f);
    for (const RoomRect& r : out.rooms) {
        out.boundsMin.x = std::min(out.boundsMin.x, r.x0);
        out.boundsMin.y = std::min(out.boundsMin.y, r.z0);
        out.boundsMax.x = std::max(out.boundsMax.x, r.x1);
        out.boundsMax.y = std::max(out.boundsMax.y, r.z1);
    }
    for (const CorridorRect& c : out.corridors) {
        out.boundsMin.x = std::min(out.boundsMin.x, c.x0);
        out.boundsMin.y = std::min(out.boundsMin.y, c.z0);
        out.boundsMax.x = std::max(out.boundsMax.x, c.x1);
        out.boundsMax.y = std::max(out.boundsMax.y, c.z1);
    }
    return true;
}

std::string layoutSummary(const Layout& layout) {
    char buf[256];
    std::snprintf(buf, sizeof(buf), "seed %d: %zu rooms, %zu corridors, %zu wall runs, %zu fixtures, %zu nav nodes",
                  layout.seed, layout.rooms.size(), layout.corridors.size(), layout.walls.size(),
                  layout.fixtures.size(), layout.nav.size());
    return std::string(buf);
}
