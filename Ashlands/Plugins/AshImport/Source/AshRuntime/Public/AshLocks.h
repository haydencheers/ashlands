// Locks and traps on doors and containers. A carried key opens its lock. A lockpick opens a lock if the player's
// skill with it reaches the lock level, and a probe clears a trap the same way: no dice (Remastered rules, PLAN.md §5).
#pragma once

#include "CoreMinimal.h"

class UAshReferenceComponent;

namespace AshLocks
{
// Tries to open a locked thing with what the player carries. Says what happened; true when it is now unlocked.
ASHRUNTIME_API bool TryUnlock(UObject* Context, int32 LockLevel, const FString& KeyId, bool bOwned = false);
// The player touches a trapped thing: disarmed with a probe, or else it goes off. Either way the trap is spent.
ASHRUNTIME_API void SpringTrap(UObject* Context, const UAshReferenceComponent* Ref, const FString& TrapSpell);
}
