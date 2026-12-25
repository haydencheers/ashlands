// What people do unprompted: turn to watch the player, greet them, mutter to themselves and shout in a fight. The
// lines are the game's own voiced dialogue for those occasions.
#pragma once

#include "CoreMinimal.h"

class UGameInstance;

namespace AshChatter
{
	void Tick(UGameInstance* GI, float DeltaTime);
	// One line of a voice topic ("Hello", "Attack", "Thief"...) from this actor, if they have one and are free to speak.
	void Say(AActor* Who, const char* Topic);
	void Reset();  // a new or loaded game
}
