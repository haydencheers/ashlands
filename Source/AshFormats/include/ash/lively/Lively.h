// Ashlands plugins that add living things by rule (docs/plugin-lively-world.md): reading plugin.json, choosing where
// in an outdoor cell something may stand, rolling who stands there, and the text a save keeps of it. No engine here.
#pragma once

#include "ash/Export.h"
#include "ash/items/Items.h"
#include "ash/nav/PathGrid.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ash::esm { class WorldDatabase; class GroundQuery; struct BaseObject; }
namespace ash::quest { class TargetFiles; class Targets; }

namespace ash::lively {

constexpr int kPluginFormat = 1;
constexpr float kMetre = 1.f / 0.0132f;  // original units in a metre (docs/units.md)
constexpr int kMostInGroup = 8, kMostPerCell = 8;

struct Range { int least = 0, most = 0; };

// Metres kept free around each of these.
struct Clear { float doors = 40, towns = 80, people = 25, player = 60, quests = 50; };

struct Enemies {
    std::string id;
    std::vector<std::string> regions;                    // lower case
    std::string list;                                    // a levelled creature list, or
    std::vector<std::pair<std::string, int>> creatures;  // creatures with their shares
    Range perCell{0, 1}, group{1, 1};
    float from = 0, to = 24;             // hours; from > to passes midnight
    std::vector<std::string> weather;    // empty: any
    Clear clear;
    float returnsAfterDays = 3;
};

struct Plugin {
    std::string id, name, version;
    std::vector<Enemies> enemies;
    std::vector<std::string> notes;  // what was left out, and why
};

// False, with the reason, if nothing of it can be used. An entry with anything wrong in it is left out with a note.
ASH_API bool readPlugin(std::string_view json, Plugin& out, std::string& err);
// Leaves out entries that name what the loaded game does not have.
ASH_API void dropUnknown(const esm::WorldDatabase& db, Plugin& plugin);
// Is this the entry's time and weather? Weather by the game's index (0 clear ... 9 blizzard).
ASH_API bool isTime(const Enemies& e, float hour, int weather);

// Creatures that cannot get in the way of a quest or stand on land: no script of their own, not essential, no fish.
ASH_API bool mayBeAdded(const esm::BaseObject& b);
// Who comes, for a player of this level; empty if nobody fits. The list's own chance of nothing is not used: how many
// groups there are has been rolled already.
ASH_API std::string pick(const esm::WorldDatabase& db, const Enemies& e, int level, items::Rng& rng);

struct Circle { float x = 0, y = 0, radius = 0; };  // radius 0: as the entry keeps from quests
// Outdoor places that quest target files point at.
ASH_API std::vector<Circle> questPlaces(const quest::TargetFiles& files, const quest::Targets& places);

// The ground of one outdoor cell where an entry's beings may stand, as far as the records tell.
class ASH_API Ground {
public:
    Ground(const esm::WorldDatabase& db, int x, int y, const Enemies& e, const std::vector<Circle>& quests);
    ~Ground();
    Ground(const Ground&) = delete;
    Ground& operator=(const Ground&) = delete;
    // The height there if it is in this cell, dry, not steep, and clear of all that is to be kept clear of.
    std::optional<float> at(float x, float y) const;
    // Places to begin a group: the cell's path points, and points spread over the land (most cells have no path points).
    const std::vector<nav::Point>& points() const { return points_; }

private:
    int x_, y_;
    std::unique_ptr<esm::GroundQuery> land_;
    std::vector<Circle> keepOff_;
    std::vector<std::array<float, 4>> towns_;  // squares: west, south, east, north, already widened
    std::vector<nav::Point> points_;
};

struct Being {
    std::string creature;
    nav::Point at{};
    float yaw = 0;
};
struct Group {
    std::string entry;
    int share = 0;    // 0: there from "some" on; 1: only with "many"
    int number = 0;   // never used twice in a cell, so that a new group is not taken for a dead one
    std::vector<Being> beings;
};
// What a cell came up with, as a save keeps it.
struct Rolled {
    int shares = 0;   // how many shares have been rolled
    int next = 0;     // the next group's number
    std::vector<Group> groups;
};
ASH_API std::string toText(const Rolled& r);
ASH_API bool fromText(std::string_view text, Rolled& out);

// The game's own look at a spot (solid things, who can see it); may correct the height.
using Stands = std::function<bool(nav::Point&)>;
// One group of an entry, or none if there is no room: apart from those already there, its members near one another.
ASH_API std::optional<Group> rollGroup(const esm::WorldDatabase& db, const Enemies& e, const Ground& ground, int share, int level,
                                       items::Rng& rng, const Stands& stands, Rolled& into);
// All groups of an entry for one share.
ASH_API void rollShare(const esm::WorldDatabase& db, const Enemies& e, const Ground& ground, int share, int level, items::Rng& rng,
                       const Stands& stands, Rolled& into);

}  // namespace ash::lively
