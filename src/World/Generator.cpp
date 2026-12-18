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

// Cuts a full-height opening in the side walls of `host` only where the
// perpendicular corridor `cross` actually passes through them.
void cutJunction(std::vector<WallRun>& walls, const CorridorRect& host, const CorridorRect& cross) {
    if (host.alongX == cross.alongX) return;
    float a, b;
    bool hostAlongX = host.alongX;
    if (hostAlongX) {
        a = std::max(cross.x0, host.x0);
        b = std::min(cross.x1, host.x1);
    } else {
        a = std::max(cross.z0, host.z0);
        b = std::min(cross.z1, host.z1);
    }
    if (b - a < 0.6f) return;
    for (WallRun& w : walls) {
        if (w.alongX != hostAlongX) continue;
        float fixedA = hostAlongX ? host.z0 : host.x0;
        float fixedB = hostAlongX ? host.z1 : host.x1;
        if (std::fabs(w.fixed - fixedA) > 0.01f && std::fabs(w.fixed - fixedB) > 0.01f) continue;
        if (w.a > a + 0.01f || w.b < b - 0.01f) continue;
        w.openings.push_back({a + 0.05f, b - 0.05f, w.height});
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

    // ---------------------------------------------------------------- grid
    // Corridors run on a coarse grid, the way an office building is laid out:
    // cells between corridor lines are filled with rooms that open onto the
    // corridor along their own wall. Segments are then removed to leave dead
    // ends, loops and junctions that do not line up.
    const float S = 14.0f;          // corridor spacing (centre to centre)
    const int N = 4;                // cells per axis
    const float halfW = kCorridorWidth * 0.5f;

    struct Seg { int ix, iz; bool alongX; bool kept; };
    std::vector<Seg> segs;
    for (int iz = 0; iz <= N; iz++)
        for (int ix = 0; ix < N; ix++) segs.push_back({ix, iz, true, true});
    for (int ix = 0; ix <= N; ix++)
        for (int iz = 0; iz < N; iz++) segs.push_back({ix, iz, false, true});

    // Remove a fraction of the segments, but never break the network: after
    // each removal the remaining corridors must still connect every cell.
    auto segRect = [&](const Seg& sg) {
        CorridorRect c;
        if (sg.alongX) {
            c.x0 = (float)sg.ix * S - halfW; c.x1 = (float)(sg.ix + 1) * S + halfW;
            c.z0 = (float)sg.iz * S - halfW; c.z1 = (float)sg.iz * S + halfW;
            c.alongX = true;
        } else {
            c.x0 = (float)sg.ix * S - halfW; c.x1 = (float)sg.ix * S + halfW;
            c.z0 = (float)sg.iz * S - halfW; c.z1 = (float)(sg.iz + 1) * S + halfW;
            c.alongX = false;
        }
        return c;
    };
    auto corridorsConnected = [&](const std::vector<Seg>& list) {
        std::vector<CorridorRect> rects;
        for (const Seg& sg : list) if (sg.kept) rects.push_back(segRect(sg));
        if (rects.empty()) return false;
        std::vector<int> comp(rects.size(), -1);
        int next = 0;
        for (size_t i = 0; i < rects.size(); i++) {
            if (comp[i] >= 0) continue;
            std::vector<int> stack{(int)i};
            comp[i] = next;
            while (!stack.empty()) {
                int a = stack.back(); stack.pop_back();
                for (size_t b = 0; b < rects.size(); b++) {
                    if (comp[b] >= 0) continue;
                    if (corridorsOverlap(rects[a], rects[b])) { comp[b] = next; stack.push_back((int)b); }
                }
            }
            next++;
        }
        return next == 1;
    };

    int removals = 0;
    const int targetRemovals = 8 + (int)(rng.unit() * 5.0f);
    for (int attempt = 0; attempt < 200 && removals < targetRemovals; attempt++) {
        size_t idx = (size_t)(rng.unit() * (float)segs.size()) % segs.size();
        if (!segs[idx].kept) continue;
        segs[idx].kept = false;
        if (!corridorsConnected(segs)) segs[idx].kept = true;   // would split the map
        else removals++;
    }
    for (const Seg& sg : segs) if (sg.kept) out.corridors.push_back(segRect(sg));

    // ---------------------------------------------------------------- rooms
    // One room per cell, opening onto whichever of its four corridors survives.
    for (int cz = 0; cz < N; cz++) {
        for (int cx = 0; cx < N; cx++) {
            if (rng.unit() < 0.08f) continue;   // an empty block: open area
            // Which side does the room open onto?
            std::vector<int> sides;   // 0 -Z, 1 +Z, 2 -X, 3 +X
            if (cz > 0 || true) sides.push_back(0);
            sides.push_back(1);
            sides.push_back(2);
            sides.push_back(3);
            std::vector<int> openSides;
            for (int sd : sides) {
                bool has = false;
                for (const Seg& sg : segs) {
                    if (!sg.kept) continue;
                    if (sg.alongX && sg.iz == ((sd == 0) ? cz : cz + 1) && sg.ix == cx) has = true;
                    if (!sg.alongX && sg.ix == ((sd == 2) ? cx : cx + 1) && sg.iz == cz) has = true;
                }
                if (has) openSides.push_back(sd);
            }
            if (openSides.empty()) continue;
            int side = openSides[(size_t)(rng.unit() * (float)openSides.size()) % openSides.size()];

            // Cell interior between the corridor edges.
            float x0 = (float)cx * S + halfW + 0.2f, x1 = (float)(cx + 1) * S - halfW - 0.2f;
            float z0 = (float)cz * S + halfW + 0.2f, z1 = (float)(cz + 1) * S - halfW - 0.2f;
            // Vary the size: shrink random sides, and open the chosen side fully
            // so the room wall lands on the corridor wall line.
            float insetX0 = (side == 2) ? -0.3f : rng.range(0.0f, 2.2f);
            float insetX1 = (side == 3) ? -0.3f : rng.range(0.0f, 2.2f);
            float insetZ0 = (side == 0) ? -0.3f : rng.range(0.0f, 2.2f);
            float insetZ1 = (side == 1) ? -0.3f : rng.range(0.0f, 2.2f);
            RoomRect r{x0 + insetX0, z0 + insetZ0, x1 - insetX1, z1 - insetZ1, kCeiling};
            if (r.x1 - r.x0 < 3.0f || r.z1 - r.z0 < 3.0f) continue;
            bool clash = false;
            for (const RoomRect& other : out.rooms) if (rectsOverlap(r, other, 0.4f)) clash = true;
            if (clash) continue;
            out.rooms.push_back(r);
        }
    }
    if (out.rooms.size() < 6) {
        if (reason) *reason = "not enough rooms";
        return false;
    }

    // Drop any room the corridor network does not actually reach, so every
    // room that survives is reachable by construction.
    for (int pass = 0; pass < 4; pass++) {
        std::vector<RoomRect> kept;
        for (const RoomRect& r : out.rooms) {
            int contacts = 0;
            for (const CorridorRect& c : out.corridors) if (corridorHitsRoom(c, r)) contacts++;
            if (contacts > 0) kept.push_back(r);
        }
        if (kept.size() == out.rooms.size()) break;
        out.rooms = kept;
    }
    if (out.rooms.size() < 5) {
        if (reason) *reason = "too few reachable rooms";
        return false;
    }

    // ---------------------------------------------------------------- walls
    // Cap any corridor end that does not meet another corridor or a room:
    // otherwise the player can see straight into the void.
    for (const CorridorRect& c : out.corridors) {
        for (int end = 0; end < 2; end++) {
            float px, pz;
            bool alongX = c.alongX;
            if (alongX) { px = (end == 0) ? c.x0 : c.x1; pz = (c.z0 + c.z1) * 0.5f; }
            else { px = (c.x0 + c.x1) * 0.5f; pz = (end == 0) ? c.z0 : c.z1; }
            bool meets = false;
            for (const CorridorRect& o : out.corridors) {
                if (&o == &c) continue;
                if (o.alongX == alongX) continue;
                if (px >= o.x0 - 0.05f && px <= o.x1 + 0.05f && pz >= o.z0 - 0.05f && pz <= o.z1 + 0.05f) {
                    meets = true;
                    break;
                }
            }
            if (!meets) {
                for (const RoomRect& r : out.rooms) {
                    if (px >= r.x0 - 0.35f && px <= r.x1 + 0.35f && pz >= r.z0 - 0.35f && pz <= r.z1 + 0.35f) {
                        meets = true;
                        break;
                    }
                }
            }
            if (meets) continue;
            if (alongX) out.walls.push_back({false, c.z0, c.z1, px, kCeiling, {}});
            else out.walls.push_back({true, c.x0, c.x1, pz, kCeiling, {}});
        }
    }

    for (const RoomRect& r : out.rooms) addRoomWalls(r, out.walls);
    for (const CorridorRect& c : out.corridors) addCorridorWalls(c, out.walls);
    for (const CorridorRect& c : out.corridors) {
        for (size_t i = 0; i < out.rooms.size(); i++) {
            if (corridorHitsRoom(c, out.rooms[i])) cutOpening(out.rooms[i], c, out.walls);
        }
    }
    // Corridor junctions: each corridor's side walls are opened only where the
    // perpendicular corridor really crosses them.
    for (size_t i = 0; i < out.corridors.size(); i++) {
        for (size_t j = 0; j < out.corridors.size(); j++) {
            if (i == j) continue;
            if (!corridorsOverlap(out.corridors[i], out.corridors[j])) continue;
            cutJunction(out.walls, out.corridors[i], out.corridors[j]);
        }
    }

    // -------------------------------------------------------------- fixtures
    for (const CorridorRect& c : out.corridors) {
        float len = c.alongX ? (c.x1 - c.x0) : (c.z1 - c.z0);
        for (float t = 2.5f; t < len - 1.5f; t += 4.0f) {
            float x = c.alongX ? c.x0 + t : (c.x0 + c.x1) * 0.5f;
            float z = c.alongX ? (c.z0 + c.z1) * 0.5f : c.z0 + t;
            out.fixtures.push_back(glm::vec3(x, kCeiling - 0.16f, z));
        }
    }
    for (const RoomRect& r : out.rooms) {
        for (float x = r.x0 + 2.0f; x < r.x1 - 1.5f; x += 4.0f)
            for (float z = r.z0 + 2.0f; z < r.z1 - 1.5f; z += 4.0f)
                out.fixtures.push_back(glm::vec3(x, kCeiling - 0.16f, z));
    }

    // ------------------------------------------------------------ nav graph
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
                for (const RoomRect& rr : out.rooms) {
                    bool inA = a.x >= rr.x0 - 0.1f && a.x <= rr.x1 + 0.1f && a.z >= rr.z0 - 0.1f && a.z <= rr.z1 + 0.1f;
                    bool inB = b.x >= rr.x0 - 0.1f && b.x <= rr.x1 + 0.1f && b.z >= rr.z0 - 0.1f && b.z <= rr.z1 + 0.1f;
                    if (inA && inB) { linked = true; break; }
                }
            }
            if (linked && glm::distance(a, b) < 16.0f) {
                out.nav[i].links.push_back((int)j);
                out.nav[j].links.push_back((int)i);
            }
        }
    }

    // ---------------------------------------------- spawn, exit, bounds
    if (!out.roomsConnected()) {
        int reach = out.reachableRoomCount();
        LOG_WARN("connectivity: %d/%zu rooms reachable, %zu corridors", reach, out.rooms.size(),
                 out.corridors.size());
        for (size_t i = 0; i < out.rooms.size() && i < 4; i++) {
            int touching = 0;
            for (const CorridorRect& c : out.corridors) if (corridorHitsRoom(c, out.rooms[i])) touching++;
            LOG_WARN("  room %zu (%.1f,%.1f)-(%.1f,%.1f) touches %d corridors", i, out.rooms[i].x0,
                     out.rooms[i].z0, out.rooms[i].x1, out.rooms[i].z1, touching);
        }
        if (reason) *reason = "layout is not fully connected";
        return false;
    }
    int spawnRoom = 0;
    float bestEdge = 1e9f;
    for (size_t i = 0; i < out.rooms.size(); i++) {
        float edge = std::max(std::fabs(rectCenterX(out.rooms[i])), std::fabs(rectCenterZ(out.rooms[i])));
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
    // Face the spawn towards the longest wall it does not touch, so the first
    // view is across the room rather than into a wall two metres away.
    out.spawnYaw = 0.0f;
    {
        glm::vec2 size(sr.x1 - sr.x0, sr.z1 - sr.z0);
        if (size.x >= size.y) out.spawnYaw = (rng.unit() < 0.5f) ? 0.0f : 3.14159265f;
        else out.spawnYaw = (rng.unit() < 0.5f) ? 1.5707963f : -1.5707963f;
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
