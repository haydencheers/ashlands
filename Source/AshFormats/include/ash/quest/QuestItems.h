// The items a quest may still want, so that selling everything can ask first. The data has no such mark: this is worked
// out from the dialogue lines and scripts that take an item or need it to move a quest on (I, on the safe side).
#pragma once

#include "ash/Export.h"
#include "ash/dialogue/Dialogue.h"
#include "ash/esm/WorldDatabase.h"

#include <set>
#include <string>

namespace ash::quest {

// Lower-cased item ids: what a result takes from the player, what a line that moves a quest on asks for, what a script
// that moves a quest on names, and what carries such a script itself. Never gold.
ASH_API std::set<std::string> questItems(const esm::WorldDatabase& db, const dialogue::DialogueDatabase& dialogue);

}  // namespace ash::quest
