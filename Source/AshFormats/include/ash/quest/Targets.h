// Where a quest goes next, worked out from what moves it forward: dialogue results and scripts that call Journal.
// The journal itself names no place (spec/dialogue.md §3), so this is an inference (a remaster convenience); a
// hand-written override file corrects it where it goes wrong.
#pragma once

#include "ash/Export.h"
#include "ash/dialogue/Dialogue.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/quest/TargetFile.h"

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ash::quest {

enum class TargetKind {
    None,    // show nothing
    Actor,   // a person or creature, by base ID
    Object,  // an item or activator, by base ID
    Area,    // search a named place
};

struct Target {
    TargetKind kind = TargetKind::None;
    std::string id;  // lower-cased base ID, or the cell name for Area
};

// A reference in the world. Interiors have a lower-cased cell name; outdoors it is empty.
struct Place {
    std::string cell;
    std::array<float, 3> pos{};
};

class ASH_API Targets {
public:
    void build(const esm::WorldDatabase& db, const dialogue::DialogueDatabase& dialogue);
    // Lines of "quest stage actor|object <id>", "quest stage area <cell name>" or "quest stage none"; # comments.
    // Quote IDs with spaces. Several lines for one stage are tried in order, skipping actors who are dead.
    // Returns the number of lines understood.
    int addOverrides(std::string_view text);

    // Where to go from the quest's current stage. have(item) says whether the player carries it.
    Target next(std::string_view quest, int stage, const std::function<bool(const std::string&)>& have,
                const std::function<bool(const std::string&)>& dead = {}) const;
    // The first place a base object stands, preferring a lone placement.
    std::optional<Place> locate(std::string_view id) const;
    // Every place a base object stands.
    const std::vector<Place>& placements(std::string_view id) const;
    // Where a target of a quest target file is: one or more places, the best of which is for the caller to choose (the
    // nearest, or the one a route leads to). A radius above 0 means an area outdoors around the one place.
    struct Spot {
        std::vector<Place> places;
        float radius = 0;
    };
    Spot spot(const Goal& goal) const;
    // Where to head for to get from one cell to a place in another: the place itself when both are in the same cell
    // (or both outdoors), else the door to take. Cells are lower-cased interior names, empty outdoors.
    std::optional<Place> route(std::string_view from, const Place& to) const;

private:
    struct Advance {
        int stage = 0;
        bool fromDialogue = false;
        Target who;
        std::string needs;  // an item the speaker asks for, or empty
    };
    struct Door {
        std::array<float, 3> pos{};
        std::string to;  // destination cell, empty outdoors
        std::array<float, 3> arrive{};
    };
    std::map<std::string, std::vector<Advance>> advances_;
    std::map<std::string, std::map<int, std::vector<Target>>> overrides_;
    std::map<std::string, std::vector<Place>> places_;
    std::map<std::string, std::vector<Door>> doors_;  // by the cell the door is in
    struct Outdoor {
        std::string name, region;  // lower-cased
        int x = 0, y = 0;
    };
    std::vector<Outdoor> outdoors_;
};

// The quest stages a script or result fragment sets: every "Journal <quest> <index>" in it.
ASH_API std::vector<std::pair<std::string, int>> journalCalls(std::string_view source);

}  // namespace ash::quest
