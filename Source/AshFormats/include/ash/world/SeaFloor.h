// The sea floor where the data has no land (spec/world.md): it goes on from the edge of the land there is and falls off to a plain.
#pragma once

#include "ash/Export.h"

#include "ash/esm/WorldRecords.h"

namespace ash::esm { class WorldDatabase; }

namespace ash::world {

constexpr float kSeaFloor = -2048.f;                       // units: how deep it is far from any land
constexpr float kSeaFloorSlope = 1.25f * esm::kCellSize;   // over how far it gets there

// A square of floor for a cell without land, made as if it were stored: heights only. Its edge meets the land beside it vertex for
// vertex, and squares of floor meet each other. Any thread: it only reads the records.
ASH_API esm::Land seaFloor(const esm::WorldDatabase& db, int cellX, int cellY);

}  // namespace ash::world
