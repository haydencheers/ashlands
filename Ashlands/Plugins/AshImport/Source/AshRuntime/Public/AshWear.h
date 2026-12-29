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
// Uses a hammer on the most worn thing carried; false with a message if there is nothing to mend.
// Target: the item to mend; empty takes the most worn.
ASHRUNTIME_API bool Repair(UGameInstance* GI, const FString& HammerId, const FString& Target = FString());
}
