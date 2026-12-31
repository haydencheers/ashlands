// Where a plugin's country is cut off in the middle of dry land, and what is taken to lie beyond (spec/world.md). The original's own land ends in
// the sea everywhere and has no such edge.
#pragma once

#include <functional>
#include <map>
#include <utility>
#include <vector>

#include "ash/Export.h"

#include "ash/esm/WorldDatabase.h"

namespace ash::world {

constexpr float kDryEdge = 160.f;   // units above the sea: an edge whose ground is higher somewhere is cut land, else a beach
constexpr int kBeyondCells = 3;     // so far the ground goes on

// A cell that is not in the data and whose ground is made up, after that of the nearest cell that is cut.
struct Beyond {
    int x = 0, y = 0;
};
// A piece of ground (16 x 16 to a cell) to look like.
struct GroundLike {
    int x = 0, y = 0;    // the cell
    int tx = 0, ty = 0;  // the piece in it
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
    // What the ground of a cell beyond is made of, by piece. Beside the cut as on the other side of it; further out only the two commonest kinds of the
    // land near by: what was painted for rocks and houses would be a patchwork without them.
    GroundLike ground(int x, int y, int tx, int ty) const;
    bool none() const { return cuts_.empty(); }
    // From a point to the nearest cut (units), no more than most; which one, or null.
    float distance(float x, float y, float most, const Cut** which = nullptr) const;

private:
    std::vector<Cut> cuts_;
    std::map<std::pair<int, int>, std::vector<int>> cutsOf_;  // by the cell with the land
    std::map<std::pair<int, int>, Beyond> beyond_;
    struct Common { int tx[2], ty[2]; };  // where in a cut cell its commonest kinds of ground are
    std::map<std::pair<int, int>, Common> common_;
};

// The ground of every cell beyond, made once: what one walks on, sees from afar and has on the map is the same.
class ASH_API MadeLand {
public:
    using Each = std::function<void(int count, const std::function<void(int)>& one)>;  // does all, in any order, on as many threads as it likes
    MadeLand() = default;
    MadeLand(const esm::WorldDatabase& db, const Each& each);
    const LandEdges& edges() const { return edges_; }
    const esm::MergedLand* land(int x, int y) const;  // null: not made up. Heights and colours; the kinds of ground are edges().ground()
    const std::map<std::pair<int, int>, esm::MergedLand>& all() const { return lands_; }

private:
    LandEdges edges_;
    std::map<std::pair<int, int>, esm::MergedLand> lands_;
};

}  // namespace ash::world
