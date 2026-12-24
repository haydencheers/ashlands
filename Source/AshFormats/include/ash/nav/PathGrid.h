// Pathgrids (PGRD) and finding a way over them. Positions are in game units, world coordinates.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "ash/Export.h"

namespace ash::esm {
struct Record;
class WorldDatabase;
}  // namespace ash::esm

namespace ash::nav {

using Point = std::array<float, 3>;

struct PathGrid {
    int32_t gridX = 0, gridY = 0;
    std::string cell;                       // NAME
    std::vector<Point> points;              // as stored: cell-local outdoors, absolute indoors
    std::vector<std::vector<uint32_t>> links;
};

ASH_API bool decodePathGrid(const esm::Record& r, PathGrid& out);

// A walkable graph: one interior's grid, or the grids around a stretch of the outdoors joined at cell borders.
struct ASH_API Graph {
    std::vector<Point> points;
    std::vector<std::vector<uint32_t>> links;

    void add(const PathGrid& g, float offsetX, float offsetY);
    // Links the closest points of neighbouring grids (original grids stop at their cell's edge).
    void join(float maxDistance = 1500.f);
    // Waypoints from `from` to `to`, ending with `to`. Empty when there is no way over the graph.
    std::vector<Point> path(const Point& from, const Point& to) const;

private:
    std::vector<uint32_t> part_;   // which grid each point came from
    uint32_t parts_ = 0;
};

// The graph for an interior cell (by name), or, with an empty name, for the outdoor cells from around `from` to
// around `to`.
ASH_API Graph graphFor(const esm::WorldDatabase& db, const std::string& interior, const Point& from, const Point& to);

}  // namespace ash::nav
