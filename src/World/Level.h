#pragma once
#include "../Physics/Collision.h"
#include "../Renderer/Renderer.h"
#include "../Graphics/ProceduralTextures.h"
#include "GeometryBuilder.h"
#include "Generator.h"
#include "InfiniteWorld.h"
#include <map>
#include <glm/glm.hpp>
#include <string>
#include <vector>

// One fluorescent ceiling fixture with its own behaviour.
struct Fixture {
    glm::vec3 position{0.0f};
    glm::vec3 color{0.98f, 0.97f, 0.74f};
    float baseIntensity = 1.0f;
    float range = 8.0f;
    int   state = 0;          // 0 steady, 1 flicker, 2 dim, 3 dead
    int   zone = 0;           // electrical circuit zone (0 = always live)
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
    // Locked containers (a padlocked cabinet, a screwed-shut box): the player
    // needs the matching item to open it, and opening it hands over the
    // contents. requiresItem/grantsItem are ItemKind values, -1 for none.
    int requiresItem = -1;
    int grantsItem = -1;
    bool locked = false;
    bool granted = false;
    std::string lockedBody;
};

enum class ItemKind { Fuse = 0, Battery = 1, Key = 2, Screwdriver = 3, Count = 4 };

// Something the player can pick up off the floor. Items are collected by
// walking over them, so they can never be lost behind a collision seam.
struct Item {
    glm::vec3 position{0.0f};
    ItemKind kind = ItemKind::Fuse;
    std::string name;
    std::string description;
    bool taken = false;
};

// A wall-mounted electrical panel. Its circuit is dark until the player opens
// the cover, fits a fuse and throws the correct breakers.
struct BreakerPanel {
    glm::vec3 position{0.0f};
    glm::vec3 normal{1.0f, 0.0f, 0.0f};
    int zone = 1;
    int mask = 0;             // breakers currently held ON (bit 0 = circuit 1)
    int requiredMask = 0;     // the combination the panel is wired for
    int circuits = 4;
    bool coverOpen = false;
    bool hasFuse = false;
    bool powered = false;
    bool tripped = false;
    float flashTimer = 0.0f;  // >0 right after a trip or a restore
    int collisionIndex = -1;
    std::string label = "MAIN PANEL";
};

    // Per-cell feature state, kept for the life of the run so a cell looks the
    // same when you walk back: which items you took, which notes you read,
    // whether the panel is up.
    struct CellState {
        int panelMask = 0;
        bool coverOpen = false, hasFuse = false, powered = false, tripped = false;
        bool cabinetLocked = true, cabinetGranted = false, noteRead = false;
        std::vector<char> itemTaken;
    };

class Level {
public:
    bool build(const MaterialLibrary& materials, int seed);            // fixed test layout
    bool buildProcedural(const MaterialLibrary& materials, int seed);   // phase 3 generator
    bool buildEndless(const MaterialLibrary& materials, int seed);      // endless streamed world
    bool isEndless() const { return endless_; }
    int loadedCells() const { return (int)cells_.size(); }
    void updateStreaming(const glm::vec3& playerPos, bool buildAll = false);
    bool exitPlaced() const { return exitPlaced_; }
    void saveActiveCellState();
    CellState& maintenanceState() {
        return cellStates_[cellKey((int)maintCell_.x, (int)maintCell_.y)];
    }
    // Rebuilds the interactive features of the loaded cells from their saved
    // state. Does not write anything back, so it can follow a restore.
    void refreshFeatureState() { rebuildEndlessCollision(); }
    long long cellsBuiltTotal() const { return cellsBuilt_; }
    bool cellsLoadedAt(int cx, int cz) const { return cells_.find(cellKey(cx, cz)) != cells_.end(); }
    void placeExitCell(int cx, int cz);
    glm::vec2 maintenanceCell() const { return maintCell_; }
    glm::vec2 exitCell() const { return exitCell_; }
    long long cellKey(int cx, int cz) const { return ((long long)cx << 32) ^ (unsigned)cz; }
    bool isMaintenanceCell(int cx, int cz) const;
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
    std::vector<Item>& items() { return items_; }
    const std::vector<Item>& items() const { return items_; }
    bool hasPanel() const { return hasPanel_; }
    BreakerPanel& panel() { return panel_; }
    const BreakerPanel& panel() const { return panel_; }
    // Switching power for a circuit zone: dark fixtures come back to life or
    // drop out together, which is what the electrical puzzle changes.
    void setZonePower(int zone, bool on);
    void throwMain();                 // evaluate the breaker combination
    // A distant figure for the encounter director: drawn only while it is meant
    // to be seen, and gone the moment the player looks away or gets close.
    void setFigure(const glm::vec3& pos, float yaw, float fade) {
        figurePos_ = pos;
        figureYaw_ = yaw;
        figureFade_ = fade;
    }
    int zoneFixtures(int zone) const;
    int litFixtures(int zone) const;

    int surfaceAt(const glm::vec3& p) const { return layout_.surfaceAt(p.x, p.z); }
    glm::vec3 spawnPosition() const { return spawnPos_; }
    float spawnYaw() const { return spawnYaw_; }
    float ceilingHeight() const { return ceilingH_; }
    void setStreamRadius(float r) { streamRadius_ = r; unloadRadius_ = r * 1.45f; }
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
    Mesh panelMesh_, panelLampMesh_, panelBreakerMesh_, cabinetMesh_;
    Mesh fuseMesh_, batteryMesh_, keyMesh_, driverMesh_, figureMesh_;
    glm::vec3 figurePos_{0.0f};
    float figureYaw_ = 0.0f;
    float figureFade_ = 0.0f;
    std::vector<Item> items_;
    BreakerPanel panel_;
    bool hasPanel_ = false;
    glm::vec3 exitMarkerPos_{0.0f};
    float exitMarkerYaw_ = 0.0f;
    bool hasExitMarker_ = false;

    std::vector<Fixture> fixtures_;
    std::vector<Light> lights_;
    std::vector<Door> doors_;
    std::vector<Inspectable> inspectables_;
    CollisionWorld collision_;

    // Endless world: one chunk per 24 m cell, generated on demand and freed
    // when the player is far enough away.
    struct CellChunk {
        int cx = 0, cz = 0;
        Layout layout;
        GeometryBuilder wall[4], floor, ceiling, trim;
        Mesh meshWall[4], meshFloor, meshCeiling, meshTrim;
        std::vector<Fixture> fixtures;
    };
    void buildCell(CellChunk& cell, int seed);
    void rebuildCellFeatures();
    void destroyCell(CellChunk& cell);
    void rebuildEndlessCollision();
    std::map<long long, CellChunk> cells_;
    std::map<long long, CellState> cellStates_;
    long long cellsBuilt_ = 0;
    glm::vec2 maintCell_{0.0f, 0.0f};
    glm::vec2 exitCell_{0.0f, 0.0f};
    bool exitPlaced_ = false;
    bool featuresDirty_ = true;
    glm::vec3 viewPos_{0.0f};
    bool endless_ = false;
    int cellRadius_ = 1;       // cells loaded around the player
    int cellKeepRadius_ = 2;   // cells kept before being freed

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
