// Locks and traps on doors and containers. A carried key opens its lock. A lockpick opens a lock if the player's
// skill with it reaches the lock level, and a probe clears a trap the same way: no dice (Remastered rules, PLAN.md §5).
#pragma once

#include "CoreMinimal.h"

class UAshReferenceComponent;

namespace AshLocks
{
// Tries to open a locked thing with what the player carries. Says what happened; true when it is now unlocked.
ASHRUNTIME_API bool TryUnlock(UObject* Context, int32 LockLevel, const FString& KeyId, bool bOwned = false);
// The player goes to open a trapped thing: a probe that is good enough clears the trap first, and the thing stays shut this time
// (true). Else it goes off, at nobody if it is opened from afar by telekinesis. Either way the trap is spent.
ASHRUNTIME_API bool SpringTrap(UObject* Context, const UAshReferenceComponent* Ref, const FString& TrapSpell);
// What one who looks at it can tell of a lock: its level, and the key it wants where the player has it or cannot pick it.
ASHRUNTIME_API FString LockWords(UGameInstance* GI, int32 LockLevel, const FString& KeyId);
// What one who looks at it can tell of a trap: nothing if there is none, or none they would notice (spec/rules.md 14).
ASHRUNTIME_API FString TrapWords(UGameInstance* GI, const UAshReferenceComponent* Ref, const FString& TrapSpell);
}
