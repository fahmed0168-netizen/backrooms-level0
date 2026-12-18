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
constexpr float kCeiling = 2.72f;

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
// Opens a doorway where a room meets a corridor. Every wall run lying on the
// shared line gets the same hole, so the doorway goes through both walls even
// when the room wall and the corridor wall sit a few centimetres apart.
void cutOpening(RoomRect room, CorridorRect corridor, std::vector<WallRun>& walls) {
    struct Side { bool alongX; float fixed; float a, b; };
    Side sides[4] = {
        {true,  room.z0, room.x0, room.x1},   // north
        {true,  room.z1, room.x0, room.x1},   // south
        {false, room.x0, room.z0, room.z1},   // west
        {false, room.x1, room.z0, room.z1},   // east
    };
    for (const Side& sd : sides) {
        float oa, ob;
        if (sd.alongX) {
            if (corridor.z0 > sd.fixed + 0.3f || corridor.z1 < sd.fixed - 0.3f) continue;
            oa = std::max(corridor.x0, sd.a);
            ob = std::min(corridor.x1, sd.b);
        } else {
            if (corridor.x0 > sd.fixed + 0.3f || corridor.x1 < sd.fixed - 0.3f) continue;
            oa = std::max(corridor.z0, sd.a);
            ob = std::min(corridor.z1, sd.b);
        }
        if (ob - oa < 0.8f) continue;
        float mid = (oa + ob) * 0.5f;
        float half = std::min(kDoorWidth, ob - oa) * 0.5f;
        float da = mid - half, db = mid + half;
        for (WallRun& w : walls) {
            if (w.alongX != sd.alongX) continue;
            if (std::fabs(w.fixed - sd.fixed) > 0.3f) continue;
            if (w.a > da + 0.01f || w.b < db - 0.01f) continue;
            float top = (ob - oa >= 2.8f) ? w.height : 2.2f;
            w.openings.push_back({da, db, top});
        }
    }
}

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
    // A corridor that merely ends flush against the host's wall does not pass
    // through it: only cut where the crossing corridor really goes beyond.
    bool crossesLow, crossesHigh;
    if (hostAlongX) {
        crossesLow = cross.z0 < host.z0 - 0.05f;
        crossesHigh = cross.z1 > host.z1 + 0.05f;
    } else {
        crossesLow = cross.x0 < host.x0 - 0.05f;
        crossesHigh = cross.x1 > host.x1 + 0.05f;
    }
    for (WallRun& w : walls) {
        if (w.alongX != hostAlongX) continue;
        float fixedA = hostAlongX ? host.z0 : host.x0;
        float fixedB = hostAlongX ? host.z1 : host.x1;
        bool atLow = std::fabs(w.fixed - fixedA) <= 0.01f;
        bool atHigh = std::fabs(w.fixed - fixedB) <= 0.01f;
        if (!atLow && !atHigh) continue;
        if (atLow && !crossesLow) continue;
        if (atHigh && !crossesHigh) continue;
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

int Layout::surfaceAt(float x, float z) const {
    for (const RoomRect& r : rooms) {
        if (r.concrete && x >= r.x0 && x <= r.x1 && z >= r.z0 && z <= r.z1) return 1;
    }
    return 0;
}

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


// ---------------------------------------------------------------- audit
// Walks the layout the way a player would: a 0.25 m grid, blocked wherever a
// wall run crosses it (openings below head height are passable). This catches
// the failure that matters most - a room nobody can leave - because it tests
// the geometry that is actually built, not the intent behind it.
bool auditLayout(const Layout& L, std::string* why) {
    const float step = 0.25f;
    const float halfT = 0.1f;      // kWallThickness * 0.5
    const float eye = 1.0f;        // anything opening lower than this is crawl space

    auto wallAt = [&](float x, float z) {
        for (const WallRun& w : L.walls) {
            if (w.alongX) {
                if (std::fabs(z - w.fixed) > halfT + 0.02f) continue;
                if (x < w.a - 0.02f || x > w.b + 0.02f) continue;
                bool open = false;
                for (const Opening& o : w.openings)
                    if (o.top >= eye && x > o.a + 0.02f && x < o.b - 0.02f) open = true;
                if (!open) return true;
            } else {
                if (std::fabs(x - w.fixed) > halfT + 0.02f) continue;
                if (z < w.a - 0.02f || z > w.b + 0.02f) continue;
                bool open = false;
                for (const Opening& o : w.openings)
                    if (o.top >= eye && z > o.a + 0.02f && z < o.b - 0.02f) open = true;
                if (!open) return true;
            }
        }
        return false;
    };

    float bx0 = L.boundsMin.x - 2.0f, bz0 = L.boundsMin.y - 2.0f;
    float bx1 = L.boundsMax.x + 2.0f, bz1 = L.boundsMax.y + 2.0f;
    int nx = (int)((bx1 - bx0) / step) + 1;
    int nz = (int)((bz1 - bz0) / step) + 1;
    if (nx <= 0 || nz <= 0 || nx > 2000 || nz > 2000) {
        if (why) *why = "layout bounds out of range";
        return false;
    }
    std::vector<char> blocked((size_t)nx * nz, 0);
    for (int iz = 0; iz < nz; iz++) {
        for (int ix = 0; ix < nx; ix++) {
            float x = bx0 + (float)ix * step, z = bz0 + (float)iz * step;
            blocked[(size_t)iz * nx + ix] = wallAt(x, z) ? 1 : 0;
        }
    }
    auto cellOf = [&](float x, float z) {
        int ix = (int)((x - bx0) / step), iz = (int)((z - bz0) / step);
        if (ix < 0) ix = 0; if (ix >= nx) ix = nx - 1;
        if (iz < 0) iz = 0; if (iz >= nz) iz = nz - 1;
        return iz * nx + ix;
    };
    std::vector<char> seen((size_t)nx * nz, 0);
    std::vector<int> stack;
    int startCell = cellOf(L.spawn.x, L.spawn.z);
    if (blocked[(size_t)startCell]) {
        if (why) *why = "spawn point is inside a wall";
        return false;
    }
    stack.push_back(startCell);
    seen[(size_t)startCell] = 1;
    while (!stack.empty()) {
        int c = stack.back(); stack.pop_back();
        int ix = c % nx, iz = c / nx;
        const int dx[4] = {1, -1, 0, 0}, dz[4] = {0, 0, 1, -1};
        for (int k = 0; k < 4; k++) {
            int jx = ix + dx[k], jz = iz + dz[k];
            if (jx < 0 || jx >= nx || jz < 0 || jz >= nz) continue;
            int j = jz * nx + jx;
            if (seen[(size_t)j] || blocked[(size_t)j]) continue;
            seen[(size_t)j] = 1;
            stack.push_back(j);
        }
    }
    for (size_t i = 0; i < L.rooms.size(); i++) {
        const RoomRect& r = L.rooms[i];
        float cx = (r.x0 + r.x1) * 0.5f, cz = (r.z0 + r.z1) * 0.5f;
        if (!seen[(size_t)cellOf(cx, cz)]) {
            if (why) {
                char buf[160];
                std::snprintf(buf, sizeof(buf), "room %zu at (%.1f,%.1f) cannot be reached from spawn", i, cx, cz);
                *why = buf;
            }
            return false;
        }
    }
    // The spawn must also reach the corridor network itself, otherwise a room
    // can be sealed shut while every room-to-room check still passes.
    if (L.corridors.empty()) {
        if (why) *why = "layout has no corridors";
        return false;
    }
    for (size_t i = 0; i < L.corridors.size(); i++) {
        const CorridorRect& c = L.corridors[i];
        float cx = (c.x0 + c.x1) * 0.5f, cz = (c.z0 + c.z1) * 0.5f;
        if (!seen[(size_t)cellOf(cx, cz)]) {
            if (why) {
                char buf[160];
                std::snprintf(buf, sizeof(buf), "corridor %zu at (%.1f,%.1f) cannot be reached from spawn", i, cx, cz);
                *why = buf;
            }
            return false;
        }
    }
    if (!seen[(size_t)cellOf(L.exitPos.x, L.exitPos.z)]) {
        if (why) *why = "exit room cannot be reached from spawn";
        return false;
    }
    // No corridor end may open into the void.
    for (const CorridorRect& c : L.corridors) {
        float zc = (c.z0 + c.z1) * 0.5f, xc = (c.x0 + c.x1) * 0.5f;
        struct Probe { float x, z; };
        Probe probes[4];
        if (c.alongX) {
            probes[0] = {c.x0 - 0.1f, zc};
            probes[1] = {c.x1 + 0.1f, zc};
            probes[2] = {c.x0 - 0.1f, zc};
            probes[3] = {c.x1 + 0.1f, zc};
        } else {
            probes[0] = {xc, c.z0 - 0.1f};
            probes[1] = {xc, c.z1 + 0.1f};
            probes[2] = {xc, c.z0 - 0.1f};
            probes[3] = {xc, c.z1 + 0.1f};
        }
        for (int k = 0; k < 2; k++) {
            float px = probes[k].x, pz = probes[k].z;
            if (wallAt(px, pz)) continue;
            bool insideOther = false;
            for (const CorridorRect& o : L.corridors) {
                if (px >= o.x0 && px <= o.x1 && pz >= o.z0 && pz <= o.z1) { insideOther = true; break; }
            }
            for (const RoomRect& r : L.rooms) {
                if (insideOther) break;
                if (px >= r.x0 && px <= r.x1 && pz >= r.z0 && pz <= r.z1) insideOther = true;
            }
            if (!insideOther) {
                if (why) {
                    char buf[512];
                    int n = std::snprintf(buf, sizeof(buf), "corridor end at (%.1f,%.1f) opens into the void; near walls:", px, pz);
                    for (const WallRun& w : L.walls) {
                        if (std::fabs(w.fixed - px) < 0.6f && w.alongX == false && n < 460)
                            n += std::snprintf(buf + n, sizeof(buf) - n, " [z %.1f..%.1f @x%.2f]", w.a, w.b, w.fixed);
                        if (std::fabs(w.fixed - pz) < 0.6f && w.alongX == true && n < 460)
                            n += std::snprintf(buf + n, sizeof(buf) - n, " [x %.1f..%.1f @z%.2f]", w.a, w.b, w.fixed);
                    }
                    *why = buf;
                }
                return false;
            }
        }
    }
    return true;
}

static bool generateLayoutOnce(int seed, Layout& out, std::string* reason) {
    Rng rng((uint32_t)seed * 2654435761u + 12345u);
    out = Layout{};
    out.seed = seed;

    // ---------------------------------------------------------------- grid
    // Corridors run on a coarse grid, the way an office building is laid out:
    // cells between corridor lines are filled with rooms that open onto the
    // corridor along their own wall. Segments are then removed to leave dead
    // ends, loops and junctions that do not line up.
    const float S = 14.0f;          // corridor spacing (centre to centre)
    const int N = 5;                // cells per axis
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
    // Blocks are mostly single cells; a few merge two cells into one large
    // open area, which also removes the corridor segment between them.
    struct Block { int cx0, cz0, cx1, cz1; };
    std::vector<Block> blocks;
    std::vector<bool> used((size_t)(N * N), false);
    for (int cz = 0; cz < N; cz++) {
        for (int cx = 0; cx < N; cx++) {
            if (used[(size_t)(cz * N + cx)]) continue;
            Block b{cx, cz, cx, cz};
            if (rng.unit() < 0.22f) {
                bool right = (cx + 1 < N) && !used[(size_t)(cz * N + cx + 1)];
                bool down = (cz + 1 < N) && !used[(size_t)((cz + 1) * N + cx)];
                if (right && (!down || rng.unit() < 0.5f)) { b.cx1 = cx + 1; used[(size_t)(cz * N + cx + 1)] = true; }
                else if (down) { b.cz1 = cz + 1; used[(size_t)((cz + 1) * N + cx)] = true; }
            }
            used[(size_t)(cz * N + cx)] = true;
            blocks.push_back(b);
        }
    }
    for (const Block& b : blocks) {
        if (b.cx1 > b.cx0) {
            for (Seg& sg : segs) {
                if (sg.alongX || sg.ix != b.cx0 + 1 || sg.iz != b.cz0 || !sg.kept) continue;
                sg.kept = false;
                if (!corridorsConnected(segs)) sg.kept = true;
            }
        }
        if (b.cz1 > b.cz0) {
            for (Seg& sg : segs) {
                if (!sg.alongX || sg.iz != b.cz0 + 1 || sg.ix != b.cx0 || !sg.kept) continue;
                sg.kept = false;
                if (!corridorsConnected(segs)) sg.kept = true;
            }
        }
    }
    out.corridors.clear();
    for (const Seg& sg : segs) if (sg.kept) out.corridors.push_back(segRect(sg));

    for (const Block& b : blocks) {
        if (rng.unit() < 0.07f) continue;
        std::vector<int> openSides;
        for (int sd = 0; sd < 4; sd++) {
            bool has = false;
            for (const Seg& sg : segs) {
                if (!sg.kept) continue;
                if (sg.alongX && sg.iz == ((sd == 0) ? b.cz0 : b.cz1 + 1) && sg.ix >= b.cx0 && sg.ix <= b.cx1) has = true;
                if (!sg.alongX && sg.ix == ((sd == 2) ? b.cx0 : b.cx1 + 1) && sg.iz >= b.cz0 && sg.iz <= b.cz1) has = true;
            }
            if (has) openSides.push_back(sd);
        }
        if (openSides.empty()) continue;
        int side = openSides[(size_t)(rng.unit() * (float)openSides.size()) % openSides.size()];

        float x0 = (float)b.cx0 * S + halfW + 0.2f, x1 = (float)(b.cx1 + 1) * S - halfW - 0.2f;
        float z0 = (float)b.cz0 * S + halfW + 0.2f, z1 = (float)(b.cz1 + 1) * S - halfW - 0.2f;

        float height = kCeiling;
        if (rng.unit() < 0.10f) {
            if (rng.unit() < 0.5f) x1 = x0 + 2.4f; else z1 = z0 + 2.4f;
        } else if (rng.unit() < 0.09f) {
            height = 4.6f;
        }

        // Rooms nearly fill their block: canonical Level 0 is big empty rooms
        // with long sight lines, not a maze of small boxes.
        float insetX0 = rng.range(0.0f, 0.7f);
        float insetX1 = rng.range(0.0f, 0.7f);
        float insetZ0 = rng.range(0.0f, 0.7f);
        float insetZ1 = rng.range(0.0f, 0.7f);
        RoomRect r{x0 + insetX0, z0 + insetZ0, x1 - insetX1, z1 - insetZ1, height};
        // The open side sits exactly on the corridor's inner wall face so the
        // doorway is a single hole through a single shared line.
        if (side == 0) r.z0 = (float)b.cz0 * S + halfW - 0.05f;
        if (side == 1) r.z1 = (float)(b.cz1 + 1) * S - halfW + 0.05f;
        if (side == 2) r.x0 = (float)b.cx0 * S + halfW - 0.05f;
        if (side == 3) r.x1 = (float)(b.cx1 + 1) * S - halfW + 0.05f;
        if (r.x1 - r.x0 < 2.2f || r.z1 - r.z0 < 2.2f) continue;
        bool clash = false;
        for (const RoomRect& other : out.rooms) if (rectsOverlap(r, other, 0.4f)) clash = true;
        if (clash) continue;
        r.concrete = (rng.unit() < 0.16f);
        out.rooms.push_back(r);
        out.roomSide.push_back(side);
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
                    if (px >= r.x0 - 0.08f && px <= r.x1 + 0.08f && pz >= r.z0 - 0.08f && pz <= r.z1 + 0.08f) {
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
    // A node in the middle of every doorway: without these, a room centre and
    // the corridor outside it have no walkable straight line between them.
    for (const WallRun& w : out.walls) {
        for (const Opening& o : w.openings) {
            NavNode node;
            float along = (o.a + o.b) * 0.5f;
            node.pos = w.alongX ? glm::vec3(along, 0.0f, w.fixed) : glm::vec3(w.fixed, 0.0f, along);
            out.nav.push_back(node);
        }
    }

    // Two nodes are linked when the straight line between them never crosses a
    // wall except through a doorway. That is a walkable edge, and it makes the
    // graph usable for "can the player actually get from here to the exit".
    auto crossesWall = [&](const glm::vec3& a, const glm::vec3& b) {
        for (const WallRun& w : out.walls) {
            float fixed = w.fixed;
            float da = w.alongX ? (a.z - fixed) : (a.x - fixed);
            float db = w.alongX ? (b.z - fixed) : (b.x - fixed);
            if (da * db > 0.0f) continue;                 // both on the same side
            float delta = db - da;
            if (std::fabs(delta) < 1e-6f) continue;
            float t = -da / delta;
            // A wall that merely touches an endpoint is not a crossing: every
            // doorway node sits exactly on a wall plane by construction.
            if (t < 0.02f || t > 0.98f) continue;
            float along = w.alongX ? (a.x + (b.x - a.x) * t) : (a.z + (b.z - a.z) * t);
            // The wall has to actually reach the crossing point: wall runs are
            // split, so most of them are short and end before the segment does.
            if (along < w.a - 0.01f || along > w.b + 0.01f) continue;
            bool throughOpening = false;
            for (const Opening& o : w.openings)
                if (along > o.a + 0.3f && along < o.b - 0.3f) throughOpening = true;
            if (!throughOpening) return true;
        }
        return false;
    };
    for (size_t i = 0; i < out.nav.size(); i++) {
        for (size_t j = i + 1; j < out.nav.size(); j++) {
            glm::vec3 a = out.nav[i].pos, b = out.nav[j].pos;
            if (glm::distance(a, b) > 8.0f) continue;
            if (crossesWall(a, b)) continue;
            out.nav[i].links.push_back((int)j);
            out.nav[j].links.push_back((int)i);
        }
    }

    {
        size_t total = 0;
        int near = 0, blocked = 0;
        for (size_t j = 1; j < out.nav.size() && !out.nav.empty(); j++) {
            if (glm::distance(out.nav[0].pos, out.nav[j].pos) > 18.0f) continue;
            near++;
            if (crossesWall(out.nav[0].pos, out.nav[j].pos)) blocked++;
        }
        for (const NavNode& n : out.nav) total += n.links.size();
        LOG_INFO("nav: %zu nodes, %zu links, node0 near=%d blocked=%d walls=%zu",
                 out.nav.size(), total / 2, near, blocked, out.walls.size());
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
    // Face the spawn at the doorway, so the way out is the first thing seen.
    out.spawnYaw = 0.0f;
    if (spawnRoom < (int)out.roomSide.size()) {
        static const float kYaw[4] = {-1.5707963f, 1.5707963f, 3.14159265f, 0.0f};
        out.spawnYaw = kYaw[out.roomSide[(size_t)spawnRoom] & 3];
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

void addRoomWallsForTest(Layout& layout) {
    for (const RoomRect& r : layout.rooms) addRoomWalls(r, layout.walls);
}

bool generateLayout(int seed, Layout& out, std::string* reason) {
    const int kMaxAttempts = 40;
    for (int attempt = 0; attempt < kMaxAttempts; attempt++) {
        int useSeed = (attempt == 0) ? seed : (int)((uint32_t)seed * 2654435761u + (uint32_t)attempt * 7919u);
        Layout cand;
        std::string why;
        if (!generateLayoutOnce(useSeed, cand, &why)) {
            LOG_WARN("generator: seed %d rejected: %s", useSeed, why.c_str());
            continue;
        }
        if (!auditLayout(cand, &why)) {
            LOG_WARN("generator: seed %d failed the walk audit: %s", useSeed, why.c_str());
            continue;
        }
        out = cand;
        if (attempt > 0) LOG_INFO("generator: requested seed %d, used seed %d after %d reseed(s)", seed, useSeed, attempt);
        return true;
    }
    LOG_ERROR("generator: no usable layout in %d attempts for seed %d", kMaxAttempts, seed);
    if (reason) *reason = "no layout passed the walk audit";
    return false;
}
