// People among people: round each other, out of the way, along the streets' own paths, with a torch after dark
// (spec/rules.md 10; B-045, B-031).
#pragma once

#include "CoreMinimal.h"

class AActor;
class UGameInstance;

namespace AshStreet
{
	// Which way to go to pass whoever is in the way: Way itself where nobody is. Slow: how much of the pace is left.
	FVector Round(const AActor& Self, const FVector& Way, const AActor* Not, float& Slow);
	// Somebody walks into one who stands: where to step aside to. False if nobody does.
	bool Pressed(const AActor& Self, FVector& Aside);
	// Points of the pathgrid near a place, nearest first.
	TArray<FVector> Stops(const AActor& Self, const FVector& About, float Reach);
	void Tick(UGameInstance* GI, float DeltaTime);  // torches
	bool HasTorch(const AActor* Who);
}
