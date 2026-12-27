// Finding a way for actors: straight when the way is clear, otherwise over the cell's pathgrid (ash/nav).
#pragma once

#include "CoreMinimal.h"

class AActor;

// The height an actor shows while its floor jumps a step: eased, and no faster down than a short fall.
inline float AshSmoothZ(float Now, float Want, float DeltaTime)
{
	return FMath::Max(FMath::FInterpTo(Now, Want, DeltaTime, 14.f), Now - 800.f * DeltaTime);
}

struct ASHRUNTIME_API FAshPath
{
	// Where to head now to get from the actor to Goal. Plans again when the goal moves or the plan grows old.
	FVector Next(const AActor* Self, const FVector& Goal, const AActor* GoalActor, float DeltaTime);
	void Reset() { Points.Reset(); Age = 0.f; }
	bool IsDirect() const { return bDirect; }

private:
	TArray<FVector> Points;
	FVector Planned = FVector::ZeroVector;
	float Age = 0.f;
	float SightIn = 0.f;
	bool bDirect = true;
};
