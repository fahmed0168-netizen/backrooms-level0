#pragma once
#include "Generator.h"
#include <glm/glm.hpp>

// Endless Level 0: the world is a grid of square cells, each generated on its
// own from (world seed, cell x, cell z). Nothing is stored: walk back and the
// same cell comes out the same. Cells share their edge walls, and the doorway
// in a shared edge is derived from the edge itself, so both sides always cut
// the same hole and there is no seam the player can be trapped behind.
namespace world {

constexpr float kCellSize = 24.0f;

// Doorway on the edge between cell (cx,cz) and its neighbour. The value only
// depends on the edge, never on which side asks for it.
float edgeGate(int seed, int cx, int cz, int side);   // side 0=-Z 1=+Z 2=-X 3=+X

// Builds one cell as a self-contained layout in cell-local coordinates, with
// its origin at the cell's -X/-Z corner.
bool generateCell(int seed, int cx, int cz, Layout& out, std::string* reason = nullptr);

// Test helper: do two neighbouring cells agree on the doorway in the edge they
// share, and does a block of cells stay connected through them?
bool auditCells(int seed, int radius, std::string* why = nullptr);

// Flood fill across a block of cells over their real wall runs: proves the
// streamed world cannot seal the player in, and that every cell is reachable
// from every other one through the shared doorways.
bool auditCellsWalkable(int seed, int radius, std::string* why = nullptr);

} // namespace world
