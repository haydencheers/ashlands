#include "AshFree.h"

#include "AshActors.h"
#include "AshAssets.h"
#include "AshPlaces.h"
#include "AshReference.h"
#include "AshUnits.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/HitResult.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "ash/pack/Solid.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshFree, Log, All);

namespace
{
constexpr float kFreeStep = 45.f;  // what can be stepped over does not hold anyone

struct FFreeSolid { UStaticMeshComponent* Mesh; const ash::pack::Solid* Shape; };

// Feet is where they stand; the shape's own numbers are the original's (AshUnits.h).
bool FreeHeld(const FFreeSolid& S, const FVector& Feet, float Radius, float Height)
{
	const FTransform& T = S.Mesh->GetComponentTransform();
	const float U = AshConvert::DefaultUnitScale;
	const auto Local = [&](float Up) {
		const FVector P = T.InverseTransformPosition(Feet + FVector(0, 0, Up)) / U;
		return ash::pack::Solid::P3{float(P.X), -float(P.Y), float(P.Z)};
	};
	const float Low = kFreeStep + Radius;
	return ash::pack::blocks(*S.Shape, Local(Low), Local(FMath::Max(Low, Height - Radius)), Radius / (U * FMath::Max(0.01f, float(T.GetScale3D().GetAbsMax()))));
}

// All the packs' shapes in the world: of models that stand for originals, and of placed pieces. Looks at every
// static actor, so whoever asks for many people collects them once.
TArray<FFreeSolid> FreeSolids(UWorld* W, const UAshAssetSubsystem& Assets)
{
	TArray<FFreeSolid> Out;
	if (!Assets.HasSolids()) return Out;
	const auto Look = [&](UStaticMeshComponent* C)
	{
		const ash::pack::Solid* S = C ? Assets.SolidOf(C->GetStaticMesh()) : nullptr;
		if (S) Out.Add({C, S});
	};
	for (TActorIterator<AStaticMeshActor> It(W); It; ++It) Look(It->GetStaticMeshComponent());
	if (const UAshPlacesSubsystem* Places = W->GetGameInstance() ? W->GetGameInstance()->GetSubsystem<UAshPlacesSubsystem>() : nullptr)
		for (UStaticMeshComponent* C : Places->Stands()) Look(C);
	return Out;
}

TArray<FFreeSolid> FreeNear(const TArray<FFreeSolid>& All, const FVector& Feet, float Reach)
{
	return All.FilterByPredicate([&](const FFreeSolid& S) { return FVector::Dist2D(S.Mesh->Bounds.Origin, Feet) < S.Mesh->Bounds.SphereRadius + Reach; });
}

// The player and all people and creatures, each with how wide and how tall they are.
void FreeEach(UWorld* W, TFunctionRef<void(AActor*, float, float)> Do)
{
	if (APawn* Player = W->GetFirstPlayerController() ? W->GetFirstPlayerController()->GetPawn() : nullptr)
	{
		float Radius = 34.f, Half = 90.f;
		Player->GetSimpleCollisionCylinder(Radius, Half);
		Do(Player, Radius, Half * 2.f);
	}
	TArray<TPair<AActor*, float>> All;
	for (TActorIterator<AActor> It(W); It; ++It)
		if (const UAshPoseComponent* Body = It->FindComponentByClass<UAshPoseComponent>(); Body && !It->IsA<APawn>())
			All.Emplace(*It, FMath::Clamp(float(Body->Bounds.BoxExtent.Z) * 2.f, 60.f, 180.f));
	for (const auto& [Who, Height] : All) Do(Who, 30.f, Height);
}

bool FreeFrom(const TArray<FFreeSolid>& All, AActor* Who, float Radius, float Height, bool bAnything)
{
	UWorld* W = Who->GetWorld();
	constexpr float kReach = 1000.f;
	const FVector Origin = Who->GetActorLocation();
	// A walking body's own origin is its middle; the others' is at their feet.
	const bool bPawn = Who->IsA<APawn>();
	const FVector Feet = bPawn ? Origin - FVector(0, 0, Height * 0.5f) : Origin;
	const TArray<FFreeSolid> Near = FreeNear(All, Feet, kReach);
	FCollisionQueryParams Q(TEXT("AshFree"), false, Who);
	const auto Overlaps = [&](const FVector& At) {
		const float Half = FMath::Max(Radius, (Height - kFreeStep) * 0.5f);
		return W->OverlapBlockingTestByChannel(At + FVector(0, 0, Height - Half), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(Radius * 0.9f, Half * 0.98f), Q);
	};
	const auto Held = [&](const FVector& At) { return Near.ContainsByPredicate([&](const FFreeSolid& S) { return FreeHeld(S, At, Radius, Height); }); };
	if (!Held(Feet) && !(bAnything && Overlaps(Feet))) return false;
	// Whatever holds them does not count as a wall between here and there.
	FCollisionQueryParams Way = Q;
	for (const FFreeSolid& S : Near) if (FreeHeld(S, Feet, Radius, Height)) Way.AddIgnoredComponent(S.Mesh);
	for (const bool bClearWay : {true, false})
		for (float Out = 30.f; Out <= kReach; Out += Out < 300.f ? 30.f : 60.f)
			for (int32 I = 0; I < 16; ++I)
			{
				const float A = I * PI / 8.f;
				const FVector To = Feet + FVector(FMath::Cos(A), FMath::Sin(A), 0.f) * Out;
				FHitResult Floor;
				if (!W->LineTraceSingleByChannel(Floor, To + FVector(0, 0, 200.f), To - FVector(0, 0, 400.f), ECC_Pawn, Way) || Floor.ImpactNormal.Z < 0.65f) continue;
				const FVector At = Floor.ImpactPoint + FVector(0, 0, 2.f);
				if (Held(At) || Overlaps(At)) continue;
				if (bClearWay && W->LineTraceTestByChannel(At + FVector(0, 0, Height * 0.7f), Feet + FVector(0, 0, Height * 0.7f), ECC_Pawn, Way)) continue;
				Who->SetActorLocation(At + (Origin - Feet), false, nullptr, ETeleportType::TeleportPhysics);
				UE_LOG(LogAshFree, Display, TEXT("%s stood in something solid and was moved %.1f m, to %s"), *Who->GetName(), FVector::Dist(At, Feet) / 100.0, *At.ToCompactString());
				return true;
			}
	UE_LOG(LogAshFree, Warning, TEXT("%s stands in something solid and there is no free place near"), *Who->GetName());
	return false;
}

}  // namespace

void AshFree::FreeAll(UWorld* W)
{
	const UAshAssetSubsystem* Assets = W ? UAshAssetSubsystem::Get(W) : nullptr;
	if (!Assets) return;
	const TArray<FFreeSolid> All = FreeSolids(W, *Assets);
	if (All.IsEmpty()) return;
	FreeEach(W, [&](AActor* Who, float Radius, float Height) { FreeFrom(All, Who, Radius, Height, false); });
}

int32 AshFree::Stuck(UWorld* W)
{
	int32 N = 0;
	const UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(W);
	if (!Assets) return 0;
	const TArray<FFreeSolid> All = FreeSolids(W, *Assets);
	FreeEach(W, [&](AActor* Who, float Radius, float Height)
	{
		const FVector Feet = Who->GetActorLocation() - (Who->IsA<APawn>() ? FVector(0, 0, Height * 0.5f) : FVector::ZeroVector);
		N += FreeNear(All, Feet, 200.f).ContainsByPredicate([&](const FFreeSolid& S) { return FreeHeld(S, Feet, Radius, Height); });
	});
	return N;
}

bool AshFree::Free(AActor* Who, float Radius, float Height, bool bAnything)
{
	UWorld* W = Who ? Who->GetWorld() : nullptr;
	const UAshAssetSubsystem* Assets = W ? UAshAssetSubsystem::Get(W) : nullptr;
	if (!Assets || (!bAnything && !Assets->HasSolids())) return false;
	return FreeFrom(FreeSolids(W, *Assets), Who, Radius, Height, bAnything);
}

static FAutoConsoleCommandWithWorld GAshFreeCmd(TEXT("Ash.Free"), TEXT("Ash.Free: move the player out of anything solid"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W) {
		const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		APawn* P = PC ? PC->GetPawn() : nullptr;
		if (!P) return;
		float Radius = 34.f, Half = 90.f;
		P->GetSimpleCollisionCylinder(Radius, Half);
		UE_LOG(LogAshFree, Display, TEXT("%s"), AshFree::Free(P, Radius, Half * 2.f, true) ? TEXT("Moved") : TEXT("Not moved"));
	}));

static FAutoConsoleCommandWithWorldAndArgs GAshPutIntoCmd(TEXT("Ash.PutInto"), TEXT("Ash.PutInto <id>: stand where that thing stands, for tests"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
		const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		APawn* P = PC ? PC->GetPawn() : nullptr;
		if (!P || A.IsEmpty()) return;
		for (TActorIterator<AActor> It(W); It; ++It)
			if (const UAshReferenceComponent* R = It->FindComponentByClass<UAshReferenceComponent>(); R && R->BaseId == FName(*FString::Join(A, TEXT(" ")).ToLower()))
			{
				const FVector At = It->GetActorLocation();
				// At the player's own height, unless the thing is on another level.
				const double Z = P->GetActorLocation().Z;
				P->SetActorLocation(FVector(At.X, At.Y, FMath::Abs(Z - At.Z) > 200.0 ? At.Z + 100.0 : Z), false, nullptr, ETeleportType::TeleportPhysics);
				return;
			}
	}));
