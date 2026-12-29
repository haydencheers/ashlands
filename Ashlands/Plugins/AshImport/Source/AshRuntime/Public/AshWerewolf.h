// Lycanthropy (Bloodmoon). The game's own scripts decide when someone changes; this is what changing means.
#pragma once

#include "CoreMinimal.h"
#include "ash/combat/Combat.h"

class UAshReferenceComponent;
class UGameInstance;

namespace AshWerewolf
{
	// Who: an actor's reference, or null for the player.
	ASHRUNTIME_API bool Is(const UGameInstance* GI, const UAshReferenceComponent* Who = nullptr);
	ASHRUNTIME_API bool IsKey(const UGameInstance* GI, const FString& Key);
	ASHRUNTIME_API void Set(UGameInstance* GI, UAshReferenceComponent* Who, bool bOn);
	// The beast's strength and speed, over the character's own.
	void Apply(const UGameInstance* GI, ash::combat::Stats& Player);
	// How much faster than their speed says the player runs.
	float RunFactor(const UGameInstance* GI);
	// Claws: what an unarmed blow does to health, at full swing.
	float ClawDamage(const UGameInstance* GI);
	// Says why not and returns true when the player is a beast (no inventory, spells, rest or talk).
	bool Refuses(UGameInstance* GI, const char* Setting = "sWerewolfRefusal", const char* Words = "You cannot do this as a werewolf.");
	bool Sees(const UGameInstance* GI);  // whether the beast's way of seeing is laid over the picture (tests)
	void Killed(UGameInstance* GI, const UAshReferenceComponent* Dead);
	int32 Kills(const UGameInstance* GI);  // since the player last became a beast
	// Bodies waiting to change shape, and people noticing a werewolf.
	void Tick(UGameInstance* GI, float DeltaTime);
}
