#pragma once
#include <glm/glm.hpp>
#include <string>
#include <vector>

// Procedural Level 0 layout: rooms joined by corridors, validated so that every
// room is reachable, nothing overlaps and every wall opening leads somewhere.
struct Opening {
    float a = 0.0f, b = 0.0f;   // span along the wall, in metres
    float top = 2.2f;
};

struct RoomRect {
    float x0 = 0, z0 = 0, x1 = 0, z1 = 0;
    float height = 3.2f;
    bool concrete = false;   // bare concrete floor instead of carpet
};

struct CorridorRect {
    float x0 = 0, z0 = 0, x1 = 0, z1 = 0;
    bool alongX = true;
};

// A wall run: constant `fixed` coordinate, spanning [a,b] along the other axis.
struct WallRun {
    bool alongX = true;
    float a = 0, b = 0, fixed = 0;
    float height = 3.2f;
    std::vector<Opening> openings;
};

struct NavNode {
    glm::vec3 pos{0.0f};
    std::vector<int> links;
};

struct Layout {
    int seed = 0;
    std::vector<RoomRect> rooms;
    std::vector<CorridorRect> corridors;
    std::vector<WallRun> walls;
    std::vector<glm::vec3> fixtures;
    std::vector<int> roomSide;   // open side per room: 0=-Z 1=+Z 2=-X 3=+X
    std::vector<NavNode> nav;
    glm::vec3 spawn{0.0f};
    float spawnYaw = 0.0f;
    glm::vec3 exitPos{0.0f};
    int spawnRoom = -1;
    int exitRoom = -1;
    glm::vec2 boundsMin{0.0f}, boundsMax{0.0f};

    int surfaceAt(float x, float z) const;   // 0 carpet, 1 concrete
    bool roomsConnected() const;      // every room reachable through corridors
    int  reachableRoomCount() const;
};

// Builds a layout for the given seed. Deterministic: the same seed always
// produces the same level.
bool generateLayout(int seed, Layout& out, std::string* reason = nullptr);

bool auditLayout(const Layout& layout, std::string* why = nullptr);

// Test helper: walls around a single room with no openings.
void addRoomWallsForTest(Layout& layout);

// Human-readable one-line summary for logs and the self test.
std::string layoutSummary(const Layout& layout);
