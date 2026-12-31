// Where a quest goes next, worked out from what moves it forward: dialogue results and scripts that call Journal.
// The journal itself names no place (spec/dialogue.md §3), so this is an inference (a remaster convenience), used only
// where no quest target file (ash/quest/TargetFile.h) covers the entry. Also: where things stand, and the way there.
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
};

struct Target {
    TargetKind kind = TargetKind::None;
    std::string id;  // lower-cased base ID
};

// A reference in the world. Interiors have a lower-cased cell name; outdoors it is empty.
struct Place {
    std::string cell;
    std::array<float, 3> pos{};
    std::string home;  // the cell as written: the interior's name, or "x,y". With ref it names the reference
    uint32_t ref = 0;  // 0: a point, not a reference
};

class ASH_API Targets {
public:
    void build(const esm::WorldDatabase& db, const dialogue::DialogueDatabase& dialogue);
    // Where to go from the quest's current stage. have(item) says whether the player carries it.
    Target next(std::string_view quest, int stage, const std::function<bool(const std::string&)>& have) const;
    // What to ask this speaker about to move the quest on from its stage, quoted: "errand", or "errand" or "skull". Empty if speaking to them is
    // enough or the data does not say. done: the goal's own conditions, which may name another quest.
    std::string about(std::string_view speaker, std::string_view quest, int stage, const std::vector<Condition>& done) const;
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
    // Where no door leads (Mournhold, Sotha Sil, Mortrag Glacier), the person or thing whose answer or script takes the
    // player along stands for one.
    std::optional<Place> route(std::string_view from, const Place& to) const;
    // The same, every door that is as good a start: the nearest is for the caller to choose. A locked door counts as several, so that a
    // way round is preferred.
    const std::vector<Place>& starts(std::string_view from, const Place& to) const;

private:
    struct Advance {
        int stage = 0;
        bool fromDialogue = false;
        Target who;
        std::string needs;  // an item the speaker asks for, or empty
        std::string topic;  // what they have to be asked about; empty: a greeting will do
        struct Gate { std::string quest; dialogue::CompareOp op; double value; };
        std::vector<Gate> gates;  // the journal has to stand so for this answer
    };
    // What somebody answers only while a quest stands somewhere, whether or not it moves on with that.
    struct Answer { std::string topic; std::vector<Advance::Gate> gates; };
    std::map<std::string, std::vector<Answer>> answers_;
    struct Door {
        std::array<float, 3> pos{};
        std::string to;  // destination cell, empty outdoors
        std::array<float, 3> arrive{};
        bool locked = false;
    };
    static std::vector<Door> journeys(const esm::WorldDatabase& db, std::string_view source);  // where it takes the player
    std::map<std::string, std::vector<Advance>> advances_;
    std::map<std::string, std::vector<Place>> places_;
    std::map<std::string, std::vector<Door>> doors_;  // by the cell the door is in
    std::map<std::string, std::vector<Door>> passages_;  // the same for scripts that move the player
    mutable std::map<std::pair<std::string, std::string>, std::vector<Place>> routes_;  // from, to: worked out before
    std::vector<Place> search(const std::string& from, const std::string& to, bool passages) const;
    struct Outdoor {
        std::string name, region;  // lower-cased
        int x = 0, y = 0;
    };
    std::vector<Outdoor> outdoors_;
};

// The quest stages a script or result fragment sets: every "Journal <quest> <index>" in it.
ASH_API std::vector<std::pair<std::string, int>> journalCalls(std::string_view source);

}  // namespace ash::quest
