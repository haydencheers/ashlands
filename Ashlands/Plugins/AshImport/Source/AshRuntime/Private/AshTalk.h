// The words of the short talk (docs/plan-new-play.md, 4). All of them are ours, none is from the game.
#pragma once

#include "CoreMinimal.h"
#include "ash/social/Social.h"

namespace AshTalk
{
FString Look(ash::social::Temper Of, bool bShe, int32 Seed);   // what one sees of them
FString Hint(ash::social::Temper Of, bool bShe);               // what one who knows people makes of it
FString Say(ash::social::Manner How, int32 Seed);              // what the player says
FString Answer(ash::social::Temper Of, int32 Taken, int32 Seed);
}
