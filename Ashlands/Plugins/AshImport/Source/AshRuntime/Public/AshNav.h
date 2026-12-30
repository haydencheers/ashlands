// Finding a way for actors: straight when the way is clear, otherwise over the cell's pathgrid (ash/nav).
#pragma once

#include "CoreMinimal.h"

class AActor;

// The height an actor shows while its floor jumps a step: eased, and no faster down than a short fall.
// On a ramp there is no step to hide: lagging behind there put the feet into it on the way up (D111).
inline float AshSmoothZ(float Now, float Want, float DeltaTime, float Upright = 1.f)
{
	if (Upright < 0.985f && FMath::Abs(Want - Now) < 20.f) return Want;
	return FMath::Max(FMath::FInterpTo(Now, Want, DeltaTime, 14.f), Now - 800.f * DeltaTime);
}

struct ASHRUNTIME_API FAshPath
{
	// Where to head now to get from the actor to Goal. Plans again when the goal moves or the plan grows old.
	FVector Next(const AActor* Self, const FVector& Goal, const AActor* GoalActor, float DeltaTime);
	void Reset() { Points.Reset(); Age = 0.f; }
	void Straight(float Seconds) { StraightFor = Seconds; }  // no paths for a while: they led round in a ring
	bool IsDirect() const { return bDirect; }

private:
	TArray<FVector> Points;
	FVector Planned = FVector::ZeroVector;
	float Age = 0.f;
	float SightIn = 0.f, StraightFor = 0.f;
	bool bDirect = true;
};
