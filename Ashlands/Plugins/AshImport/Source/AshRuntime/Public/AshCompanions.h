// Those who travel with the player: actors a script told to follow or escort them. They come through doors and along
// on journeys, keep their orders through level changes and saves, and belong to whichever cell they have walked into.
#pragma once

#include "CoreMinimal.h"

class AActor;
class UAshReferenceComponent;
class UWorld;

namespace AshCompanions
{
	// A script gave an AI package: following or escorting the player is remembered, anything else forgets it.
	ASHRUNTIME_API void Ordered(const UAshReferenceComponent* Who, const AActor* Target, bool bEscort, const FVector& Dest);
	ASHRUNTIME_API void Dismissed(const UAshReferenceComponent* Who);
	ASHRUNTIME_API bool Follows(const UAshReferenceComponent* Who);
	// Somebody for hire has been paid too little: they serve no longer, whatever their script does about it.
	ASHRUNTIME_API void Quit(UAshReferenceComponent* Who);
	// Each frame: orders are given again to newly built actors, and walkers are kept with their cell.
	ASHRUNTIME_API void Update(UWorld* World);
	// The player is leaving for another place (Cell: the interior, or empty for outdoors; Arrival: where the player's
	// middle will be): companions close enough come too.
	// The actor with this reference key sets on the player when next near.
	ASHRUNTIME_API void Hunt(const FString& RefKey);
	ASHRUNTIME_API TSet<FString>& Hunters();  // those told to fight who have not met the player yet (saved)
	// bPursuit: through a door, those fighting the player come after them.
	ASHRUNTIME_API void Travel(UWorld* World, const FString& Cell, const FVector& Arrival, bool bPursuit = false);
}
