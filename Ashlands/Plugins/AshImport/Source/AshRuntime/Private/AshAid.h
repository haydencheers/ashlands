// Who helps whom: guards protect the innocent, guild brothers and neighbours of one house each other, and witnesses of a crime
// act by their own nature (spec/rules.md 9, B-043, B-044).
#pragma once

#include "CoreMinimal.h"

class UGameInstance;
class UAshCombatComponent;

namespace AshAid
{
	void Tick(UGameInstance* GI, float DeltaTime);
	// They have seen the player strike or kill somebody: fight, run, or think less of them.
	void Witness(UGameInstance* GI, UAshCombatComponent& Who, AActor* Victim, bool bMurder);
}
