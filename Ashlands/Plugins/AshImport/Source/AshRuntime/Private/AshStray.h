// People are where they went (B-012): the living who walked, fought or fled well away from where they were put are found there again when
// their place is entered anew or a game is loaded. An ordinary stroll does not count.
#pragma once

#include "CoreMinimal.h"

class AActor;
class UWorld;
class UAshReferenceState;
class UAshReferenceComponent;

namespace AshStray
{
	void Keep(const AActor* Who);        // their place is being left, or the game saved
	void Return(AActor& Who, UAshReferenceComponent& Ref);  // as they are made: to where a script put them, or where they went since
	void KeepAll(UWorld* World);         // everybody loaded, before a save
	void Forget(UAshReferenceState& State, const FString& Key);  // a script, a door or a death has the say about their place now
}
