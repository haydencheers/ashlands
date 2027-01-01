// Locks and traps on doors and containers. A carried key opens its lock. A pick or a probe is worked by hand (docs/plan-new-play.md 3),
// or by the original's dice under the classic rule; what is far below one's skill gives at a touch.
#pragma once

#include "CoreMinimal.h"

class UAshReferenceComponent;

namespace AshLocks
{
// Tries to open a locked thing with what the player carries. Says what happened; true when it is now unlocked.
// By hand (AshPick) unless the rules are the classic ones: then Begun, and Opened is called should it give.
enum class EResult : uint8 { No, Yes, Begun };
ASHRUNTIME_API bool IsSomebodysHome(const UGameInstance* GI, const FString& Room);
ASHRUNTIME_API EResult TryUnlock(UObject* Context, int32 LockLevel, const FString& KeyId, bool bOwned, const UAshReferenceComponent* Ref, TFunction<void()> Opened);

// The player goes to open a trapped thing: a probe that is good enough clears the trap first, and the thing stays shut this time
// (true). Else it goes off, at nobody if it is opened from afar by telekinesis. Either way the trap is spent.
ASHRUNTIME_API bool SpringTrap(UObject* Context, const UAshReferenceComponent* Ref, const FString& TrapSpell);
// What one who looks at it can tell of a lock: its level, and the key it wants where the player has it or cannot pick it.
ASHRUNTIME_API FString LockWords(UGameInstance* GI, int32 LockLevel, const FString& KeyId);
// What one who looks at it can tell of a trap: nothing if there is none, or none they would notice (spec/rules.md 14).
ASHRUNTIME_API FString TrapWords(UGameInstance* GI, const UAshReferenceComponent* Ref, const FString& TrapSpell);
}
