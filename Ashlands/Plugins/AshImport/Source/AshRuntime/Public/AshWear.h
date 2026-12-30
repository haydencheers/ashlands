// Condition of weapons and armour (Remastered rules, I). Kept per kind of item, not per copy. Worn gear is weaker but
// never useless: half strength at no condition. A repair hammer mends the worst of it.
#pragma once

#include "CoreMinimal.h"

class UGameInstance;

class UAshReferenceComponent;

namespace AshWear
{
ASHRUNTIME_API float Factor(UGameInstance* GI, const FString& ItemId);    // 1 as new .. 0.5 broken
ASHRUNTIME_API float Condition(UGameInstance* GI, const FString& ItemId); // 1 .. 0; 1 for things that do not wear
ASHRUNTIME_API void Damage(UGameInstance* GI, const FString& ItemId, float Amount);  // a thing the player has: it becomes one of its own, and is of no use once broken
// The same for what somebody else has; returns the ID it goes by from now on.
ASHRUNTIME_API FString DamageTheirs(UGameInstance* GI, const UAshReferenceComponent* Whose, const FString& ItemId, float Amount);
ASHRUNTIME_API float MendsTo(UGameInstance* GI);  // how whole the player can make a thing: 1, or more with practice (AshPerks)
ASHRUNTIME_API bool Mends(UGameInstance* GI, const FString& ItemId);  // a weapon or armour: what a smith can put right
// Picks, probes and hammers: how many uses this one has left. False if it is none of them.
ASHRUNTIME_API bool Uses(UGameInstance* GI, const FString& ItemId, int32& Left, int32& Most);
// Takes one use from a tool of the player's, which becomes a thing of its own. Its ID from now on; empty if that was the last.
ASHRUNTIME_API FString Spend(UGameInstance* GI, const FString& ItemId);
// Uses a hammer on the most worn thing carried; false with a message if there is nothing to mend. It can fail (spec/rules.md 14).
// Target: the item to mend; empty takes the most worn. HammerId becomes that of the one hammer in use.
ASHRUNTIME_API bool Repair(UGameInstance* GI, FString& HammerId, const FString& Target = FString());
}
