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

// ---- Locks one opens by hand (ours, docs/plan-new-play.md 3) ----
// Out of a hundred, as the published formula of the original has it; also what the hand has to go on. tired: 0.75 to 1.25.
// mult: the data's fPickLockMult (-1) or fTrapCostMult. 0 or less: hopeless.
ASH_API float lockChance(float power, float quality, float tired, float mult, float level);
struct LockFeel {
    float half = 0.f;     // how far to either side of the right place it still turns all the way, degrees
    float strain = 1.f;   // seconds of forcing until the pick slips
    bool atATouch = false;  // far below one's skill: nothing to play
};
ASH_API LockFeel lockFeel(float chance);
ASH_API float lockSpot(uint32_t seed);               // where a lock gives, -80 to 80 degrees: the same each time
ASH_API float lockGives(float off, float half);      // how far it turns, 0 to 1, with the pick so many degrees off

}  // namespace ash::items

