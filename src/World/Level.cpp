#include "Level.h"
#include "../Core/Log.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <glm/gtc/matrix_transform.hpp>

namespace {

inline float hash01(int x) {
    uint32_t h = (uint32_t)x * 2654435761u;
    h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
    return (float)(h & 0xffffff) / (float)0xffffff;
}

constexpr float kWallThickness = 0.2f;
constexpr float kDoorTop = 2.2f;

} // namespace

void Level::wallX(GeometryBuilder& primary, GeometryBuilder& secondary, GeometryBuilder& trim,
                  float x0, float x1, float z, float y0, float y1, std::vector<Opening> openings, bool collide) {
    std::sort(openings.begin(), openings.end(), [](const Opening& a, const Opening& b) { return a.a < b.a; });
    float cursor = x0;
    int variant = 0;
    for (const Opening& o : openings) {
        if (o.a > cursor) {
            GeometryBuilder& g = (variant++ % 2) ? secondary : primary;
            g.addWallX(cursor, o.a, z, y0, y1, kWallThickness, 2.4f, collide);
            trim.addBox({cursor, 0.0f, z - kWallThickness * 0.5f - 0.02f},
                        {o.a, 0.11f, z + kWallThickness * 0.5f + 0.02f}, 0.5f, false, 0x3F);
        }
        if (o.top < y1) {
            GeometryBuilder& g = (variant++ % 2) ? secondary : primary;
            g.addWallX(o.a, o.b, z, o.top, y1, kWallThickness, 2.4f, collide);
        }
        // Door frame: jambs and header stand slightly proud of the wall.
        float fz0 = z - kWallThickness * 0.5f - 0.025f;
        float fz1 = z + kWallThickness * 0.5f + 0.025f;
        trim.addBox({o.a - 0.075f, 0.0f, fz0}, {o.a, o.top, fz1}, 0.5f, false, 0x3F);
        trim.addBox({o.b, 0.0f, fz0}, {o.b + 0.075f, o.top, fz1}, 0.5f, false, 0x3F);
        trim.addBox({o.a, o.top, fz0}, {o.b, o.top + 0.075f, fz1}, 0.5f, false, 0x3F);
        cursor = std::max(cursor, o.b);
    }
    if (cursor < x1) {
        GeometryBuilder& g = (variant % 2) ? secondary : primary;
        g.addWallX(cursor, x1, z, y0, y1, kWallThickness, 2.4f, collide);
        trim.addBox({cursor, 0.0f, z - kWallThickness * 0.5f - 0.02f},
                    {x1, 0.11f, z + kWallThickness * 0.5f + 0.02f}, 0.5f, false, 0x3F);
    }
}

void Level::wallZ(GeometryBuilder& primary, GeometryBuilder& secondary, GeometryBuilder& trim,
                  float z0, float z1, float x, float y0, float y1, std::vector<Opening> openings, bool collide) {
    std::sort(openings.begin(), openings.end(), [](const Opening& a, const Opening& b) { return a.a < b.a; });
    float cursor = z0;
    int variant = 1;
    for (const Opening& o : openings) {
        if (o.a > cursor) {
            GeometryBuilder& g = (variant++ % 2) ? secondary : primary;
            g.addWallZ(cursor, o.a, x, y0, y1, kWallThickness, 2.4f, collide);
            trim.addBox({x - kWallThickness * 0.5f - 0.02f, 0.0f, cursor},
                        {x + kWallThickness * 0.5f + 0.02f, 0.11f, o.a}, 0.5f, false, 0x3F);
        }
        if (o.top < y1) {
            GeometryBuilder& g = (variant++ % 2) ? secondary : primary;
            g.addWallZ(o.a, o.b, x, o.top, y1, kWallThickness, 2.4f, collide);
        }
        float fx0 = x - kWallThickness * 0.5f - 0.025f;
        float fx1 = x + kWallThickness * 0.5f + 0.025f;
        trim.addBox({fx0, 0.0f, o.a - 0.075f}, {fx1, o.top, o.a}, 0.5f, false, 0x3F);
        trim.addBox({fx0, 0.0f, o.b}, {fx1, o.top, o.b + 0.075f}, 0.5f, false, 0x3F);
        trim.addBox({fx0, o.top, o.a}, {fx1, o.top + 0.075f, o.b}, 0.5f, false, 0x3F);
        cursor = std::max(cursor, o.b);
    }
    if (cursor < z1) {
        GeometryBuilder& g = (variant % 2) ? secondary : primary;
        g.addWallZ(cursor, z1, x, y0, y1, kWallThickness, 2.4f, collide);
        trim.addBox({x - kWallThickness * 0.5f - 0.02f, 0.0f, cursor},
                    {x + kWallThickness * 0.5f + 0.02f, 0.11f, z1}, 0.5f, false, 0x3F);
    }
}

void Level::addFixture(GeometryBuilder& housing, float x, float z, int state, float seedOffset) {
    const float H = ceilingH_;
    housing.addBox({x - 0.65f, H - 0.075f, z - 0.21f}, {x + 0.65f, H - 0.005f, z + 0.21f}, 1.0f, false, 0x3F);

    Fixture f;
    f.position = glm::vec3(x, H - 0.16f, z);
    f.state = state;
    f.phase = seedOffset * 6.2831f;
    f.current = (state == 3) ? 0.02f : (state == 2 ? 0.5f : 1.2f);
    f.baseIntensity = (state == 3) ? 0.03f : (state == 2 ? 0.55f : 1.55f);
    f.buzzTone = 0.35f + 0.5f * hash01((int)(seedOffset * 977.0f));
    fixtures_.push_back(f);
}

void Level::buildSharedMeshes() {
    // Door panel: extends +X from the hinge, hinged at the origin.
    {
        GeometryBuilder g;
        g.addBox({0.0f, 0.015f, -0.025f}, {1.0f, 2.15f, 0.025f}, 1.0f, false, 0x3F);
        for (int side = 0; side < 2; side++) {
            float z0 = (side == 0) ? 0.025f : -0.033f;
            float z1 = (side == 0) ? 0.033f : -0.025f;
            g.addBox({0.13f, 1.28f, z0}, {0.87f, 1.98f, z1}, 1.0f, false, 0x3F);
            g.addBox({0.13f, 0.16f, z0}, {0.87f, 1.12f, z1}, 1.0f, false, 0x3F);
        }
        g.addBox({0.02f, 0.015f, 0.025f}, {0.98f, 0.14f, 0.031f}, 1.0f, false, 0x3F);
        g.addBox({0.02f, 0.015f, -0.031f}, {0.98f, 0.14f, -0.025f}, 1.0f, false, 0x3F);
        doorMesh_ = g.build();

        GeometryBuilder h;
        for (int side = 0; side < 2; side++) {
            float z0 = (side == 0) ? 0.025f : -0.115f;
            float z1 = (side == 0) ? 0.115f : -0.025f;
            h.addBox({0.855f, 1.02f, z0}, {0.905f, 1.06f, z1}, 1.0f, false, 0x3F);
            h.addBox({0.855f, 0.72f, z0 + (side == 0 ? 0.0f : 0.06f)},
                     {0.905f, 1.06f, z1 - (side == 0 ? 0.06f : 0.0f)}, 1.0f, false, 0x3F);
        }
        doorHandleMesh_ = h.build();
    }
    // Diffuser: unit quad in XZ facing down.
    {
        GeometryBuilder g;
        g.addBox({-0.5f, -0.005f, -0.5f}, {0.5f, 0.005f, 0.5f}, 1.0f, false, 0x3F);
        diffuserMesh_ = g.build();
    }
    // Paper note: 0.21 x 0.297 on the wall.
    {
        GeometryBuilder g;
        g.addBox({-0.105f, -0.148f, -0.003f}, {0.105f, 0.148f, 0.003f}, 0.3f, false, 0x3F);
        noteMesh_ = g.build();
    }
    // Exit sign: a lit panel above the exit doorway.
    {
        GeometryBuilder g;
        g.addBox({-0.55f, -0.16f, -0.03f}, {0.55f, 0.16f, 0.03f}, 0.6f, false, 0x3F);
        exitSignMesh_ = g.build();
    }
    // Wall-mounted breaker panel: body, hinged cover line, four breaker nubs
    // and a small status lamp on top. +Z is the outward face.
    {
        GeometryBuilder g;
        g.addBox({-0.34f, 0.0f, 0.0f}, {0.34f, 1.90f, 0.36f}, 1.0f, false, 0x3F);
        g.addBox({-0.31f, 0.06f, 0.36f}, {0.31f, 1.84f, 0.37f}, 0.7f, false, 0x3F);
        g.addBox({0.18f, 0.95f, 0.37f}, {0.25f, 1.10f, 0.40f}, 0.6f, false, 0x3F);
        g.addBox({-0.34f, 1.90f, 0.0f}, {0.34f, 1.93f, 0.36f}, 0.8f, false, 0x3F);
        panelMesh_ = g.build();

        GeometryBuilder br;
        for (int i = 0; i < 4; i++) {
            float y = 1.25f + (float)i * 0.10f;
            br.addBox({-0.22f, y - 0.028f, 0.37f}, {0.02f, y + 0.028f, 0.43f}, 0.6f, false, 0x3F);
        }
        panelBreakerMesh_ = br.build();

        GeometryBuilder lamp;
        lamp.addBox({-0.035f, -0.018f, 0.0f}, {0.035f, 0.018f, 0.02f}, 0.6f, false, 0x3F);
        panelLampMesh_ = lamp.build();
    }
    // Padlocked supply cabinet, also floor standing.
    {
        GeometryBuilder g;
        g.addBox({-0.26f, 0.0f, 0.0f}, {0.26f, 1.30f, 0.30f}, 1.0f, false, 0x3F);
        g.addBox({-0.23f, 0.05f, 0.30f}, {0.23f, 1.25f, 0.31f}, 0.7f, false, 0x3F);
        g.addBox({0.12f, 0.55f, 0.31f}, {0.19f, 0.70f, 0.34f}, 0.6f, false, 0x3F);
        cabinetMesh_ = g.build();
    }
    // Pickups, small enough to read as clutter on the carpet.
    {
        GeometryBuilder g;
        g.addBox({-0.070f, -0.020f, -0.020f}, {0.070f, 0.020f, 0.020f}, 1.0f, false, 0x3F);
        g.addBox({-0.090f, -0.012f, -0.012f}, {-0.070f, 0.012f, 0.012f}, 1.0f, false, 0x3F);
        g.addBox({0.070f, -0.012f, -0.012f}, {0.090f, 0.012f, 0.012f}, 1.0f, false, 0x3F);
        fuseMesh_ = g.build();
    }
    {
        GeometryBuilder g;
        g.addBox({-0.024f, -0.038f, -0.024f}, {0.024f, 0.038f, 0.024f}, 1.0f, false, 0x3F);
        g.addBox({-0.010f, 0.038f, -0.010f}, {0.010f, 0.046f, 0.010f}, 1.0f, false, 0x3F);
        batteryMesh_ = g.build();
    }
    {
        GeometryBuilder g;
        g.addBox({-0.055f, -0.006f, -0.012f}, {0.020f, 0.006f, 0.012f}, 1.0f, false, 0x3F);
        g.addBox({0.020f, -0.006f, -0.014f}, {0.058f, 0.006f, -0.004f}, 1.0f, false, 0x3F);
        g.addBox({0.020f, -0.006f, 0.004f}, {0.058f, 0.006f, 0.014f}, 1.0f, false, 0x3F);
        keyMesh_ = g.build();
    }
    {
        GeometryBuilder g;
        g.addBox({-0.130f, -0.011f, -0.011f}, {0.020f, 0.011f, 0.011f}, 1.0f, false, 0x3F);
        g.addBox({0.020f, -0.026f, -0.026f}, {0.140f, 0.026f, 0.026f}, 1.0f, false, 0x3F);
        driverMesh_ = g.build();
    }
    // A standing figure: torso, head, legs, arms. Only ever seen at a distance.
    {
        GeometryBuilder g;
        g.addBox({-0.21f, 0.86f, -0.11f}, {0.21f, 1.52f, 0.11f}, 1.0f, false, 0x3F);
        g.addBox({-0.10f, 1.52f, -0.10f}, {0.10f, 1.76f, 0.10f}, 1.0f, false, 0x3F);
        g.addBox({-0.20f, 0.86f, -0.09f}, {-0.08f, 0.0f, 0.09f}, 1.0f, false, 0x3F);
        g.addBox({0.08f, 0.86f, -0.09f}, {0.20f, 0.0f, 0.09f}, 1.0f, false, 0x3F);
        g.addBox({-0.30f, 0.72f, -0.07f}, {-0.21f, 1.48f, 0.07f}, 1.0f, false, 0x3F);
        g.addBox({0.21f, 0.72f, -0.07f}, {0.30f, 1.48f, 0.07f}, 1.0f, false, 0x3F);
        figureMesh_ = g.build();
    }
    // Hatch panel.
    {
        GeometryBuilder g;
        g.addBox({-0.45f, -0.35f, -0.02f}, {0.45f, 0.35f, 0.02f}, 0.6f, false, 0x3F);
        hatchMesh_ = g.build();
    }

}

bool Level::build(const MaterialLibrary& materials, int seed) {
    (void)materials;
    seed_ = seed;
    const float H = ceilingH_;
    const float t = kWallThickness;

    // ---------------------------------------------------------------- floors
    floor_.addFloor(-18.0f, -1.6f, 18.0f, 1.6f, 0.0f, 2.4f);     // main corridor
    floor_.addFloor(4.0f, 1.6f, 12.0f, 9.6f, 0.0f, 2.4f);        // big room
    floor_.addFloor(-12.0f, -8.6f, -4.0f, -1.6f, 0.0f, 2.4f);    // small room
    floor_.addFloor(13.0f, 1.6f, 16.4f, 12.0f, 0.0f, 2.4f);      // north corridor

    ceiling_.addCeiling(-18.0f, -1.6f, 18.0f, 1.6f, H, 0.6f);
    ceiling_.addCeiling(4.0f, 1.6f, 12.0f, 9.6f, H, 0.6f);
    ceiling_.addCeiling(-12.0f, -8.6f, -4.0f, -1.6f, H, 0.6f);
    ceiling_.addCeiling(13.0f, 1.6f, 16.4f, 12.0f, H, 0.6f);

    // ----------------------------------------------------------------- walls
    // Corridor south wall (z = -1.6) with the small-room doorway.
    wallX(wallA_, wallB_, trim_, -18.0f, 18.0f, -1.6f, 0.0f, H,
          {{-8.6f, -7.4f, kDoorTop}}, true);
    // Corridor north wall (z = +1.6): big-room doorway, then the open corner
    // where the north corridor begins, then the last stretch.
    wallX(wallA_, wallB_, trim_, -18.0f, 13.0f, 1.6f, 0.0f, H,
          {{7.2f, 8.4f, kDoorTop}}, true);
    wallX(wallA_, wallB_, trim_, 16.4f, 18.0f, 1.6f, 0.0f, H, {}, true);
    // West end and east end of the corridor; east end holds a door.
    wallZ(wallA_, wallB_, trim_, -1.6f, 1.6f, -18.0f, 0.0f, H, {}, true);
    wallZ(wallA_, wallB_, trim_, -1.6f, 1.6f, 18.0f, 0.0f, H, {{-0.5f, 0.5f, 2.15f}}, true);
    // Big room.
    wallZ(wallA_, wallB_, trim_, 1.6f, 9.6f, 4.0f, 0.0f, H, {}, true);
    wallZ(wallA_, wallB_, trim_, 1.6f, 9.6f, 12.0f, 0.0f, H, {}, true);
    wallX(wallA_, wallB_, trim_, 4.0f, 12.0f, 9.6f, 0.0f, H, {}, true);
    // Small room.
    wallZ(wallA_, wallB_, trim_, -8.6f, -1.6f, -12.0f, 0.0f, H, {}, true);
    wallZ(wallA_, wallB_, trim_, -8.6f, -1.6f, -4.0f, 0.0f, H, {}, true);
    wallX(wallA_, wallB_, trim_, -12.0f, -4.0f, -8.6f, 0.0f, H, {}, true);
    // North corridor.
    wallZ(wallA_, wallB_, trim_, 1.6f, 12.0f, 13.0f, 0.0f, H, {}, true);
    wallZ(wallA_, wallB_, trim_, 1.6f, 12.0f, 16.4f, 0.0f, H, {}, true);
    wallX(wallA_, wallB_, trim_, 13.0f, 16.4f, 12.0f, 0.0f, H, {}, true);

    // Columns in the big room.
    for (int i = 0; i < 4; i++) {
        float cx = (i % 2 == 0) ? 6.4f : 9.6f;
        float cz = (i < 2) ? 4.6f : 6.8f;
        wallA_.addBox({cx - 0.24f, 0.0f, cz - 0.24f}, {cx + 0.24f, H, cz + 0.24f}, 2.4f, true, 0x3F);
        trim_.addBox({cx - 0.28f, 0.0f, cz - 0.28f}, {cx + 0.28f, 0.12f, cz + 0.28f}, 0.5f, false, 0x3F);
    }

    // -------------------------------------------------------------- fixtures
    const float corridorXs[] = {-16.0f, -12.0f, -8.0f, -4.0f, 0.0f, 4.0f, 8.0f, 12.0f, 16.0f};
    int idx = 0;
    for (float x : corridorXs) {
        int state = 0;
        float r = hash01(seed * 131 + idx * 17);
        if (r > 0.92f) state = 3;
        else if (r > 0.78f) state = 2;
        else if (r > 0.60f) state = 1;
        addFixture(housings_, x, 0.0f, state, hash01(seed * 7 + idx));
        idx++;
    }
    const float roomFixtures[][2] = {{6.4f, 3.4f}, {9.6f, 6.0f}, {6.4f, 8.4f}, {-10.0f, -5.0f}, {-6.0f, -5.0f},
                                     {14.7f, 5.0f}, {14.7f, 10.0f}};
    for (auto& rf : roomFixtures) {
        int state = (hash01(seed * 31 + idx * 13) > 0.75f) ? 1 : 0;
        addFixture(housings_, rf[0], rf[1], state, hash01(seed * 11 + idx));
        idx++;
    }

    // ----------------------------------------------------------------- doors
    // Door at the east dead end, swings into the corridor.
    Door east;
    east.hinge = glm::vec3(17.85f, 0.0f, -0.5f);
    east.width = 1.0f;
    east.height = 2.15f;
    east.baseAngle = glm::radians(-90.0f);
    east.angle = east.baseAngle;
    east.targetAngle = east.baseAngle;
    east.openSign = -1.0f;
    east.name = "EAST DOOR";
    doors_.push_back(east);

    // Door into the big room.
    Door room;
    room.hinge = glm::vec3(7.2f, 0.0f, 1.6f);
    room.width = 1.1f;
    room.height = 2.15f;
    room.baseAngle = 0.0f;
    room.angle = 0.0f;
    room.targetAngle = 0.0f;
    room.openSign = -1.0f;
    room.name = "ROOM DOOR";
    doors_.push_back(room);

    // ----------------------------------------------------------- inspectables
    Inspectable note;
    note.position = glm::vec3(16.28f, 1.45f, 8.0f);
    note.normal = glm::vec3(-1.0f, 0.0f, 0.0f);
    note.prompt = "READ NOTE";
    note.title = "MAINTENANCE NOTE";
    note.body =
        "PANEL 4 KEEPS TRIPPING. DO NOT RESET IT.\n\n"
        "We are not the ones turning the lights off.\n"
        "Check the ballast before you touch anything.\n"
        "- M.";
    inspectables_.push_back(note);

    Inspectable hatch;
    hatch.position = glm::vec3(14.7f, 1.25f, 11.88f);
    hatch.normal = glm::vec3(0.0f, 0.0f, -1.0f);
    hatch.prompt = "INSPECT PANEL";
    hatch.title = "SERVICE HATCH";
    hatch.body =
        "The access hatch has been sealed with expanding foam from the inside.\n"
        "Someone scratched the same four letters into the paint over and over.";
    inspectables_.push_back(hatch);

    // ------------------------------------------------------------ build meshes
    wallAMesh_ = wallA_.build();
    wallBMesh_ = wallB_.build();
    floorMesh_ = floor_.build();
    ceilingMesh_ = ceiling_.build();
    trimMesh_ = trim_.build();
    metalMesh_ = metal_.build();
    housingMesh_ = housings_.build();
    {
        int counts[4] = {0, 0, 0, 0};
        for (const Fixture& f : fixtures_) counts[std::max(0, std::min(3, f.state))]++;
        LOG_INFO("fixtures: %d steady, %d flicker, %d dim, %d dead", counts[0], counts[1], counts[2], counts[3]);
    }

    buildSharedMeshes();

    // The hand-built test layout has no electrical puzzle.
    hasPanel_ = false;
    items_.clear();
    panel_ = BreakerPanel{};

    // ------------------------------------------------------------ collision
    collision_.clear();
    for (const AABB& b : wallA_.collisionBoxes()) collision_.add(b);
    for (const AABB& b : wallB_.collisionBoxes()) collision_.add(b);
    for (const AABB& b : floor_.collisionBoxes()) collision_.add(b);
    for (const AABB& b : ceiling_.collisionBoxes()) collision_.add(b);
    for (const AABB& b : housings_.collisionBoxes()) collision_.add(b);

    // Door collision boxes are updated as the doors swing.
    for (Door& d : doors_) {
        AABB box;
        box.min = glm::vec3(d.hinge.x - 0.05f, 0.0f, d.hinge.z - 0.05f);
        box.max = glm::vec3(d.hinge.x + 0.05f, d.height, d.hinge.z + 0.05f);
        d.collisionIndex = (int)collision_.boxes().size();
        collision_.add(box);
        updateDoorCollision(d);
    }
    // The note and hatch panels are inspectable surfaces, not obstacles.
    for (Inspectable& ins : inspectables_) {
        AABB box;
        glm::vec3 half(0.12f, 0.16f, 0.12f);
        if (std::fabs(ins.normal.x) > 0.5f) half = glm::vec3(0.03f, 0.16f, 0.12f);
        else if (std::fabs(ins.normal.z) > 0.5f) half = glm::vec3(0.12f, 0.16f, 0.03f);
        box.min = ins.position - half;
        box.max = ins.position + half;
        ins.collisionIndex = (int)collision_.boxes().size();
        collision_.add(box);
    }

    spawnPos_ = glm::vec3(-15.0f, 0.0f, 0.0f);
    spawnYaw_ = 0.0f;   // facing +X down the corridor
    LOG_INFO("level built: %zu wall verts, %zu fixtures, %zu doors, %zu collision boxes",
             wallA_.vertexCount() + wallB_.vertexCount(), fixtures_.size(), doors_.size(),
             collision_.boxes().size());
    return true;
}

void Level::destroy() {
    wallAMesh_.destroy(); wallBMesh_.destroy(); floorMesh_.destroy(); ceilingMesh_.destroy();
    trimMesh_.destroy(); metalMesh_.destroy(); housingMesh_.destroy(); hatchMesh_.destroy();
    doorMesh_.destroy(); doorHandleMesh_.destroy(); diffuserMesh_.destroy(); noteMesh_.destroy();
    exitSignMesh_.destroy();
    panelMesh_.destroy(); panelLampMesh_.destroy(); panelBreakerMesh_.destroy(); cabinetMesh_.destroy();
    fuseMesh_.destroy(); batteryMesh_.destroy(); keyMesh_.destroy(); driverMesh_.destroy();
    figureMesh_.destroy();
}

void Level::updateDoorCollision(Door& d) {
    if (d.collisionIndex < 0) return;
    glm::vec3 dir(std::cos(d.angle), 0.0f, -std::sin(d.angle));
    glm::vec3 p0 = d.hinge;
    glm::vec3 p1 = d.hinge + dir * d.width;
    AABB box;
    box.min = glm::vec3(std::min(p0.x, p1.x) - 0.06f, 0.0f, std::min(p0.z, p1.z) - 0.06f);
    box.max = glm::vec3(std::max(p0.x, p1.x) + 0.06f, d.height, std::max(p0.z, p1.z) + 0.06f);
    if (d.collisionIndex < (int)collision_.boxes().size()) collision_.boxes()[d.collisionIndex] = box;
}

int Level::zoneFixtures(int zone) const {
    int n = 0;
    for (const Fixture& f : fixtures_) if (f.zone == zone) n++;
    return n;
}

int Level::litFixtures(int zone) const {
    int n = 0;
    for (const Fixture& f : fixtures_) if (f.zone == zone && f.state != 3) n++;
    return n;
}

void Level::setZonePower(int zone, bool on) {
    for (Fixture& f : fixtures_) {
        if (f.zone != zone) continue;
        if (on) {
            f.state = 0;
            f.baseIntensity = 1.55f;
            f.color = glm::vec3(0.98f, 0.97f, 0.74f);
        } else {
            f.state = 3;
            f.baseIntensity = 0.10f;
        }
    }
}

// The main lever. Only the wired combination holds: anything else trips the
// main and drops the whole zone back into the dark.
void Level::throwMain() {
    if (!hasPanel_) return;
    BreakerPanel& p = panel_;
    p.flashTimer = 1.1f;
    if (!p.coverOpen || !p.hasFuse) return;
    if (p.mask == 0) return;                 // nothing switched on, nothing to do
    if (p.mask == p.requiredMask) {
        p.powered = true;
        p.tripped = false;
        setZonePower(p.zone, true);
        LOG_INFO("panel: circuit live (mask %d)", p.mask);
    } else {
        p.powered = false;
        p.tripped = true;
        p.mask = 0;
        setZonePower(p.zone, false);
        LOG_INFO("panel: main tripped, wired for %d", p.requiredMask);
    }
}

void Level::update(float dt, float time, const glm::vec3& playerPos) {
    if (procedural_) streamTiles(playerPos, false);
    if (hasPanel_ && panel_.flashTimer > 0.0f) panel_.flashTimer = std::max(0.0f, panel_.flashTimer - dt);

    // Doors swing smoothly toward their target angle.
    for (Door& d : doors_) {
        float diff = d.targetAngle - d.angle;
        float step = 2.4f * dt;
        if (std::fabs(diff) <= step) d.angle = d.targetAngle;
        else d.angle += (diff > 0 ? step : -step);
        updateDoorCollision(d);
    }

    // Fluorescent behaviour: each fixture on its own irregular schedule.
    lights_.clear();
    for (size_t i = 0; i < fixtures_.size(); i++) {
        Fixture& f = fixtures_[i];
        float target = f.baseIntensity;
        if (f.state == 1) {
            float t = time * 0.9f + f.phase;
            float bucket = std::floor(t * 3.0f);
            float r = hash01((int)bucket * 7 + (int)(f.phase * 1000.0f));
            float wobble = 0.9f + 0.1f * std::sin(t * 21.0f);
            if (r > 0.86f) target = 0.12f;          // brief dropout
            else if (r > 0.72f) target = 0.55f;     // brown-out
            target *= wobble;
        } else if (f.state == 0) {
            target = 0.97f + 0.03f * std::sin(time * 7.0f + f.phase);
        }
        float blend = (f.state == 1) ? 18.0f : 4.0f;
        f.current += (target - f.current) * std::min(1.0f, blend * dt);

        Light l;
        l.position = f.position;
        l.color = f.color;
        l.intensity = f.current;
        l.range = f.range;
        lights_.push_back(l);
    }
}

void Level::draw(Renderer& renderer, const MaterialLibrary& materials) {
    const glm::mat4 identity(1.0f);

    if (procedural_) {
        for (const TileChunk& tile : tiles_) {
            if (!tile.built) continue;
            const Material* floorMat = tile.floorVariant == 1 ? &materials.carpetB.material
                                     : (tile.floorVariant == 2 ? &materials.carpetC.material : &materials.carpet.material);
            const Material* ceilMat = tile.ceilVariant == 1 ? &materials.ceilingB.material : &materials.ceiling.material;
            renderer.submit(tile.meshFloor, *floorMat, identity);
            renderer.submit(tile.meshFloorConcrete, materials.concrete.material, identity);
            renderer.submit(tile.meshCeiling, *ceilMat, identity);
            renderer.submit(tile.meshWallA, materials.wallpaperA.material, identity);
            renderer.submit(tile.meshWallB, materials.wallpaperB.material, identity);
            renderer.submit(tile.meshWallC, materials.wallpaperC.material, identity);
            renderer.submit(tile.meshTrim, materials.trim.material, identity);
        }
    } else {
        renderer.submit(floorMesh_, materials.carpet.material, identity);
        renderer.submit(ceilingMesh_, materials.ceiling.material, identity);
        renderer.submit(wallAMesh_, materials.wallpaperA.material, identity);
        renderer.submit(wallBMesh_, materials.wallpaperB.material, identity);
        renderer.submit(trimMesh_, materials.trim.material, identity);
    }
    renderer.submit(metalMesh_, materials.metal.material, identity);
    renderer.submit(housingMesh_, materials.metal.material, identity);

    // Diffusers glow with their fixture.
    Material diffuser = materials.diffuser.material;
    for (const Fixture& f : fixtures_) {
        glm::mat4 model = glm::translate(glm::mat4(1.0f), glm::vec3(f.position.x, ceilingH_ - 0.079f, f.position.z));
        model = glm::scale(model, glm::vec3(1.20f, 1.0f, 0.32f));
        diffuser.emissive = 0.12f + 1.45f * f.current;
        renderer.submit(diffuserMesh_, diffuser, model);
    }

    // Doors.
    for (const Door& d : doors_) {
        // Inset the leaf inside its frame so no face is coplanar with the
        // frame, the wall reveal or the threshold (that is what flickered).
        glm::vec3 dir(std::cos(d.angle), 0.0f, -std::sin(d.angle));
        glm::mat4 model = glm::translate(glm::mat4(1.0f), d.hinge + dir * 0.015f);
        model = glm::rotate(model, d.angle, glm::vec3(0, 1, 0));
        model = glm::scale(model, glm::vec3(d.width - 0.03f, d.height / 2.15f, 1.0f));
        renderer.submit(doorMesh_, materials.door.material, model);
        renderer.submit(doorHandleMesh_, materials.metal.material, model);
    }

    if (hasExitMarker_) {
        glm::mat4 model = glm::translate(glm::mat4(1.0f), exitMarkerPos_);
        model = glm::rotate(model, exitMarkerYaw_, glm::vec3(0, 1, 0));
        renderer.submit(exitSignMesh_, materials.sign.material, model);
    }

    // The breaker cabinet, with a lamp that shows the state of its circuit.
    if (hasPanel_) {
        float yaw = std::atan2(panel_.normal.x, panel_.normal.z);
        glm::mat4 model = glm::translate(glm::mat4(1.0f), panel_.position);
        model = glm::rotate(model, yaw, glm::vec3(0, 1, 0));
        Material body = materials.concrete.material;
        body.tint = glm::vec3(0.96f, 0.96f, 0.94f);
        renderer.submit(panelMesh_, body, model);
        Material breakers = materials.paper.material;
        breakers.tint = panel_.powered ? glm::vec3(0.90f, 0.88f, 0.80f) : glm::vec3(0.66f, 0.64f, 0.58f);
        renderer.submit(panelBreakerMesh_, breakers, model);
        // No power, no lamp: the only light on the panel is the one the player
        // has just switched on (or the red flash when the main trips).
        Material lamp = materials.sign.material;
        lamp.emissive = panel_.powered ? 1.15f : (panel_.tripped && panel_.flashTimer > 0.0f ? 1.5f : 0.0f);
        lamp.tint = panel_.powered ? glm::vec3(0.32f, 1.0f, 0.42f) : glm::vec3(1.0f, 0.30f, 0.20f);
        glm::mat4 lampModel = glm::translate(model, glm::vec3(0.0f, 1.72f, 0.39f));
        renderer.submit(panelLampMesh_, lamp, lampModel);
    }

    // Items lying on the floor, until somebody picks them up.
    for (const Item& it : items_) {
        if (it.taken) continue;
        const Mesh* mesh = &fuseMesh_;
        Material mat = materials.paper.material;
        switch (it.kind) {
            case ItemKind::Fuse:
                mesh = &fuseMesh_;
                mat.tint = glm::vec3(0.96f, 0.93f, 0.84f);
                break;
            case ItemKind::Battery:
                mesh = &batteryMesh_;
                mat.tint = glm::vec3(0.42f, 0.58f, 0.44f);
                break;
            case ItemKind::Key:
                mesh = &keyMesh_;
                mat.tint = glm::vec3(0.97f, 0.86f, 0.46f);
                break;
            default:
                mesh = &driverMesh_;
                mat.tint = glm::vec3(0.88f, 0.62f, 0.36f);
                break;
        }
        glm::mat4 model = glm::translate(glm::mat4(1.0f), it.position);
        model = glm::rotate(model, (float)((int)(it.position.x * 7.0f + it.position.z * 13.0f) % 628) * 0.01f,
                            glm::vec3(0, 1, 0));
        renderer.submit(*mesh, mat, model);
    }

    // The figure, when the director wants it seen. Flat black so it reads as a
    // shape at the end of a corridor rather than a character.
    if (figureFade_ >= 0.99f) {
        Material dark = materials.door.material;
        dark.tint = glm::vec3(0.05f, 0.05f, 0.06f);
        dark.emissive = 0.0f;
        dark.useNormalMap = false;
        glm::mat4 model = glm::translate(glm::mat4(1.0f), figurePos_);
        model = glm::rotate(model, figureYaw_, glm::vec3(0, 1, 0));
        renderer.submit(figureMesh_, dark, model);
    }

    // Paper, cabinets and hatch details.
    for (const Inspectable& ins : inspectables_) {
        glm::mat4 model = glm::translate(glm::mat4(1.0f), ins.position);
        float yaw = std::atan2(ins.normal.x, ins.normal.z);
        model = glm::rotate(model, yaw, glm::vec3(0, 1, 0));
        if (ins.grantsItem >= 0) {
            renderer.submit(cabinetMesh_, materials.hatch.material, model);
        } else if (ins.prompt == "READ NOTE" || ins.prompt == "EXAMINE EXIT") {
            renderer.submit(noteMesh_, materials.paper.material, model);
        } else {
            renderer.submit(hatchMesh_, materials.hatch.material, model);
        }
    }
}

// ===========================================================================
// Phase 3: procedural layout, tile-chunked geometry and streaming.
// ===========================================================================

namespace {

constexpr float kTileSize = 24.0f;

struct Span { float a, b; };

// Splits [a,b] into the solid spans left by the openings, plus the lintels.
void splitWall(const WallRun& w, std::vector<Span>& solid, std::vector<Span>& lintels) {
    std::vector<Opening> ops = w.openings;
    std::sort(ops.begin(), ops.end(), [](const Opening& x, const Opening& y) { return x.a < y.a; });
    float cursor = w.a;
    for (const Opening& o : ops) {
        if (o.a > cursor) solid.push_back({cursor, o.a});
        if (o.top < w.height) lintels.push_back({o.a, o.b});
        cursor = std::max(cursor, o.b);
    }
    if (cursor < w.b) solid.push_back({cursor, w.b});
}

void clipSpan(Span& s, float lo, float hi) {
    s.a = std::max(s.a, lo);
    s.b = std::min(s.b, hi);
}

} // namespace

void Level::buildTileGeometry(TileChunk& tile) {
    const float cx0 = (float)tile.ix * kTileSize;
    const float cz0 = (float)tile.iz * kTileSize;
    const float cx1 = cx0 + kTileSize;
    const float cz1 = cz0 + kTileSize;
    const float t = kWallThickness * 0.5f;

    tile.wallA.clear();
    tile.wallB.clear();
    tile.floor.clear();
    tile.ceiling.clear();
    tile.trim.clear();

    for (const RoomRect& r : layout_.rooms) {
        float x0 = std::max(r.x0, cx0), x1 = std::min(r.x1, cx1);
        float z0 = std::max(r.z0, cz0), z1 = std::min(r.z1, cz1);
        if (x1 - x0 < 0.05f || z1 - z0 < 0.05f) continue;
        if (r.concrete) tile.floorConcrete.addFloor(x0, z0, x1, z1, 0.001f, 1.6f, false);
        else tile.floor.addFloor(x0, z0, x1, z1, 0.0f, 2.4f, false);
        tile.ceiling.addCeiling(x0, z0, x1, z1, r.height, 0.6f, false);
    }
    for (const CorridorRect& c : layout_.corridors) {
        float x0 = std::max(c.x0, cx0), x1 = std::min(c.x1, cx1);
        float z0 = std::max(c.z0, cz0), z1 = std::min(c.z1, cz1);
        if (x1 - x0 < 0.05f || z1 - z0 < 0.05f) continue;
        // Corridors sit 2 mm above the room floor / below the ceiling so the
        // overlapping strip never z-fights.
        tile.floor.addFloor(x0, z0, x1, z1, 0.002f, 2.4f, false);
        tile.ceiling.addCeiling(x0, z0, x1, z1, ceilingH_ + 0.002f, 0.6f, false);
    }

    // Each wall run picks a wallpaper variant from its own position, so
    // neighbouring walls never look like the same repeated texture.
    auto variantFor = [](const WallRun& w, float a) {
        uint32_t h = (uint32_t)(int)(w.fixed * 16.0f) * 73856093u ^ (uint32_t)(int)(a * 16.0f) * 19349663u;
        return (int)((h >> 5) % 3u);
    };
    auto builderFor = [&](const WallRun& w, float a) -> GeometryBuilder& {
        int v = variantFor(w, a);
        if (v == 1) return tile.wallB;
        if (v == 2) return tile.wallC;
        return tile.wallA;
    };
    for (const WallRun& w : layout_.walls) {
        std::vector<Span> solid, lintels;
        splitWall(w, solid, lintels);
        if (w.alongX) {
            if (w.fixed + t < cz0 || w.fixed - t > cz1) continue;
            for (Span s : solid) {
                clipSpan(s, cx0, cx1);
                if (s.b - s.a < 0.02f) continue;
                GeometryBuilder& g = builderFor(w, s.a);
                g.addWallX(s.a, s.b, w.fixed, 0.0f, w.height, kWallThickness, 2.4f, false);
                tile.trim.addBox({s.a, 0.0f, w.fixed - t - 0.02f}, {s.b, 0.11f, w.fixed + t + 0.02f}, 0.5f, false, 0x3F);
            }
            for (Span s : lintels) {
                clipSpan(s, cx0, cx1);
                if (s.b - s.a < 0.02f) continue;
                GeometryBuilder& g = builderFor(w, s.a);
                g.addWallX(s.a, s.b, w.fixed, 2.2f, w.height, kWallThickness, 2.4f, false);
            }
        } else {
            if (w.fixed + t < cx0 || w.fixed - t > cx1) continue;
            for (Span s : solid) {
                clipSpan(s, cz0, cz1);
                if (s.b - s.a < 0.02f) continue;
                GeometryBuilder& g = builderFor(w, s.a);
                g.addWallZ(s.a, s.b, w.fixed, 0.0f, w.height, kWallThickness, 2.4f, false);
                tile.trim.addBox({w.fixed - t - 0.02f, 0.0f, s.a}, {w.fixed + t + 0.02f, 0.11f, s.b}, 0.5f, false, 0x3F);
            }
            for (Span s : lintels) {
                clipSpan(s, cz0, cz1);
                if (s.b - s.a < 0.02f) continue;
                GeometryBuilder& g = builderFor(w, s.a);
                g.addWallZ(s.a, s.b, w.fixed, 2.2f, w.height, kWallThickness, 2.4f, false);
            }
        }
    }

    {
        uint32_t h = (uint32_t)(tile.ix * 73856093) ^ (uint32_t)(tile.iz * 19349663);
        tile.floorVariant = (int)((h >> 3) % 3u);
        tile.ceilVariant = (int)((h >> 7) % 2u);
    }
    tile.meshWallA.destroy();
    tile.meshWallB.destroy();
    tile.meshWallC.destroy();
    tile.meshFloor.destroy();
    tile.meshFloorConcrete.destroy();
    tile.meshCeiling.destroy();
    tile.meshTrim.destroy();
    tile.meshWallA = tile.wallA.build();
    tile.meshWallB = tile.wallB.build();
    tile.meshWallC = tile.wallC.build();
    tile.meshFloor = tile.floor.build();
    tile.meshFloorConcrete = tile.floorConcrete.build();
    tile.meshCeiling = tile.ceiling.build();
    tile.meshTrim = tile.trim.build();
    tile.built = true;
}

void Level::streamTiles(const glm::vec3& playerPos, bool buildAll) {
    for (TileChunk& tile : tiles_) {
        float dx = tile.centerX - playerPos.x;
        float dz = tile.centerZ - playerPos.z;
        float dist = std::sqrt(dx * dx + dz * dz);
        if (!tile.built && (buildAll || dist <= streamRadius_)) {
            buildTileGeometry(tile);
        } else if (tile.built && !buildAll && dist > unloadRadius_) {
            tile.meshWallA.destroy();
            tile.meshWallB.destroy();
            tile.meshWallC.destroy();
            tile.meshFloor.destroy();
            tile.meshFloorConcrete.destroy();
            tile.meshCeiling.destroy();
            tile.meshTrim.destroy();
            tile.built = false;
        }
    }
}

void Level::addProceduralCollision() {
    collision_.clear();
    const float t = kWallThickness * 0.5f;
    for (const RoomRect& r : layout_.rooms) {
        collision_.add({{r.x0, -0.4f, r.z0}, {r.x1, 0.0f, r.z1}});
        collision_.add({{r.x0, r.height, r.z0}, {r.x1, r.height + 0.3f, r.z1}});
    }
    for (const CorridorRect& c : layout_.corridors) {
        collision_.add({{c.x0, -0.4f, c.z0}, {c.x1, 0.0f, c.z1}});
        collision_.add({{c.x0, ceilingH_, c.z0}, {c.x1, ceilingH_ + 0.3f, c.z1}});
    }
    for (const WallRun& w : layout_.walls) {
        std::vector<Span> solid, lintels;
        splitWall(w, solid, lintels);
        for (const Span& s : solid) {
            if (w.alongX) collision_.add({{s.a, 0.0f, w.fixed - t}, {s.b, w.height, w.fixed + t}});
            else collision_.add({{w.fixed - t, 0.0f, s.a}, {w.fixed + t, w.height, s.b}});
        }
        for (const Span& s : lintels) {
            if (w.alongX) collision_.add({{s.a, 2.2f, w.fixed - t}, {s.b, w.height, w.fixed + t}});
            else collision_.add({{w.fixed - t, 2.2f, s.a}, {w.fixed + t, w.height, s.b}});
        }
    }
}

bool Level::buildProcedural(const MaterialLibrary& materials, int seed) {
    (void)materials;
    procedural_ = true;
    ceilingH_ = 2.72f;

    std::string reason;
    bool ok = false;
    for (int attempt = 0; attempt < 6 && !ok; attempt++) {
        ok = generateLayout(seed + attempt, layout_, &reason);
        if (!ok) LOG_WARN("layout seed %d rejected: %s", seed + attempt, reason.c_str());
    }
    if (!ok) {
        LOG_ERROR("procedural generation failed for seed %d", seed);
        return false;
    }

    tiles_.clear();
    int ix0 = (int)std::floor(layout_.boundsMin.x / kTileSize) - 1;
    int iz0 = (int)std::floor(layout_.boundsMin.y / kTileSize) - 1;
    int ix1 = (int)std::floor(layout_.boundsMax.x / kTileSize) + 1;
    int iz1 = (int)std::floor(layout_.boundsMax.y / kTileSize) + 1;
    for (int iz = iz0; iz <= iz1; iz++) {
        for (int ix = ix0; ix <= ix1; ix++) {
            TileChunk tile;
            tile.ix = ix;
            tile.iz = iz;
            tile.centerX = (ix + 0.5f) * kTileSize;
            tile.centerZ = (iz + 0.5f) * kTileSize;
            tiles_.push_back(std::move(tile));
        }
    }

    addProceduralCollision();

    housings_.clear();
    fixtures_.clear();
    int idx = 0;
    for (const glm::vec3& p : layout_.fixtures) {
        float r = hash01(seed * 977 + idx * 31);
        int state = 0;
        if (r > 0.94f) state = 3;
        else if (r > 0.82f) state = 2;
        else if (r > 0.64f) state = 1;
        addFixture(housings_, p.x, p.z, state, hash01(seed + idx * 7));
        idx++;
    }
    housingMesh_ = housings_.build();

    // ---------------------------------------------- electrical maintenance wing
    // One room holds the panel for a dead circuit. The screwdriver that opens
    // it, the key to the supply cabinet and the spare fuse are spread out, so
    // restoring the lights means exploring and reading, not guessing.
    hasPanel_ = false;
    items_.clear();
    panel_ = BreakerPanel{};
    Inspectable panelCabinet, panelNote;
    bool havePanelCabinet = false, havePanelNote = false;
    if ((int)layout_.rooms.size() >= 2) {
        const int roomCount = (int)layout_.rooms.size();
        int maint = -1;
        for (int k = 1; k <= roomCount && maint < 0; k++) {
            int cand = (layout_.spawnRoom + k * 2 + 1) % roomCount;
            if (cand != layout_.spawnRoom && cand != layout_.exitRoom) maint = cand;
        }
        if (maint < 0) maint = (layout_.spawnRoom + 1) % roomCount;
        auto otherRoom = [&](int from, int skipA, int skipB) {
            for (int k = 1; k <= roomCount; k++) {
                int cand = (from + k) % roomCount;
                if (cand != skipA && cand != skipB && cand != maint && cand != layout_.spawnRoom)
                    return cand;
            }
            return (from + 1) % roomCount;
        };
        const int keyRoom = otherRoom(maint, layout_.exitRoom, maint);
        const int batteryRoomA = otherRoom(keyRoom, layout_.exitRoom, maint);
        const int batteryRoomB = otherRoom(batteryRoomA, keyRoom, maint);
        const RoomRect& mr = layout_.rooms[maint];
        const float mcx = (mr.x0 + mr.x1) * 0.5f;
        const float mcz = (mr.z0 + mr.z1) * 0.5f;

        // The two circuits this wing is wired for. Fixed by the seed, written
        // on the note in the room, so the puzzle always has one answer.
        int c1 = ((seed % 4) + 4) % 4;
        int c2 = (c1 + 1 + (int)(hash01((float)seed * 3.7f) * 3.0f)) % 4;
        if (c2 == c1) c2 = (c1 + 1) % 4;
        panel_.requiredMask = (1 << c1) | (1 << c2);

        auto clearSpot = [&](float x, float z, float r) {
            if (x < mr.x0 + 0.6f || x > mr.x1 - 0.6f) return false;
            if (z < mr.z0 + 0.6f || z > mr.z1 - 0.6f) return false;
            return !collision_.overlapsAnything(glm::vec3(x, 0.0f, z), r, 1.95f);
        };
        bool placed = false;
        for (float dz = 0.0f; dz <= 4.5f && !placed; dz += 0.9f)
            for (float dx = 0.0f; dx <= 4.5f && !placed; dx += 0.9f) {
                float x = mr.x0 + 1.1f + dx, z = mr.z0 + 1.1f + dz;
                if (!clearSpot(x, z, 0.45f)) continue;
                panel_.position = glm::vec3(x, 0.0f, z);
                placed = true;
            }
        if (!placed) panel_.position = glm::vec3(mcx, 0.0f, mcz);
        glm::vec2 face(mcx - panel_.position.x, mcz - panel_.position.z);
        if (glm::length(face) < 0.2f) face = glm::vec2(1.0f, 0.0f);
        face = glm::normalize(face);
        panel_.normal = glm::vec3(face.x, 0.0f, face.y);
        panel_.zone = 1;
        panel_.collisionIndex = (int)collision_.boxes().size();
        {
            glm::vec3 c = panel_.position + panel_.normal * 0.18f;
            collision_.add({{c.x - 0.32f, 0.0f, c.z - 0.32f}, {c.x + 0.32f, 1.95f, c.z + 0.32f}});
        }
        hasPanel_ = true;

        // The padlocked cabinet that holds the spare fuse.
        {
            glm::vec2 side(-panel_.normal.z, panel_.normal.x);
            const glm::vec2 dirs[2] = {side, glm::vec2(-side.x, -side.y)};
            glm::vec3 cpos = panel_.position + glm::vec3(side.x, 0.0f, side.y) * 1.3f;
            bool ok = false;
            for (int d = 0; d < 2 && !ok; d++) {
                for (int k = 1; k <= 4 && !ok; k++) {
                    glm::vec3 p = panel_.position + glm::vec3(dirs[d].x, 0.0f, dirs[d].y) * (1.3f * (float)k);
                    if (!clearSpot(p.x, p.z, 0.4f)) continue;
                    cpos = p;
                    ok = true;
                }
            }
            if (!ok) {
                // Last resort: the corner of the room furthest from the panel,
                // so it never stands between the player and the panel.
                const glm::vec3 corners[4] = {glm::vec3(mr.x0 + 0.8f, 0.0f, mr.z0 + 0.8f),
                                              glm::vec3(mr.x1 - 0.8f, 0.0f, mr.z0 + 0.8f),
                                              glm::vec3(mr.x0 + 0.8f, 0.0f, mr.z1 - 0.8f),
                                              glm::vec3(mr.x1 - 0.8f, 0.0f, mr.z1 - 0.8f)};
                float best = -1.0f;
                for (const glm::vec3& c : corners) {
                    float d = glm::length(glm::vec2(c.x - panel_.position.x, c.z - panel_.position.z));
                    if (d > best && clearSpot(c.x, c.z, 0.4f)) {
                        best = d;
                        cpos = c;
                    }
                }
            }
            Inspectable cab;
            cab.position = glm::vec3(cpos.x, 0.0f, cpos.z);
            glm::vec2 cf(panel_.position.x - cpos.x, panel_.position.z - cpos.z);
            if (glm::length(cf) < 0.2f) cf = glm::vec2(1.0f, 0.0f);
            cf = glm::normalize(cf);
            cab.normal = glm::vec3(cf.x, 0.0f, cf.y);
            cab.prompt = "OPEN CABINET";
            cab.title = "SUPPLY CABINET";
            cab.locked = true;
            cab.requiresItem = (int)ItemKind::Key;
            cab.grantsItem = (int)ItemKind::Fuse;
            cab.lockedBody =
                "A steel supply cabinet, padlocked through the handle.\n\n"
                "The lock is cheap and the hasp is bent. It would open with the right key.";
            cab.body =
                "The padlock comes away in your hand.\n\n"
                "Inside: a coil of wire, three dead ballasts, and a ceramic cartridge fuse\n"
                "in a cardboard sleeve. You take the fuse.";
            cab.collisionIndex = (int)collision_.boxes().size();
            {
                glm::vec3 c = cab.position + cab.normal * 0.16f;
                collision_.add({{c.x - 0.3f, 0.0f, c.z - 0.3f}, {c.x + 0.3f, 1.32f, c.z + 0.3f}});
            }
            panelCabinet = cab;
            havePanelCabinet = true;
        }

        // The note that carries the answer, on the wall of the same room.
        {
            auto wallOpenAt = [&](float fixed, bool alongXWall, float centre, float halfW) {
                for (const WallRun& w : layout_.walls) {
                    if (w.alongX != alongXWall) continue;
                    if (std::fabs(w.fixed - fixed) > 0.25f) continue;
                    for (const ::Opening& o : w.openings)
                        if (centre + halfW > o.a && centre - halfW < o.b) return true;
                }
                return false;
            };
            float noteZ = mcz;
            for (int k = 0; k < 6 && wallOpenAt(mr.x0, false, noteZ, 0.5f); k++)
                noteZ = mcz + (float)(k + 1) * 0.9f * ((k % 2) ? 1.0f : -1.0f);
            noteZ = std::max(mr.z0 + 0.5f, std::min(mr.z1 - 0.5f, noteZ));
            char body[640];
            std::snprintf(body, sizeof(body),
                          "THIS WING IS ON ITS OWN LEG.\n\n"
                          "CIRCUIT %d AND CIRCUIT %d ARE THE ONLY ONES HOLDING.\n"
                          "PUT ANYTHING ELSE UP AND THE MAIN DROPS THE WHOLE WING.\n\n"
                          "SPARE FUSE IS IN THE LOCKED CABINET. THE KEY WENT WITH\n"
                          "THE LAST SHIFT.\n"
                          "- M.",
                          c1 + 1, c2 + 1);
            Inspectable note;
            note.position = glm::vec3(mr.x0 + 0.14f, 1.45f, noteZ);
            note.normal = glm::vec3(1.0f, 0.0f, 0.0f);
            note.prompt = "READ NOTE";
            note.title = "PANEL LOG";
            note.body = body;
            note.collisionIndex = (int)collision_.boxes().size();
            collision_.add({{note.position.x - 0.03f, note.position.y - 0.16f, note.position.z - 0.12f},
                            {note.position.x + 0.03f, note.position.y + 0.16f, note.position.z + 0.12f}});
            panelNote = note;
            havePanelNote = true;
        }

        // Loose items, one per room, all on the floor where they can be seen.
        auto addItem = [&](ItemKind kind, const char* name, const char* desc, const glm::vec3& pos) {
            Item it;
            it.kind = kind;
            it.name = name;
            it.description = desc;
            it.position = pos;
            items_.push_back(it);
        };
        addItem(ItemKind::Screwdriver, "FLATHEAD SCREWDRIVER",
                "A worn flathead. The panel cover is held on by two of these.",
                panel_.position + panel_.normal * 1.0f + glm::vec3(0.0f, 0.055f, 0.0f));
        {
            const RoomRect& kr = layout_.rooms[keyRoom];
            addItem(ItemKind::Key, "BRASS KEY",
                    "A small brass key on a wire ring. It would fit a cheap cabinet lock.",
                    glm::vec3(kr.x0 + 0.9f, 0.055f, kr.z0 + 0.9f));
            const RoomRect& b1 = layout_.rooms[batteryRoomA];
            addItem(ItemKind::Battery, "BATTERY",
                    "A part-used cell. The flashlight takes these.",
                    glm::vec3(b1.x1 - 0.9f, 0.055f, b1.z0 + 0.9f));
            const RoomRect& b2 = layout_.rooms[batteryRoomB];
            addItem(ItemKind::Battery, "BATTERY",
                    "A part-used cell. The flashlight takes these.",
                    glm::vec3(b2.x0 + 0.9f, 0.055f, b2.z1 - 0.9f));
        }

        // Everything near the maintenance room loses its lights with the circuit.
        {
            const RoomRect& sr = layout_.rooms[layout_.spawnRoom];
            int dead = 0;
            for (Fixture& f : fixtures_) {
                bool inSpawn = f.position.x > sr.x0 - 1.5f && f.position.x < sr.x1 + 1.5f &&
                               f.position.z > sr.z0 - 1.5f && f.position.z < sr.z1 + 1.5f;
                float d = glm::length(glm::vec2(f.position.x - mcx, f.position.z - mcz));
                // Only the maintenance room and the corridor outside it go dark.
                // Canonical Level 0 is evenly lit; a whole unlit wing reads as a
                // bug, not as atmosphere.
                if (inSpawn || d > 9.5f) continue;
                f.zone = 1;
                f.state = 3;
                f.baseIntensity = 0.10f;
                f.current = 0.08f;
                dead++;
            }
            LOG_INFO("panel: wired for circuits %d and %d, %d fixtures on the dead zone, %zu items placed",
                     c1 + 1, c2 + 1, dead, items_.size());
        }
    }
    {
        int counts[4] = {0, 0, 0, 0};
        for (const Fixture& f : fixtures_) counts[std::max(0, std::min(3, f.state))]++;
        LOG_INFO("fixtures: %d steady, %d flicker, %d dim, %d dead", counts[0], counts[1], counts[2], counts[3]);
    }

    doors_.clear();
    idx = 0;
    for (const WallRun& w : layout_.walls) {
        for (const ::Opening& o : w.openings) {
            idx++;
            if (hash01(seed * 131 + idx * 17) > 0.38f) continue;
            Door d;
            d.width = o.b - o.a;
            d.height = 2.15f;
            if (w.alongX) {
                d.hinge = glm::vec3(o.a, 0.0f, w.fixed);
                d.baseAngle = 0.0f;
            } else {
                d.hinge = glm::vec3(w.fixed, 0.0f, o.a);
                d.baseAngle = glm::radians(-90.0f);
            }
            d.angle = d.baseAngle;
            d.targetAngle = d.baseAngle;
            d.openSign = (hash01(seed + idx) > 0.5f) ? 1.0f : -1.0f;
            d.name = "DOOR";
            d.collisionIndex = (int)collision_.boxes().size();
            collision_.add({{d.hinge.x - 0.06f, 0.0f, d.hinge.z - 0.06f},
                            {d.hinge.x + 0.06f, d.height, d.hinge.z + 0.06f}});
            updateDoorCollision(d);
            doors_.push_back(d);
        }
    }

    inspectables_.clear();
    if (havePanelCabinet) inspectables_.push_back(panelCabinet);
    if (havePanelNote) inspectables_.push_back(panelNote);
    auto addNote = [&](const RoomRect& r, const char* title, const char* body) {
        Inspectable note;
        note.position = glm::vec3(r.x0 + 0.14f, 1.45f, (r.z0 + r.z1) * 0.5f);
        note.normal = glm::vec3(1.0f, 0.0f, 0.0f);
        note.prompt = "READ NOTE";
        note.title = title;
        note.body = body;
        note.collisionIndex = (int)collision_.boxes().size();
        collision_.add({{note.position.x - 0.03f, note.position.y - 0.16f, note.position.z - 0.12f},
                        {note.position.x + 0.03f, note.position.y + 0.16f, note.position.z + 0.12f}});
        inspectables_.push_back(note);
    };
    addNote(layout_.rooms[layout_.spawnRoom], "MAINTENANCE NOTE",
            "PANEL 4 KEEPS TRIPPING. DO NOT RESET IT.\n\nWe are not the ones turning the lights off.");
    addNote(layout_.rooms[layout_.exitRoom], "STAFF NOTICE",
            "If you can hear the buzzing stop, stand still and count to ten.");

    // Visible exit marker on the exit room's wall, facing into the room.
    {
        const RoomRect& er = layout_.rooms[layout_.exitRoom];
        exitMarkerPos_ = glm::vec3(er.x0 + 0.16f, 2.42f, (er.z0 + er.z1) * 0.5f);
        exitMarkerYaw_ = 1.5707963f;
        hasExitMarker_ = true;

        Inspectable exitNote;
        exitNote.position = glm::vec3(er.x0 + 0.16f, 1.5f, (er.z0 + er.z1) * 0.5f + 0.9f);
        exitNote.normal = glm::vec3(1.0f, 0.0f, 0.0f);
        exitNote.prompt = "EXAMINE EXIT";
        exitNote.title = "LEVEL 0 EXIT";
        exitNote.body =
            "A service door, propped open a hand's width.\n\n"
            "The sign above it is the only green thing in the building.\n"
            "Cold air comes through the gap, and it smells of rain.";
        exitNote.collisionIndex = (int)collision_.boxes().size();
        collision_.add({{exitNote.position.x - 0.03f, exitNote.position.y - 0.16f, exitNote.position.z - 0.12f},
                        {exitNote.position.x + 0.03f, exitNote.position.y + 0.16f, exitNote.position.z + 0.12f}});
        inspectables_.push_back(exitNote);
    }

    spawnPos_ = layout_.spawn;
    spawnYaw_ = layout_.spawnYaw;

    buildSharedMeshes();
    streamTiles(spawnPos_, false);
    LOG_INFO("procedural level: %s", layoutSummary(layout_).c_str());
    LOG_INFO("streaming: %zu tiles of %.0f m, build within %.0f m, unload beyond %.0f m", tiles_.size(),
             kTileSize, streamRadius_, unloadRadius_);
    return true;
}
