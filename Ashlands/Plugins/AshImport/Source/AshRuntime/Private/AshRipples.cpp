#include "AshRipples.h"

#include "AshAssets.h"
#include "AshCells.h"
#include "AshCombatComponent.h"
#include "AshPlayer.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "AshSky.h"

#include "Components/CapsuleComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
constexpr float kLives = 3.5f;       // s
constexpr float kStep = 55.f;        // cm waded between two rings
constexpr float kNear = 4000.f;      // cm: no rings farther from the player
}

void UAshRippleSubsystem::Add(const FVector2D& At, float Strength)
{
	FRing* Old = &Rings[0];
	for (FRing& R : Rings) if (R.Age > Old->Age) Old = &R;
	*Old = {At, 0.f, Strength};
	++Made;
}

void UAshRippleSubsystem::Wade(const AActor* Who, float Feet, float Head, float Level, float DeltaTime)
{
	const FVector2D At(Who->GetActorLocation());
	const double Now = GetWorld()->GetTimeSeconds();
	FWader* W = Waders.Find(Who);
	const bool bIn = Feet < Level - 4.f && Head > Level - 25.f;  // through the surface; just under it still stirs it
	if (!W) { if (bIn) { FWader& New = Waders.Add(Who); New.At = At; New.Seen = Now; New.bIn = true; } return; }
	if (bIn && !W->bIn) Add(At, Feet < Level - 60.f ? 2.f : 1.2f);  // stepped or fell in
	W->bIn = bIn;
	W->Seen = Now;
	const float Went = float((At - W->At).Size());
	W->At = At;
	if (!bIn || Went > 300.f) return;
	W->Gone += Went;
	W->Still += DeltaTime;
	if (W->Gone >= kStep) { W->Gone = W->Still = 0.f; Add(At, 0.8f); }
	else if (W->Still > 1.3f) { W->Still = FMath::FRandRange(-0.5f, 0.f); Add(At, 0.4f); }  // breathing is enough
}

void UAshRippleSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	UWorld* W = GetWorld();
	const APlayerController* PC = W && W->IsGameWorld() ? W->GetFirstPlayerController() : nullptr;
	const AAshPlayerCharacter* P = PC ? Cast<AAshPlayerCharacter>(PC->GetPawn()) : nullptr;
	if (!P || !P->HasWater()) return;
	if (const UAshScriptSubsystem* Sc = UAshScriptSubsystem::Get(W); Sc && Sc->IsMenuMode()) return;
	const float Level = P->GetWaterLevel();
	const float Half = P->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector Here = P->GetActorLocation();
	Wade(P, float(Here.Z) - Half, float(Here.Z) + Half, Level, DeltaTime);
	for (const UAshCombatComponent* C : UAshCombatComponent::All(W))
	{
		const AActor* A = C->GetOwner();
		if (!A || C->IsDead()) continue;
		const FVector At = A->GetActorLocation();
		if (At.Z > Level || At.Z + C->BodyTop < Level - 60.f || FVector::DistSquared2D(At, Here) > kNear * kNear) continue;
		if (const UAshReferenceComponent* R = A->FindComponentByClass<UAshReferenceComponent>(); R && R->IsDisabled()) continue;
		Wade(A, float(At.Z), float(At.Z) + C->BodyTop, Level, DeltaTime);
	}
	const double Now = W->GetTimeSeconds();
	for (auto It = Waders.CreateIterator(); It; ++It) if (!It.Key().IsValid() || Now - It.Value().Seen > 5.0) It.RemoveCurrent();

	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(W);
	UMaterialInstanceDynamic* Water = Assets ? Assets->WaterMaterial() : nullptr;
	if (!Water) return;
	bool bAny = false;
	for (FRing& R : Rings) { R.Age += DeltaTime; bAny |= R.Age < kLives; }
	if (bAny || bShown)
		for (int32 I = 0; I < kRings; ++I)
		{
			const FRing& R = Rings[I];
			// The height of the ring falls as it widens; it is gone at the end of its life.
			const float Height = R.Age < kLives ? R.Strength * FMath::Exp(-0.9f * R.Age) * FMath::Min(1.f, (kLives - R.Age) * 2.f) * FMath::Min(1.f, R.Age * 8.f) : 0.f;
			static const TArray<FName> Names = [] { TArray<FName> N; for (int32 J = 0; J < kRings; ++J) N.Add(*FString::Printf(TEXT("Ring%d"), J)); return N; }();
			Water->SetVectorParameterValue(Names[I], FLinearColor(float(R.At.X), float(R.At.Y), 8.f + 62.f * R.Age, Height));
		}
	bShown = bAny;

	float Falls = 0.f;
	const bool bOut = FAshCellBuilder::InteriorName(W).IsEmpty();
	if (bOut)
		for (TActorIterator<AAshSky> It(W); It; ++It) { Falls = It->RainNow(); break; }
	Water->SetScalarParameterValue(TEXT("Swell"), bOut ? 1.f : 0.3f);
	if (!FMath::IsNearlyEqual(Falls, Rain, 0.01f) || Falls == 0.f) { Rain = Falls; Water->SetScalarParameterValue(TEXT("Rain"), Rain); }
}
