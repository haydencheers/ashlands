// Crime and punishment numbers from GMSTs (spec/rules.md §6).
#pragma once

#include "ash/Export.h"

#include <cstdint>

#include "ash/combat/Combat.h"

namespace ash::combat {

enum class Crime : uint8_t { Trespass, Pickpocket, Theft, Assault, Murder };

// Bounty for one crime: iCrimeTresspass, iCrimePickPocket, theft = stolen value x fCrimeStealing (at least 1, I),
// iCrimeAttack, iCrimeKilling.
ASH_API int32_t bounty(const esm::WorldDatabase& db, Crime c, int32_t stolenValue = 0);
// Gold to pay a guard: the bounty (I).
ASH_API int32_t fine(const esm::WorldDatabase& db, int32_t bounty);
// Days in prison for a bounty: ceil(bounty / iDaysinPrisonMod), at least 1 for any bounty (I); 0 for none.
ASH_API int32_t jailDays(const esm::WorldDatabase& db, int32_t bounty);
// Whether a witness reports a crime: NPCs with AIDT alarm >= kWitnessAlarm; creatures never (I).
constexpr int32_t kWitnessAlarm = 50;
ASH_API bool witnessReports(const Stats& witness);

// Sneaking (Remastered, spec/rules.md): how close, in Unreal cm, someone must be to notice a sneaking player they
// could see. Better sneaking shrinks it; so do being behind them and keeping still.
// By light, 0 to 1 (ours, docs/plan-new-play.md): the share of that range. A little under half in the dark, a fifth more in full light.
ASH_API float noticeLight(float light);
// How far a step is heard, cm: creeping, walking or running; armour 0 (none or light) to 1 (all heavy).
ASH_API float stepReach(int32_t sneak, bool creeps, bool runs, float armour);
ASH_API float noticeRange(int32_t sneak, int32_t agility, bool behind, bool moving, int32_t watcherSneak = 50);
// Whether a pocket can be picked of this: worth and weight against skill.
ASH_API bool canLift(int32_t sneak, int32_t agility, int32_t value, float weight);

}  // namespace ash::combat
