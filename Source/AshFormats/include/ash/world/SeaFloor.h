// The sea floor where the data has no land (spec/world.md): it goes on from the edge of the land there is and falls off to a plain.
#pragma once

#include "ash/Export.h"

#include "ash/esm/WorldRecords.h"

namespace ash::esm { class WorldDatabase; }

namespace ash::world {

class LandEdges;

constexpr float kSeaFloor = -2048.f;                       // units: how deep it is far from any land
constexpr float kSeaFloorSlope = 1.25f * esm::kCellSize;   // over how far it gets there

// A square of floor for a cell without land, made as if it were stored: heights only. Its edge meets the land beside it vertex for
// vertex, and squares of floor meet each other. Any thread: it only reads the records.
// With edges: beyond land that is cut off it is no floor but goes on as rolling country, for kBeyondCells or so, and only then goes down to the sea.
ASH_API esm::Land seaFloor(const esm::WorldDatabase& db, int cellX, int cellY, const LandEdges* edges = nullptr);

}  // namespace ash::world
