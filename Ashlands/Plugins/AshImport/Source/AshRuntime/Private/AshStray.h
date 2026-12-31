// People are where they went (B-012): the living who walked, fought or fled well away from where they were put are found there again when
// their place is entered anew or a game is loaded. When a place is left an ordinary stroll does not count; a save keeps everybody where they stand, to the
// step (the owner, 1 January 2027: an ordinator beside them was back at the start of his round).
#pragma once

#include "CoreMinimal.h"

class AActor;
class UWorld;
class UAshReferenceState;
class UAshReferenceComponent;

namespace AshStray
{
	void Keep(const AActor* Who, bool bExactly = false);  // their place is being left; exactly: the game is saved
	// Whether that is within somebody's usual round about where they were put.
	bool OnTheirRound(const AActor& Who, const UAshReferenceComponent& Ref, const FVector& At);
	void Return(AActor& Who, UAshReferenceComponent& Ref);  // as they are made: to where a script put them, or where they went since
	void KeepAll(UWorld* World);         // everybody loaded, before a save
	void Forget(UAshReferenceState& State, const FString& Key);  // a script, a door or a death has the say about their place now
}
