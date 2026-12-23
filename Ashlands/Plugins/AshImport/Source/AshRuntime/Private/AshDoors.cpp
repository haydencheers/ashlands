#include "AshDoors.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/InputComponent.h"
#include "Sound/SoundBase.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UObject/UObjectIterator.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshDoor, Log, All);

FString UAshDoorComponent::ResolveMap() const
{
	if (!DestMap.IsEmpty()) return FPackageName::DoesPackageExist(DestMap) ? DestMap : FString();
	// Exterior levels are named Exterior_<minX>_<minY>_<maxX>_<maxY> with "m" for minus (docs/importer.md §2).
	TArray<FString> Files;
	const FString Dir = FPaths::ProjectContentDir() / TEXT("Morrowind/Maps");
	IFileManager::Get().FindFiles(Files, *(Dir / TEXT("Exterior_*.umap")), true, false);
	for (const FString& F : Files)
	{
		TArray<FString> Parts;
		FPaths::GetBaseFilename(F).Replace(TEXT("m"), TEXT("-")).ParseIntoArray(Parts, TEXT("_"));
		if (Parts.Num() != 5) continue;
		const int32 X0 = FCString::Atoi(*Parts[1]), Y0 = FCString::Atoi(*Parts[2]), X1 = FCString::Atoi(*Parts[3]), Y1 = FCString::Atoi(*Parts[4]);
		if (DestGrid.X >= X0 && DestGrid.X <= X1 && DestGrid.Y >= Y0 && DestGrid.Y <= Y1)
			return TEXT("/Game/Morrowind/Maps/") + FPaths::GetBaseFilename(F);
	}
	return FString();
}

void UAshTravelSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	PostLoadHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UAshTravelSubsystem::OnWorldReady);
}

void UAshTravelSubsystem::Deinitialize()
{
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadHandle);
	Super::Deinitialize();
}

void UAshTravelSubsystem::OnWorldReady(UWorld* World)
{
	if (!World || !World->IsGameWorld()) return;
	// The pawn is spawned during BeginPlay; act on the next tick.
	World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, World]() {
		BindKeys(World);
		if (!bPendingArrival) return;
		bPendingArrival = false;
		APlayerController* PC = World->GetFirstPlayerController();
		if (!PC) return;
		if (APawn* P = PC->GetPawn()) P->SetActorLocation(ArrivalLocation, false, nullptr, ETeleportType::TeleportPhysics);
		PC->SetControlRotation(FRotator(0.f, ArrivalYaw, 0.f));
		UE_LOG(LogAshDoor, Display, TEXT("Arrived at %s"), *ArrivalLocation.ToString());
		if (PC->PlayerCameraManager) PC->PlayerCameraManager->StartCameraFade(1.f, 0.f, FadeSeconds * 1.5f, FLinearColor::Black, false, false);
	}));
}

void UAshTravelSubsystem::BindKeys(UWorld* World)
{
	APlayerController* PC = World->GetFirstPlayerController();
	if (!PC) return;
	if (!PC->InputComponent)
	{
		PC->InputComponent = NewObject<UInputComponent>(PC, TEXT("AshInput"));
		PC->InputComponent->RegisterComponent();
		PC->PushInputComponent(PC->InputComponent);
	}
	PC->InputComponent->BindKey(EKeys::E, IE_Pressed, this, &UAshTravelSubsystem::OnActivatePressed);
}

void UAshTravelSubsystem::OnActivatePressed()
{
	if (UWorld* W = GetWorld()) Activate(W->GetFirstPlayerController());
}

UAshDoorComponent* UAshTravelSubsystem::FindDoor(APlayerController* PC, bool bAnyDirection) const
{
	if (!PC) return nullptr;
	FVector Eye;
	FRotator Rot;
	PC->GetPlayerViewPoint(Eye, Rot);
	const FVector Fwd = Rot.Vector();
	UAshDoorComponent* Best = nullptr;
	float BestScore = 0.f;
	for (TObjectIterator<UAshDoorComponent> It; It; ++It)
	{
		UAshDoorComponent* D = *It;
		if (!D->GetOwner() || D->GetWorld() != PC->GetWorld()) continue;
		if (bAnyDirection && D->ResolveMap().IsEmpty()) continue;  // test mode: only doors that lead somewhere
		// Closest point of the door's bounds, so wide doors work from either side of their pivot.
		FVector Origin, Extent;
		D->GetOwner()->GetActorBounds(true, Origin, Extent);
		const FVector Closest = FBox(Origin - Extent, Origin + Extent).GetClosestPointTo(Eye);
		const FVector To = Closest - Eye;
		const float Dist = float(To.Size());
		if (Dist > Reach) continue;
		const float Facing = Dist < 1.f ? 1.f : float(FVector::DotProduct(To / Dist, Fwd));
		if (!bAnyDirection && Facing < 0.5f) continue;  // within about 60 degrees of the view direction
		const float Score = Facing - Dist / Reach;
		if (!Best || Score > BestScore) { Best = D; BestScore = Score; }
	}
	return Best;
}

bool UAshTravelSubsystem::Activate(APlayerController* PC, bool bAnyDirection)
{
	UAshDoorComponent* D = FindDoor(PC, bAnyDirection);
	if (!D)
	{
		// Say where the nearest door is, to tell "too far" from "behind you".
		FVector Eye;
		FRotator Rot;
		if (PC) PC->GetPlayerViewPoint(Eye, Rot);
		const UAshDoorComponent* Near = nullptr;
		double NearDist = 1e30;
		for (TObjectIterator<UAshDoorComponent> It; It; ++It)
			if (It->GetOwner() && PC && It->GetWorld() == PC->GetWorld())
				if (const double Dd = FVector::Dist(It->GetOwner()->GetActorLocation(), Eye); Dd < NearDist) { NearDist = Dd; Near = *It; }
		UE_LOG(LogAshDoor, Display, TEXT("No door in reach (view at %s; nearest door %s at %.0f cm)"), *Eye.ToString(),
			Near ? *Near->GetOwner()->GetActorNameOrLabel() : TEXT("none"), NearDist);
		return false;
	}
	if (D->ResolveMap().IsEmpty())
	{
		UE_LOG(LogAshDoor, Warning, TEXT("%s leads to '%s', which has not been imported"), *D->GetOwner()->GetActorNameOrLabel(), *D->DestCellName);
		return false;
	}
	Travel(*D, PC);
	return true;
}

void UAshTravelSubsystem::Travel(const UAshDoorComponent& Door, APlayerController* PC)
{
	if (bTravelling) return;  // a second E during the fade
	const FString Map = Door.ResolveMap();
	bPendingArrival = true;
	bTravelling = true;
	ArrivalLocation = Door.DestLocation;
	ArrivalYaw = Door.DestYaw;
	UE_LOG(LogAshDoor, Display, TEXT("Door %s -> %s (%s), sound %s"), *Door.GetOwner()->GetActorNameOrLabel(), *Door.DestCellName, *Map, *GetNameSafe(Door.OpenSound));
	// The door's open sound (DOOR SNAM), non-spatial and kept alive through the level change; then a short fade
	// to black, the level change, and a fade back in on arrival (remaster presentation, I).
	if (Door.OpenSound)
		UGameplayStatics::SpawnSound2D(PC, Door.OpenSound, 0.8f, 1.f, 0.f, nullptr, /*bPersistAcrossLevelTransition*/ true);
	if (PC->PlayerCameraManager) PC->PlayerCameraManager->StartCameraFade(0.f, 1.f, FadeSeconds, FLinearColor::Black, false, /*bHoldWhenFinished*/ true);
	TWeakObjectPtr<APlayerController> WeakPC = PC;
	PC->GetWorldTimerManager().SetTimer(FadeTimer, FTimerDelegate::CreateWeakLambda(this, [this, WeakPC, Map]() {
		bTravelling = false;
		if (WeakPC.IsValid()) UGameplayStatics::OpenLevel(WeakPC.Get(), FName(*Map));
	}), FMath::Max(FadeSeconds, 0.01f), false);
}

static FAutoConsoleCommand GAshActivateCommand(
	TEXT("Ash.Activate"), TEXT("Ash.Activate [any [reachCm]]: use the door in front of the player (any: nearest in reach, any direction)"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args) {
		const bool bAny = Args.Num() > 0 && Args[0].Equals(TEXT("any"), ESearchCase::IgnoreCase);
		const float ReachOverride = Args.Num() > 1 ? FCString::Atof(*Args[1]) : 0.f;
		for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
			if (UWorld* W = Ctx.World(); W && W->IsGameWorld())
				if (UGameInstance* GI = W->GetGameInstance())
					if (UAshTravelSubsystem* T = GI->GetSubsystem<UAshTravelSubsystem>())
					{
						const float OldReach = T->Reach;
						if (ReachOverride > 0.f) T->Reach = ReachOverride;
						T->Activate(W->GetFirstPlayerController(), bAny);
						T->Reach = OldReach;
						return;
					}
	}));
