// Quest target files: where each journal entry sends the player, and when that is done. The format is described for
// authors in docs/quest-targets.md; this is its reader and its rules. Nothing here is seen by the game's own scripts.
#pragma once

#include "ash/Export.h"
#include "ash/dialogue/Dialogue.h"
#include "ash/esm/WorldDatabase.h"

#include <array>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace ash::quest {

constexpr int kTargetFormat = 1;

// IDs and names are lower-cased and in UTF-8, as everything read from the game's files.
enum class Test { Spoken, Dead, Carried, Given, Entered, Journal, Read };
struct Condition {
    Test test = Test::Spoken;
    std::string id;
    int number = 1;  // how many (dead, carried, given), or the journal index to reach
    int below = 0;   // journal: and the index is still under this; 0 for no limit
};

enum class Where { Actor, Object, Place, Region, Circle };
struct Goal {
    Where where = Where::Actor;
    std::string id;                  // empty for a circle
    std::array<float, 3> circle{};   // x, y, radius in the game's units
    std::vector<Condition> done;     // any of them; none: until the journal moves on
    bool speak = false;              // the errand is to speak with them; that they are dead only ends it
    bool cure = false;               // the same, but they are ill and are to be made well
};

struct Step {
    std::vector<Goal> targets;
    bool any = false;   // one finished target is enough
    std::string line;   // the goal in a few words (UTF-8), or empty
};

struct Entry {
    std::vector<Step> steps;  // in order; none: nothing to point at
    bool finishes = false;    // the quest counts as complete once the steps are done
    bool part = false;        // an end the journal marks is only that of a side errand, not of the quest it shares its title with
    std::string unsure;       // the author's doubt; for the checking tool
    std::string source;       // the file it came from
};

// What the game is asked. IDs are given lower-cased.
struct World {
    std::function<int(const std::string&)> dead, carried, journal;
    std::function<bool(const std::string&)> remembered;  // keys from Progress::remember, kept in the save
    std::string cell;     // name of the cell the player is in, empty in the nameless outdoors
    std::string speaker;  // whoever the player has just begun to speak to, empty otherwise
    std::string book;     // what they have just opened to read, empty otherwise
};

struct Progress {
    const Entry* entry = nullptr;        // null: no file covers it (use the guess, ash/quest/Targets.h)
    const Step* step = nullptr;          // the current one; null once all are done
    std::vector<const Goal*> targets;    // what to show now; may be empty while the step is still open
    bool finished = false;               // our own rules call the quest complete
    std::vector<std::string> remember;   // new keys for the game to keep
};

class ASH_API TargetFiles {
public:
    // Adds one file. Call in order of priority, lowest first: per quest and entry the last one added is used. What is
    // wrong is told to report and left out. False if the whole file was refused.
    using Report = std::vector<std::string>;
    bool add(std::string_view json, const std::string& source, Report& report);
    // Leaves out entries that name things the loaded game does not have, so that a file of lower priority (or the
    // guess) takes over. Entries of quests that are not loaded go without a word. Returns how many entries remain.
    int dropUnknown(const esm::WorldDatabase& db, const dialogue::DialogueDatabase& dialogue, Report& report);

    const Entry* find(std::string_view quest, int index) const;
    Progress progress(std::string_view quest, int index, const World& world) const;
    // quest -> index -> entries, best last.
    const std::map<std::string, std::map<int, std::vector<Entry>>>& all() const { return entries_; }

private:
    std::map<std::string, std::map<int, std::vector<Entry>>> entries_;
};

// Does the player's cell count as this place? As the game's GetPCCell: the name begins with it, in any letter case.
ASH_API bool inPlace(std::string_view cell, std::string_view place);
// Is this cell part of the named place? The name itself, or that name followed by a comma and more.
ASH_API bool partOfPlace(std::string_view cell, std::string_view place);

}  // namespace ash::quest
