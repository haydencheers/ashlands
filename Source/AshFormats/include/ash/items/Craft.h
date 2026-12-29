// Working on things: mending, putting charge back, and traps (spec/rules.md 14). The rules are our own (I).
#pragma once

#include "ash/Export.h"

#include <cstdint>

namespace ash::items {

// Per cent. fatigue: how rested, 0 to 1.
ASH_API int32_t mendChance(int32_t armorer, int32_t strength, int32_t luck, float fatigue);
ASH_API int32_t rechargeChance(int32_t enchant, int32_t intelligence, int32_t luck);
// How good somebody is with locks and traps: a tool's quality times this is the hardest it deals with.
ASH_API float securityPower(int32_t security, int32_t agility, int32_t luck);
// Whether somebody that good sees that a thing is trapped, by what the trap's spell costs.
ASH_API bool noticesTrap(float power, int32_t spellCost);

}  // namespace ash::items
