// Where a plugin's country is cut off in the middle of dry land, and what is taken to lie beyond (spec/world.md). The original's own land ends in
// the sea everywhere and has no such edge.
#pragma once

#include <map>
#include <utility>
#include <vector>

#include "ash/Export.h"

#include "ash/esm/WorldRecords.h"

namespace ash::esm { class WorldDatabase; }

namespace ash::world {

constexpr float kDryEdge = 160.f;   // units above the sea: an edge whose ground is higher somewhere is cut land, else a beach
constexpr int kBeyondCells = 3;     // so far the ground goes on

// A cell that is not in the data and whose ground is made up: it looks like that cell, seen in a mirror.
struct Beyond {
    int x = 0, y = 0;
    bool flipX = false, flipY = false;
};

class ASH_API LandEdges {
public:
    LandEdges() = default;
    explicit LandEdges(const esm::WorldDatabase& db);

    // An eighth of a side of a cell, with land on one side of it only. out: 0 east, 1 west, 2 north, 3 south.
    struct Cut {
        float x0, y0, x1, y1;
        int out;
    };
    const std::vector<Cut>& cuts() const { return cuts_; }
    const std::map<std::pair<int, int>, Beyond>& beyond() const { return beyond_; }
    const Beyond* beyond(int x, int y) const;
    bool none() const { return cuts_.empty(); }
    // From a point to the nearest cut (units), no more than most; which one, or null.
    float distance(float x, float y, float most, const Cut** which = nullptr) const;

private:
    std::vector<Cut> cuts_;
    std::map<std::pair<int, int>, std::vector<int>> cutsOf_;  // by the cell with the land
    std::map<std::pair<int, int>, Beyond> beyond_;
};

}  // namespace ash::world
