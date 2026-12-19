#include "InfiniteWorld.h"
#include "../Core/Log.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace world {
namespace {

inline unsigned hash3(int a, int b, int c) {
    unsigned h = (unsigned)a * 73856093u ^ (unsigned)b * 19349663u ^ (unsigned)c * 83492791u;
    h ^= h >> 13;
    h *= 1274126177u;
    h ^= h >> 16;
    return h;
}

inline float unit3(int a, int b, int c) { return (float)(hash3(a, b, c) & 0xffffff) / (float)0xffffff; }

// The edge key: an edge is identified by the cell that owns it and its side,
// with a canonical form so both neighbours compute the same number.
void edgeKey(int cx, int cz, int side, int& ka, int& kb, int& ks) {
    switch (side) {
        case 0: ka = cx; kb = cz; ks = 0; break;              // south edge of (cx, cz)
        case 1: ka = cx; kb = cz + 1; ks = 0; break;          // north edge of (cx, cz+1)
        case 2: ka = cx; kb = cz; ks = 1; break;
        default: ka = cx + 1; kb = cz; ks = 1; break;
    }
}

constexpr float kWallT = 0.16f;
constexpr float kDoorW = 1.35f;

} // namespace

float edgeGate(int seed, int cx, int cz, int side) {
    int ka, kb, ks;
    edgeKey(cx, cz, side, ka, kb, ks);
    // Doorway centre along the edge, kept away from the corners so two gates on
    // adjacent edges can never merge into one hole.
    float t = unit3(seed * 7919 + ka, kb, ks * 31 + 5);
    return 3.2f + t * (kCellSize - 6.4f);
}

bool generateCell(int seed, int cx, int cz, Layout& out, std::string* reason) {
    out = Layout{};
    out.seed = seed ^ (cx * 73856093) ^ (cz * 19349663);
    const float x0 = 0.0f, z0 = 0.0f, x1 = kCellSize, z1 = kCellSize;
    out.boundsMin = glm::vec2(x0, z0);
    out.boundsMax = glm::vec2(x1, z1);

    // The whole cell is one open space: a floor and a ceiling over the lot.
    RoomRect shell{x0, z0, x1, z1, 2.72f};
    out.rooms.push_back(shell);
    out.spawnRoom = 0;
    out.exitRoom = 0;

    // Edge walls, each with the shared doorway. The gate is the same number on
    // both sides of the edge because it comes from edgeGate().
    for (int side = 0; side < 4; side++) {
        WallRun w;
        float gate = edgeGate(seed, cx, cz, side);
        w.alongX = (side == 0 || side == 1);
        w.height = 2.72f;
        if (w.alongX) {
            w.fixed = (side == 0) ? z0 : z1;
            w.a = x0;
            w.b = x1;
        } else {
            w.fixed = (side == 2) ? x0 : x1;
            w.a = z0;
            w.b = z1;
        }
        Opening o;
        o.a = gate - kDoorW * 0.5f;
        o.b = gate + kDoorW * 0.5f;
        o.top = 2.2f;
        w.openings.push_back(o);
        out.walls.push_back(w);
    }

    // Interior: zero to three partition walls, each with one doorway, plus
    // pillars. Partitions never span an edge gate, so the cell stays connected.
    int partitions = (int)(unit3(seed, cx * 3 + 1, cz * 5 + 2) * 4.0f);
    for (int i = 0; i < partitions; i++) {
        bool alongX = unit3(seed + 11, cx * 7 + i, cz * 13 + 3) > 0.5f;
        // Partitions stay clear of the middle of the cell, so the cell's own
        // reference point is never inside a wall.
        float u = unit3(seed + 23, cx + i * 3, cz + i * 5);
        float at = (u > 0.5f) ? 4.5f + (u - 0.5f) * 2.0f * 3.5f
                              : 15.0f + u * 2.0f * 4.5f;
        WallRun w;
        w.alongX = alongX;
        w.height = 2.72f;
        if (alongX) {
            w.fixed = at;
            w.a = 1.0f + unit3(seed + 31, cx, cz + i) * 6.0f;
            w.b = kCellSize - 1.0f - unit3(seed + 37, cx + i, cz) * 6.0f;
        } else {
            w.fixed = at;
            w.a = 1.0f + unit3(seed + 41, cx + i, cz) * 6.0f;
            w.b = kCellSize - 1.0f - unit3(seed + 43, cx, cz + i) * 6.0f;
        }
        if (w.b - w.a < 5.0f) continue;
        Opening o;
        float doorAt = w.a + 1.6f + unit3(seed + 53, cx + i, cz + i) * (w.b - w.a - 3.2f);
        o.a = doorAt - kDoorW * 0.5f;
        o.b = doorAt + kDoorW * 0.5f;
        o.top = 2.2f;
        w.openings.push_back(o);
        out.walls.push_back(w);
    }

    // Fluorescent panels on a 4 m grid, so every cell is evenly lit.
    for (float x = 3.0f; x < kCellSize - 1.0f; x += 6.0f)
        for (float z = 3.0f; z < kCellSize - 1.0f; z += 6.0f)
            out.fixtures.push_back(glm::vec3(x, 2.72f - 0.16f, z));

    // The cell's own nav node, for tests and for anything that wants a point.
    NavNode node;
    node.pos = glm::vec3(kCellSize * 0.5f, 0.0f, kCellSize * 0.5f);
    out.nav.push_back(node);

    out.spawn = glm::vec3(kCellSize * 0.5f, 0.0f, kCellSize * 0.5f);
    out.spawnYaw = 0.0f;
    out.exitPos = out.spawn;
    (void)reason;
    return true;
}

bool auditCells(int seed, int radius, std::string* why) {
    // Neighbouring cells must agree on the doorway in the edge they share.
    for (int cz = -radius; cz <= radius; cz++) {
        for (int cx = -radius; cx <= radius; cx++) {
            float mine = edgeGate(seed, cx, cz, 1);            // my north edge
            float theirs = edgeGate(seed, cx, cz + 1, 0);      // their south edge
            if (std::fabs(mine - theirs) > 0.001f) {
                if (why) *why = "cells disagree on the doorway in a shared edge";
                return false;
            }
            float east = edgeGate(seed, cx, cz, 3);
            float west = edgeGate(seed, cx + 1, cz, 2);
            if (std::fabs(east - west) > 0.001f) {
                if (why) *why = "cells disagree on the doorway in a shared edge";
                return false;
            }
        }
    }
    // And a gate must not land on a corner, where two doorways would merge.
    for (int cz = -radius; cz <= radius; cz++)
        for (int cx = -radius; cx <= radius; cx++)
            for (int side = 0; side < 4; side++) {
                float g = edgeGate(seed, cx, cz, side);
                if (g < kDoorW || g > kCellSize - kDoorW) {
                    if (why) *why = "a doorway lands on a cell corner";
                    return false;
                }
            }
    return true;
}

bool auditCellsWalkable(int seed, int radius, std::string* why) {
    const float step = 0.5f;
    const float lo = -(float)radius * kCellSize;
    const float hi = (float)(radius + 1) * kCellSize;
    const int n = (int)std::ceil((hi - lo) / step);
    std::vector<unsigned char> blocked((size_t)n * n, 0);
    auto idx = [&](int x, int z) { return (size_t)z * n + x; };

    // Stamp every wall run into the grid, leaving its doorways open.
    for (int cz = -radius; cz <= radius; cz++) {
        for (int cx = -radius; cx <= radius; cx++) {
            Layout cell;
            if (!generateCell(seed, cx, cz, cell, why)) return false;
            float ox = (float)cx * kCellSize, oz = (float)cz * kCellSize;
            for (const WallRun& w : cell.walls) {
                float fixed = w.fixed + (w.alongX ? oz : ox);
                float a = w.a + (w.alongX ? ox : oz);
                float b = w.b + (w.alongX ? ox : oz);
                float shift = w.alongX ? ox : oz;
                for (float t = a; t <= b; t += step * 0.5f) {
                    bool open = false;
                    for (const Opening& o : w.openings)
                        if (t > o.a + shift && t < o.b + shift) open = true;
                    if (open) continue;
                    if (w.alongX) {
                        int gx = (int)((t - lo) / step);
                        int gz = (int)((fixed - lo) / step);
                        if (gx >= 0 && gx < n && gz >= 0 && gz < n) blocked[idx(gx, gz)] = 1;
                    } else {
                        int gz = (int)((t - lo) / step);
                        int gx = (int)((fixed - lo) / step);
                        if (gx >= 0 && gx < n && gz >= 0 && gz < n) blocked[idx(gx, gz)] = 1;
                    }
                }
            }
        }
    }

    // Flood fill from the middle of the centre cell.
    int sx = (int)((kCellSize * 0.5f - lo) / step);
    int sz = (int)((kCellSize * 0.5f - lo) / step);
    if (blocked[idx(sx, sz)]) {
        if (why) *why = "the centre of the spawn cell is inside a wall";
        return false;
    }
    std::vector<unsigned char> seen((size_t)n * n, 0);
    std::vector<int> stack{sx + sz * n};
    seen[(size_t)(sx + sz * n)] = 1;
    while (!stack.empty()) {
        int cur = stack.back();
        stack.pop_back();
        int x = cur % n, z = cur / n;
        const int dx[4] = {1, -1, 0, 0};
        const int dz[4] = {0, 0, 1, -1};
        for (int k = 0; k < 4; k++) {
            int nx = x + dx[k], nz = z + dz[k];
            if (nx < 0 || nx >= n || nz < 0 || nz >= n) continue;
            size_t ni = idx(nx, nz);
            if (seen[ni] || blocked[ni]) continue;
            seen[ni] = 1;
            stack.push_back((int)ni);
        }
    }

    // Every cell centre has to be reached.
    for (int cz = -radius; cz <= radius; cz++) {
        for (int cx = -radius; cx <= radius; cx++) {
            float wx = (float)cx * kCellSize + kCellSize * 0.5f;
            float wz = (float)cz * kCellSize + kCellSize * 0.5f;
            int gx = (int)((wx - lo) / step);
            int gz = (int)((wz - lo) / step);
            if (gx < 0 || gx >= n || gz < 0 || gz >= n || !seen[idx(gx, gz)]) {
                if (why) {
                    static char buf[96];
                    std::snprintf(buf, sizeof(buf), "cell (%d,%d) cannot be reached", cx, cz);
                    *why = buf;
                }
                return false;
            }
        }
    }
    return true;
}

} // namespace world
