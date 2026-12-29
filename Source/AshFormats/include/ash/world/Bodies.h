// What becomes of the dead (spec/world.md §1): who comes back, whose body goes, and whose stays for good.
#pragma once

#include "ash/Export.h"
#include "ash/dialogue/Dialogue.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/items/Items.h"

#include <set>
#include <string>

namespace ash::world {

enum class Fate : uint8_t {
    Returns,  // alive again after fCorpseRespawnDelay hours; the old body goes then
    Goes,     // the body goes after fCorpseClearDelay hours, and nobody comes
    Stays     // the body lies there for good
};

// The record header's "corpses persist" mark (O: on the dead laid out by the data and on creatures made for one quest).
constexpr uint32_t kCorpsePersists = 0x400;

// Lower-cased ids of the people and creatures that a script, or the result of a line, names anywhere.
ASH_API std::set<std::string> namedActors(const esm::WorldDatabase& db, const dialogue::DialogueDatabase* dialogue);

// The record's own respawn mark: 0x4 for a person, 0x2 for a creature (I).
ASH_API bool respawns(const esm::BaseObject& who);
ASH_API Fate fateOf(const esm::BaseObject& who, bool fromList, const std::set<std::string>& named);

// Something is held that the record of the holder cannot have given: the player, a trade or a script put it there.
ASH_API bool holdsForeign(const esm::WorldDatabase& db, const esm::BaseObject& holder, const items::Inventory& held);
// Something is held that may still be wanted: an item of a quest (quest::questItems), one with a script, or a key.
ASH_API bool holdsWanted(const esm::WorldDatabase& db, const items::Inventory& held, const std::set<std::string>& questItems);

}  // namespace ash::world
