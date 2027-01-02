#include "AshRipples.h"

#include "AshAssets.h"
#include "AshCells.h"
#include "AshCombatComponent.h"
#include "AshPlayer.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "AshSky.h"
#include "AshStorm.h"

#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "HAL/IConsoleManager.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshRipples, Log, All);

namespace
{
constexpr float kLives = 3.5f;       // s
constexpr float kStep = 55.f;        // cm waded between two rings
constexpr float kPause = 0.24f;      // s between two of one swimmer, however fast
constexpr float kMakesRoom = 0.45f;  // s in which an old one goes when there are many
constexpr float kNear = 4000.f;      // cm: no rings farther from the player
constexpr float kFast = 260.f;       // cm a second from which the water flies
constexpr float kSpray = 90.f;       // cm between two of these
}

// The height of the ring falls as it widens; it is gone at the end of its life.
float UAshRippleSubsystem::FRing::Height() const
{
	return Age < kLives ? Left * Strength * FMath::Exp(-0.9f * Age) * FMath::Min(1.f, (kLives - Age) * 2.f) * FMath::Min(1.f, Age * 8.f) : 0.f;
}

// In the place of the one least seen. A swimmer made seven a second, and each took the place of one still high: the water jumped (the owner, 2 January 2027).
void UAshRippleSubsystem::Add(const FVector2D& At, float Strength)
{
	FRing* Old = &Rings[0];
	for (FRing& R : Rings) if (R.Age > 0.13f && (R.Height() < Old->Height() || Old->Age <= 0.13f)) Old = &R;  // (one just begun is low as well)
	Cut = FMath::Max(Cut, Old->Height());
	*Old = {At, 0.f, Strength};
	++Made;
}

void UAshRippleSubsystem::Splash(const FVector& At, float Power)
{
	++Splashes;
	LastPower = Power;
	UE_LOG(LogAshRipples, Verbose, TEXT("Splash at %s, %.0f cm/s"), *At.ToCompactString(), Power);
	FBurst* Old = &Bursts[0];
	for (FBurst& B : Bursts) if (B.Age > Old->Age) Old = &B;
	if (!Old->Mesh.IsValid())
	{
		UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshSplash.M_AshSplash"));
		if (!Master) return;
		UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(GetWorld());
		if (!Assets) return;
		UStaticMesh* Drops = Assets->Squares(110, Master);
		AActor* Holder = GetWorld()->SpawnActor<AActor>();
		if (!Holder) return;
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Holder, TEXT("Splash"));
		C->SetMobility(EComponentMobility::Movable);
		C->SetStaticMesh(Drops);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetVisibleInRayTracing(false);
		C->SetAffectDistanceFieldLighting(false);
		C->SetBoundsScale(3.f);
		UMaterialInstanceDynamic* Look = UMaterialInstanceDynamic::Create(Master, C);
		C->SetMaterial(0, Look);
		Holder->SetRootComponent(C);
		C->RegisterComponent();
		Old->Mesh = C;
		Old->Look = Look;
	}
	Old->Age = 0.f;
	Old->Power = Power;
	Old->Mesh->SetWorldLocation(At);
	Old->Mesh->SetVisibility(true);
	float Light = 0.35f;  // of a room
	for (TActorIterator<AAshSky> It(GetWorld()); It; ++It) { Light = FMath::Lerp(0.08f, 1.f, It->Air().Light); break; }
	Old->Look->SetVectorParameterValue(TEXT("At"), FLinearColor(At));
	Old->Look->SetScalarParameterValue(TEXT("Power"), Power);
	Old->Look->SetScalarParameterValue(TEXT("Bright"), Light);
}

void UAshRippleSubsystem::ShowSplashes(float DeltaTime)
{
	for (FBurst& B : Bursts)
	{
		if (!B.Mesh.IsValid() || !B.Mesh->IsVisible()) continue;
		B.Age += DeltaTime;
		if (B.Age > 0.35f + B.Power / 700.f) B.Mesh->SetVisibility(false);  // as M_AshSplash fades
		else if (B.Look.IsValid()) B.Look->SetScalarParameterValue(TEXT("Age"), B.Age);
	}
}

void UAshRippleSubsystem::Wade(const AActor* Who, float Feet, float Head, float Level, float DeltaTime, bool bAlways)
{
	const FVector2D At(Who->GetActorLocation());
	const double Now = GetWorld()->GetTimeSeconds();
	FWader* W = Waders.Find(Who);
	const bool bIn = Feet < Level - 4.f && Head > Level - 25.f;  // through the surface; just under it still stirs it
	const auto FallIn = [&](float Speed)
	{
		// From a step to a leap off a bridge: a fall of a metre is 440 cm a second.
		if (Speed > 220.f) Splash(FVector(At, Level), FMath::GetMappedRangeValueClamped(FVector2f(220.f, 1400.f), FVector2f(200.f, 750.f), Speed));
	};
	if (!W)
	{
		if (!bIn && !bAlways) return;
		FWader& New = Waders.Add(Who);
		New.At = At;
		New.Seen = Now;
		New.Feet = Feet;
		New.bIn = bIn;
		if (bIn && !bAlways) FallIn(-float(Who->GetVelocity().Z));
		return;
	}
	const float Down = DeltaTime > 0.f ? (W->Feet - Feet) / DeltaTime : 0.f;
	W->Feet = Feet;
	if (bIn && !W->bIn)  // stepped or fell in
	{
		Add(At, Feet < Level - 60.f ? 2.f : 1.2f);
		if (Down < 6000.f) FallIn(FMath::Max(Down, -float(Who->GetVelocity().Z)));  // faster: put there
	}
	W->bIn = bIn;
	W->Seen = Now;
	const float Went = float((At - W->At).Size());
	W->At = At;
	if (!bIn || Went > 300.f) return;
	W->Gone += Went;
	W->Still += DeltaTime;
	// Who swims or runs fast through it throws some up, a little before them.
	const float Speed = DeltaTime > 0.f ? Went / DeltaTime : 0.f;
	if ((W->Sprayed += Speed > kFast ? Went : -DeltaTime * 100.f) > kSpray)
	{
		W->Sprayed = 0.f;
		const FVector Ahead = Who->GetVelocity().GetSafeNormal2D() * 35.f;
		Splash(FVector(At, Level) + Ahead + FVector(FMath::FRandRange(-22.f, 22.f), FMath::FRandRange(-22.f, 22.f), 0.f), FMath::GetMappedRangeValueClamped(FVector2f(kFast, 800.f), FVector2f(130.f, 240.f), Speed));
	}
	W->Sprayed = FMath::Max(0.f, W->Sprayed);
	if (W->Gone >= kStep && Now - W->Rung > kPause) { W->Gone = W->Still = 0.f; W->Rung = Now; Add(At, 0.8f); }
	else if (W->Still > 1.3f) { W->Still = FMath::FRandRange(-0.5f, 0.f); Add(At, 0.4f); }  // breathing is enough
}

void UAshRippleSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	UWorld* W = GetWorld();
	ShowSplashes(DeltaTime);
	const APlayerController* PC = W && W->IsGameWorld() ? W->GetFirstPlayerController() : nullptr;
	const AAshPlayerCharacter* P = PC ? Cast<AAshPlayerCharacter>(PC->GetPawn()) : nullptr;
	if (!P || !P->HasWater()) return;
	if (const UAshScriptSubsystem* Sc = UAshScriptSubsystem::Get(W); Sc && Sc->IsMenuMode()) return;
	const float Level = P->GetWaterLevel();
	const float Half = P->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector Here = P->GetActorLocation();
	Wade(P, float(Here.Z) - Half, float(Here.Z) + Half, Level, DeltaTime, true);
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
	int32 Free = 0;
	FRing* Oldest = nullptr;
	for (FRing& R : Rings)
	{
		R.Age += DeltaTime;
		if (R.bGoing && (R.Left -= DeltaTime / kMakesRoom) <= 0.f) R.Age = kLives;
		bAny |= R.Age < kLives;
		Free += R.bGoing || R.Age >= kLives;
		if (!R.bGoing && R.Age < kLives && (!Oldest || R.Age > Oldest->Age)) Oldest = &R;
	}
	if (Free < 4 && Oldest) Oldest->bGoing = true;  // there are always some that are free, or soon
	if (bAny || bShown)
		for (int32 I = 0; I < kRings; ++I)
		{
			const FRing& R = Rings[I];
			const float Height = R.Height();
			static const TArray<FName> Names = [] { TArray<FName> N; for (int32 J = 0; J < kRings; ++J) N.Add(*FString::Printf(TEXT("Ring%d"), J)); return N; }();
			Water->SetVectorParameterValue(Names[I], FLinearColor(float(R.At.X), float(R.At.Y), 8.f + 62.f * R.Age, Height));
		}
	bShown = bAny;

	float Falls = 0.f;
	const bool bOut = FAshCellBuilder::IsUnderSky(W);
	if (bOut)
		for (TActorIterator<AAshSky> It(W); It; ++It) { Falls = It->RainNow(); break; }
	Water->SetScalarParameterValue(TEXT("Swell"), bOut ? 1.f : 0.3f);
	Rain = Falls;
	Water->SetScalarParameterValue(TEXT("Rain"), Rain);
}

static FAutoConsoleCommandWithWorldAndArgs GAshSplashCmd(TEXT("Ash.Splash"), TEXT("Ash.Splash [power]: water thrown up two metres ahead, 200 to 750 (to look at it)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		const AAshPlayerCharacter* P = PC ? Cast<AAshPlayerCharacter>(PC->GetPawn()) : nullptr;
		UAshRippleSubsystem* S = W ? W->GetSubsystem<UAshRippleSubsystem>() : nullptr;
		if (!P || !S) return;
		const FVector At = P->GetActorLocation() + PC->GetControlRotation().Vector().GetSafeNormal2D() * 200.0;
		S->Splash(FVector(At.X, At.Y, P->HasWater() ? double(P->GetWaterLevel()) : At.Z - 80.0), A.Num() ? FCString::Atof(*A[0]) : 500.f);
	}));
