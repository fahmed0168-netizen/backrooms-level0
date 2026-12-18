#pragma once
#include "../Physics/Collision.h"
#include "../Renderer/Renderer.h"
#include "../Graphics/ProceduralTextures.h"
#include "GeometryBuilder.h"
#include "Generator.h"
#include <glm/glm.hpp>
#include <string>
#include <vector>

// One fluorescent ceiling fixture with its own behaviour.
struct Fixture {
    glm::vec3 position{0.0f};
    glm::vec3 color{1.0f, 0.94f, 0.80f};
    float baseIntensity = 1.0f;
    float range = 8.0f;
    int   state = 0;          // 0 steady, 1 flicker, 2 dim, 3 dead
    float phase = 0.0f;
    float current = 1.0f;     // smoothed intensity, 0..1
    float buzzTone = 0.0f;    // 0..1, how audible this fixture is (phase 6)
};

struct Door {
    glm::vec3 hinge{0.0f};
    float width = 1.0f;
    float height = 2.1f;
    float thickness = 0.05f;
    float baseAngle = 0.0f;    // radians, panel direction when closed
    float angle = 0.0f;        // radians, current
    float targetAngle = 0.0f;
    float openSign = 1.0f;     // which way it swings
    bool open = false;
    bool locked = false;
    int collisionIndex = -1;
    std::string name;
};

struct Inspectable {
    glm::vec3 position{0.0f};
    glm::vec3 normal{0.0f, 0.0f, 1.0f};
    std::string prompt;
    std::string title;
    std::string body;
    int collisionIndex = -1;
    bool read = false;
};

class Level {
public:
    bool build(const MaterialLibrary& materials, int seed);            // fixed test layout
    bool buildProcedural(const MaterialLibrary& materials, int seed);   // phase 3 generator
    bool isProcedural() const { return procedural_; }
    const Layout& layout() const { return layout_; }
    void destroy();

    void update(float dt, float time, const glm::vec3& playerPos);
    void draw(Renderer& renderer, const MaterialLibrary& materials);

    CollisionWorld& collision() { return collision_; }
    const CollisionWorld& collision() const { return collision_; }
    const std::vector<Light>& lights() const { return lights_; }
    std::vector<Door>& doors() { return doors_; }
    std::vector<Inspectable>& inspectables() { return inspectables_; }
    std::vector<Fixture>& fixtures() { return fixtures_; }

    int surfaceAt(const glm::vec3& p) const { return layout_.surfaceAt(p.x, p.z); }
    glm::vec3 spawnPosition() const { return spawnPos_; }
    float spawnYaw() const { return spawnYaw_; }
    float ceilingHeight() const { return ceilingH_; }
    float seed() const { return (float)seed_; }
    const char* name() const { return "LEVEL 0 - THE LOBBY"; }

private:
    struct TileChunk {
        int ix = 0, iz = 0;
        int floorVariant = 0, ceilVariant = 0;
        float centerX = 0.0f, centerZ = 0.0f;
        bool built = false;
        GeometryBuilder wallA, wallB, wallC, floor, floorConcrete, ceiling, trim;
        Mesh meshWallA, meshWallB, meshWallC, meshFloor, meshFloorConcrete, meshCeiling, meshTrim;
    };
    void buildSharedMeshes();   // door leaf, diffuser panel, note, hatch
    void buildTileGeometry(TileChunk& tile);
    void streamTiles(const glm::vec3& playerPos, bool buildAll);
    void addProceduralCollision();

    struct Opening { float a, b, top; };
    void wallX(GeometryBuilder& primary, GeometryBuilder& secondary, GeometryBuilder& trim,
               float x0, float x1, float z, float y0, float y1, std::vector<Opening> openings, bool collide);
    void wallZ(GeometryBuilder& primary, GeometryBuilder& secondary, GeometryBuilder& trim,
               float z0, float z1, float x, float y0, float y1, std::vector<Opening> openings, bool collide);
    void addFixture(GeometryBuilder& housing, float x, float z, int state, float seedOffset);
    void updateDoorCollision(Door& door);

    GeometryBuilder wallA_, wallB_, floor_, ceiling_, trim_, metal_, hatch_, housings_;
    Mesh wallAMesh_, wallBMesh_, floorMesh_, ceilingMesh_, trimMesh_, metalMesh_, hatchMesh_, housingMesh_;
    Mesh doorMesh_, doorHandleMesh_, diffuserMesh_, noteMesh_, exitSignMesh_;
    glm::vec3 exitMarkerPos_{0.0f};
    float exitMarkerYaw_ = 0.0f;
    bool hasExitMarker_ = false;

    std::vector<Fixture> fixtures_;
    std::vector<Light> lights_;
    std::vector<Door> doors_;
    std::vector<Inspectable> inspectables_;
    CollisionWorld collision_;

    std::vector<TileChunk> tiles_;
    Layout layout_;
    bool procedural_ = false;
    float streamRadius_ = 66.0f;
    float unloadRadius_ = 96.0f;

    glm::vec3 spawnPos_{0.0f, 0.0f, 0.0f};
    float spawnYaw_ = 0.0f;
    float ceilingH_ = 3.2f;
    int seed_ = 1;
};
