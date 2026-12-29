#include "AshDrift.h"

#include "AshCombatComponent.h"
#include "AshReference.h"
#include "AshScripts.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"

void UAshDriftComponent::BeginPlay()
{
	Super::BeginPlay();
	Home = GetOwner()->GetActorLocation();
	Rest = FMath::FRandRange(0.f, 4.f);
	GetOwner()->GetRootComponent()->SetMobility(EComponentMobility::Movable);
}

bool UAshDriftComponent::Pick()
{
	const UAshCombatComponent* C = GetOwner()->FindComponentByClass<UAshCombatComponent>();
	const float Far = Round * FMath::FRandRange(0.3f, 1.f), Way = FMath::FRandRange(0.f, 2.f * PI);
	Goal = Home + FVector(FMath::Cos(Way) * Far, FMath::Sin(Way) * Far, 0.f);
	FHitResult Under;
	const FCollisionQueryParams Q(SCENE_QUERY_STAT(AshDrift), false, GetOwner());
	const FVector From(Goal.X, Goal.Y, FMath::Max(Home.Z, C->bSwims ? double(C->WaterLevel) : Home.Z) + (C->bFlies ? 600.0 : 0.0));
	const bool bBed = GetWorld()->LineTraceSingleByChannel(Under, From, From - FVector(0, 0, 6000.f), ECC_Visibility, Q);
	if (C->bSwims)
	{
		const float Top = C->WaterLevel - C->BodyTop - 25.f, Bed = bBed ? float(Under.ImpactPoint.Z) + 40.f - FMath::Min(0.f, C->BodyMid) : Top - 400.f;
		if (Bed > Top) return false;  // too shallow
		Goal.Z = FMath::FRandRange(FMath::Max(Bed, Top - 500.f), Top);
	}
	else
	{
		Goal.Z = Home.Z + FMath::FRandRange(-120.f, 180.f);
		if (bBed) Goal.Z = FMath::Max(Goal.Z, Under.ImpactPoint.Z + 180.0);
	}
	return true;
}

void UAshDriftComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	UAshCombatComponent* C = GetOwner()->FindComponentByClass<UAshCombatComponent>();
	if (!C || C->IsDead()) return;
	if (C->IsFighting()) { Going = 0.f; Rest = 1.f; return; }
	if (const UAshScriptSubsystem* Sc = UAshScriptSubsystem::Get(this); Sc && Sc->IsMenuMode()) return;
	if (const UAshReferenceComponent* R = GetOwner()->FindComponentByClass<UAshReferenceComponent>(); R && R->IsDisabled()) return;
	// Nobody is there to see it beyond 90 m.
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const APawn* P = PC ? PC->GetPawn() : nullptr;
	if (!P || FVector::DistSquared(P->GetActorLocation(), GetOwner()->GetActorLocation()) > FMath::Square(9000.0)) return;
	if (Going > 0.f)
	{
		Going -= DeltaTime;
		if (FVector::Dist(Goal, GetOwner()->GetActorLocation()) > 60.0 && C->Drift(Goal, Speed, DeltaTime)) { C->Show(Move ? Move : Idle); return; }
		Going = 0.f;
		Rest = FMath::FRandRange(0.5f, C->bSwims ? 3.f : 5.f);
	}
	C->Show(Idle);
	if ((Rest -= DeltaTime) > 0.f) return;
	if (Pick()) Going = 25.f;
	else Rest = 1.f;
}
