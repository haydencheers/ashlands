#include "AshNav.h"
#include "AshCombatComponent.h"

#include "AshCells.h"
#include "AshScripts.h"
#include "AshUnits.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

#include "ash/esm/WorldDatabase.h"
#include "ash/nav/PathGrid.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshNav, Log, All);

namespace
{
constexpr float kArrive = 70.f;    // cm: a waypoint is reached
constexpr float kReplan = 6.f;     // s
constexpr float kMoved = 250.f;    // cm the goal moves before planning again

ash::nav::Point ToGame(const FVector& V)
{
	return {float(V.X / AshConvert::DefaultUnitScale), float(-V.Y / AshConvert::DefaultUnitScale), float(V.Z / AshConvert::DefaultUnitScale)};
}

// Nothing in the way at knee and chest height, and no drop or climb an actor would refuse.
bool Clear(const AActor* Self, const FVector& Goal, const AActor* GoalActor)
{
	UWorld* W = Self->GetWorld();
	const FVector From = Self->GetActorLocation();
	const float Far = float(FVector::Dist2D(From, Goal));
	if (Far > 2000.f || FMath::Abs(float(Goal.Z - From.Z)) > 150.f) return false;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(AshNavSight), false, Self);
	if (GoalActor) Q.AddIgnoredActor(GoalActor);
	if (const APlayerController* PC = W->GetFirstPlayerController()) if (PC->GetPawn()) Q.AddIgnoredActor(PC->GetPawn());
	FHitResult Hit;
	for (const float Up : {-30.f, 40.f})
		if (W->LineTraceSingleByChannel(Hit, From + FVector(0, 0, Up), Goal + FVector(0, 0, Up), ECC_Visibility, Q)) return false;
	// A few looks at the floor along the way. The bottom of deep water is none for who stands dry and goes to somebody who does: over a channel in a
	// sewer they saw the way open, went to its edge and stayed, beside a bridge (the owner, 2 January 2027).
	const UAshCombatComponent* Body = Self->FindComponentByClass<UAshCombatComponent>();
	const bool bDry = Body && Body->bHasWater && !Body->bFlies && !Body->bSwims && From.Z > Body->WaterLevel && Goal.Z > Body->WaterLevel;
	const int32 Looks = FMath::Clamp(FMath::CeilToInt(Far / 120.f), 4, 16);
	for (int32 I = 1; I < Looks; ++I)
	{
		const FVector At = FMath::Lerp(From, Goal, float(I) / Looks);
		if (!W->LineTraceSingleByChannel(Hit, At, At - FVector(0, 0, 250.f), ECC_Visibility, Q)) return false;
		if (bDry && Body->Deep(float(Hit.ImpactPoint.Z))) return false;
	}
	return true;
}
}  // namespace

FVector FAshPath::Next(const AActor* Self, const FVector& Goal, const AActor* GoalActor, float DeltaTime)
{
	if (!Self || !Self->GetWorld()) return Goal;
	Age += DeltaTime;
	if ((StraightFor -= DeltaTime) > 0.f) return Goal;
	if ((SightIn -= DeltaTime) <= 0.f)
	{
		SightIn = 0.4f;
		const bool bWas = bDirect;
		bDirect = Clear(Self, Goal, GoalActor);
		if (bDirect) Points.Reset();
		else if (bWas) Age = kReplan;  // plan now
	}
	if (bDirect) return Goal;

	if (Age >= kReplan || FVector::Dist(Planned, Goal) > kMoved)
	{
		Age = 0.f;
		Planned = Goal;
		Points.Reset();
		const UGameInstance* GI = Self->GetWorld()->GetGameInstance();
		const UAshScriptSubsystem* S = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
		if (const ash::esm::WorldDatabase* D = S ? S->World() : nullptr)
		{
			const std::string Cell = TCHAR_TO_UTF8(*FAshCellBuilder::InteriorName(Self->GetWorld()));
			const ash::nav::Point From = ToGame(Self->GetActorLocation()), To = ToGame(Goal);
			for (const ash::nav::Point& P : ash::nav::graphFor(*D, Cell, From, To).path(From, To))
				Points.Add(FVector(P[0], -P[1], P[2]) * AshConvert::DefaultUnitScale);
			// The plan begins at the nearest point of the paths, which may lie behind: whoever is past it goes on to the next. Going back for it
			// every time the plan was made anew kept the guard of the prison ship walking to and fro (the owner, 30 December).
			while (Points.Num() > 1 && FVector::Dist2D(Self->GetActorLocation(), Points[1]) < FVector::Dist2D(Points[0], Points[1]) + 20.0 && Clear(Self, Points[1], GoalActor)) Points.RemoveAt(0);
			UE_LOG(LogAshNav, Verbose, TEXT("%s plans %d waypoints"), *Self->GetActorNameOrLabel(), Points.Num());
		}
	}
	while (Points.Num() > 1 && FVector::Dist2D(Points[0], Self->GetActorLocation()) < kArrive) Points.RemoveAt(0);
	// The last waypoint is only near the goal: from there straight on (someone led onto a dais stayed at its foot).
	if (Points.Num() == 1 && FVector::Dist2D(Points[0], Self->GetActorLocation()) < kArrive) return Goal;
	return Points.Num() ? Points[0] : Goal;
}
