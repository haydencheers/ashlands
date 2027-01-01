#include "AshDoors.h"
#include "AshRide.h"
#include "AshHold.h"
#include "AshBehind.h"
#include "AshTone.h"

#include "AshFree.h"
#include "AshOptions.h"
#include "AshMagic.h"
#include "ash/magic/Magic.h"
#include "AshCompanions.h"
#include "AshInventory.h"
#include "AshLocks.h"
#include "AshLua.h"
#include "AshServices.h"
#include "AshCells.h"
#include "AshCombatComponent.h"
#include "AshLoadingScreen.h"
#include "AshMessages.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "AshCharacter.h"

#include "AshWorld.h"
#include "EngineUtils.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InputComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/OverlapResult.h"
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

UAshDoorComponent::UAshDoorComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;  // only while swinging
}

void UAshDoorComponent::SetLock(int32 Level)
{
	LockLevel = FMath::Clamp(Level, 0, 100);
	if (const UAshReferenceComponent* R = GetOwner() ? GetOwner()->FindComponentByClass<UAshReferenceComponent>() : nullptr)
		if (UAshReferenceState* S = UAshReferenceState::Get(this)) S->Locks.Add(R->Key(), LockLevel);
}

void UAshDoorComponent::BeginPlay()
{
	Super::BeginPlay();
	if (const UAshReferenceComponent* R = GetOwner() ? GetOwner()->FindComponentByClass<UAshReferenceComponent>() : nullptr)
		if (const UAshReferenceState* S = UAshReferenceState::Get(this))
		{
			if (const int32* Level = S->Locks.Find(R->Key())) LockLevel = *Level;
			if (const float* Swung = bSwing ? S->OpenDoors.Find(R->Key()) : nullptr)
			{
				// Left open: it stands so at once, without a sound.
				ClosedRotation = GetOwner()->GetActorQuat();
				bHaveClosed = bOpen = true;
				Angle = Target = *Swung;
				GetOwner()->SetActorRotation(FQuat(FVector::UpVector, FMath::DegreesToRadians(Angle)) * ClosedRotation, ETeleportType::TeleportPhysics);
			}
		}
}

bool UAshDoorComponent::OpenForWalker(AActor* Hit, const FVector& Walker)
{
	UAshDoorComponent* D = Hit ? Hit->FindComponentByClass<UAshDoorComponent>() : nullptr;
	if (!D || !D->bSwing || D->bOpen || D->IsLocked() || !D->TrapSpell.IsEmpty()) return false;
	if (const UAshReferenceComponent* Ref = Hit->FindComponentByClass<UAshReferenceComponent>())
	{
		// The lock the player or a script has set since wins over the placed one.
		const UAshReferenceState* State = UAshReferenceState::Get(Hit);
		const int32* Now = State ? State->Locks.Find(Ref->Key()) : nullptr;
		if (!Ref->Script.IsNone() || !Ref->TrapSpell.IsEmpty() || (Now && *Now > 0)) return false;
	}
	D->Toggle(Walker);
	return true;
}

void UAshDoorComponent::Toggle(const FVector& Opener)
{
	AActor* A = GetOwner();
	if (!A) return;
	if (!bHaveClosed)
	{
		ClosedRotation = A->GetActorQuat();
		bHaveClosed = true;
	}
	bOpen = !bOpen;
	if (bOpen)
	{
		// Open away from the opener: rotating by +a about z moves the leaf's centre along z x (centre - pivot); keep
		// the sign whose motion points away from the opener (remaster choice, I).
		FVector Origin, Extent;
		A->GetActorBounds(true, Origin, Extent);
		const FVector Arm = (Origin - A->GetActorLocation()) * FVector(1, 1, 0);
		const FVector Motion = FVector::CrossProduct(FVector::UpVector, Arm);
		const FVector Away = (Origin - Opener) * FVector(1, 1, 0);
		Target = FVector::DotProduct(Motion, Away) >= 0.0 ? SwingDegrees : -SwingDegrees;
	}
	else
		Target = 0.f;
	if (const UAshReferenceComponent* R = A->FindComponentByClass<UAshReferenceComponent>())
		if (UAshReferenceState* S = UAshReferenceState::Get(this))
		{
			if (bOpen) S->OpenDoors.Add(R->Key(), Target);
			else S->OpenDoors.Remove(R->Key());
		}
	if (USoundBase* S = bOpen ? OpenSound.Get() : CloseSound.Get())
		UGameplayStatics::PlaySoundAtLocation(this, S, A->GetActorLocation(), 1.f, AshTone::Varied());
	SetComponentTickEnabled(true);
}

// Whether turning on to Next would push the leaf into someone. Who already stands in it holds it only while it comes their way, so it
// can always be turned back. The dead and the switched off hold nothing.
bool UAshDoorComponent::SomeoneInTheWay(float Next, bool& bPlayer) const
{
	const AActor* A = GetOwner();
	const UStaticMeshComponent* Leaf = A->FindComponentByClass<UStaticMeshComponent>();
	if (!Leaf || !Leaf->GetStaticMesh() || FMath::IsNearlyEqual(Angle, Next)) return false;
	const FQuat Turned = FQuat(FVector::UpVector, FMath::DegreesToRadians(Next)) * ClosedRotation;
	const FTransform At(Turned, A->GetActorLocation(), A->GetActorScale3D());
	const FBox Box = Leaf->GetStaticMesh()->GetBoundingBox();
	const FVector Half = (Box.GetExtent() * A->GetActorScale3D()).GetAbs();
	TArray<FOverlapResult> Near;
	FCollisionQueryParams Q(TEXT("AshDoorLeaf"), false, A);
	GetWorld()->OverlapMultiByObjectType(Near, At.TransformPosition(Box.GetCenter()), Turned, FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeBox(Half), Q);
	for (const FOverlapResult& O : Near)
	{
		const AActor* Who = O.GetActor();
		if (!Who) continue;
		if (const UAshCombatComponent* C = Who->FindComponentByClass<UAshCombatComponent>(); C && C->IsDead()) continue;
		// Turning by +a moves what lies at Arm from the hinge along z x Arm.
		const FVector Middle = (At.TransformPosition(Box.GetCenter()) - A->GetActorLocation()) * FVector(1, 1, 0);
		const FVector Way = FVector::CrossProduct(FVector::UpVector, Middle) * (Next > Angle ? 1.0 : -1.0);
		if (FVector::DotProduct(Way, (Who->GetActorLocation() - A->GetActorLocation()) * FVector(1, 1, 0)) > 0.0) { bPlayer = Who == UGameplayStatics::GetPlayerPawn(A, 0); return true; }
	}
	return false;
}

void UAshDoorComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	AActor* A = GetOwner();
	if (!A) return;
	const float Speed = SwingDegrees / FMath::Max(SwingSeconds, 0.05f);
	const float Next = FMath::FInterpConstantTo(Angle, Target, DeltaTime, Speed);
	bool bPlayer = false;
	if (SomeoneInTheWay(Next, bPlayer))
	{
		// It waits, and goes on when they have gone. One who stands behind a door for good must not lock the player out: that one it passes in the end.
		Held += DeltaTime;
		if (bPlayer || !bOpen || Held < 4.f) return;
	}
	else Held = 0.f;
	Angle = Next;
	// Yaw about world up, through the door's origin (its hinge in the original meshes).
	A->SetActorRotation(FQuat(FVector::UpVector, FMath::DegreesToRadians(Angle)) * ClosedRotation, ETeleportType::None);
	if (FMath::IsNearlyEqual(Angle, Target)) { Held = 0.f; SetComponentTickEnabled(false); }
}

FString UAshDoorComponent::ResolveMap() const
{
	if (!DestMap.IsEmpty())
	{
		FString Path = DestMap, Options;
		DestMap.Split(TEXT("?"), &Path, &Options);
		return FPackageName::DoesPackageExist(Path) ? DestMap : FString();
	}
	return AAshWorldStreamer::WorldMapFor(DestGrid);
}

void UAshTravelSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	PostLoadHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UAshTravelSubsystem::OnWorldReady);
	PreLoadHandle = FCoreUObjectDelegates::PreLoadMap.AddUObject(this, &UAshTravelSubsystem::OnPreLoadMap);
}

void UAshTravelSubsystem::Deinitialize()
{
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadHandle);
	FCoreUObjectDelegates::PreLoadMap.Remove(PreLoadHandle);
	Super::Deinitialize();
}

void UAshTravelSubsystem::OnPreLoadMap(const FString& MapName)
{
	SAshLoadingScreen::SetupForNextLoad(LoadingTitle);
	LoadingTitle.Reset();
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
		// A streamed world loads the cells around the arrival point first (normally already done in its BeginPlay).
		for (TActorIterator<AAshWorldStreamer> It(World); It; ++It) It->LoadAround(ArrivalLocation, true);
		if (APawn* P = PC->GetPawn())
		{
			// Stand on the floor under the arrival point rather than 100 cm above the stored point, which can leave
			// a visible drop (the stored points sit at varying heights above the floor).
			FVector Loc = ArrivalLocation;
			float Radius = 34.f, HalfHeight = 90.f;
			P->GetSimpleCollisionCylinder(Radius, HalfHeight);
			FHitResult Hit;
			FCollisionQueryParams Q(TEXT("AshArrival"), false, P);
			// Looking down from the waist first: under a low deck, from higher up is from above the ceiling. Higher only
			// where the point itself is sunk into the floor.
			const auto Floor = [&](float Up)
			{
				const FVector Point = Loc - FVector(0, 0, 100);
				return World->SweepSingleByChannel(Hit, Point + FVector(0, 0, Up), Point - FVector(0, 0, 300), FQuat::Identity, ECC_Pawn,
					FCollisionShape::MakeSphere(Radius * 0.5f), Q) && !Hit.bStartPenetrating;
			};
			if (!bExactArrival && (Floor(60.f) || Floor(150.f)))
			{
				Loc.Z = Hit.ImpactPoint.Z + HalfHeight + 2.f;
				UE_LOG(LogAshDoor, Display, TEXT("Arrival floor %.0f cm below the stored point"), ArrivalLocation.Z - 100.f - Hit.ImpactPoint.Z);
			}
			P->SetActorLocation(Loc, false, nullptr, ETeleportType::TeleportPhysics);
			// A saved place may be inside something now: a pack was added or taken away since.
			AshFree::Free(P, Radius, HalfHeight * 2.f, bExactArrival);
		}
		PC->SetControlRotation(FRotator(ArrivalPitch, ArrivalYaw, 0.f));
		UE_LOG(LogAshDoor, Display, TEXT("Arrived at %s"), *ArrivalLocation.ToString());
		if (!bExactArrival) OnArrived.Broadcast();
		bExactArrival = false;
		ArrivalPitch = 0.f;
		if (PC->PlayerCameraManager) PC->PlayerCameraManager->StartCameraFade(1.f, 0.f, FadeSeconds * 1.5f, FLinearColor::Black, false, false);
	}));
}

void UAshTravelSubsystem::Journey(APlayerController* PC, const FString& Map, const FTransform& Arrival, const FString& Title)
{
	if (bTravelling || !PC) return;
	AshCompanions::Travel(PC->GetWorld(), Map == FAshCellBuilder::ExteriorMap() ? FString() : Title, Arrival.GetLocation());
	ArrivalLocation = Arrival.GetLocation();
	ArrivalYaw = float(Arrival.Rotator().Yaw);
	ArrivalPitch = 0.f;
	bPendingArrival = true;
	bExactArrival = false;
	LoadingTitle = Title;
	FAshCellBuilder::OpenMap(PC, Map);
}

void UAshTravelSubsystem::TravelTo(const FString& Map, const FVector& Location, float Yaw, float Pitch)
{
	ArrivalLocation = Location;
	ArrivalYaw = Yaw;
	ArrivalPitch = Pitch;
	bPendingArrival = true;
	bExactArrival = true;
	if (UWorld* W = GetWorld()) FAshCellBuilder::OpenMap(W, Map);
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
	PC->InputComponent->BindKey(AshOptions::Key(TEXT("Activate")), IE_Pressed, this, &UAshTravelSubsystem::OnActivatePressed);
	PC->InputComponent->BindKey(AshOptions::Key(TEXT("Pad use")), IE_Pressed, this, &UAshTravelSubsystem::OnActivatePressed);
	PC->InputComponent->BindKey(AshOptions::Key(TEXT("Activate")), IE_Released, this, &UAshTravelSubsystem::OnActivateReleased);
	PC->InputComponent->BindKey(AshOptions::Key(TEXT("Pad use")), IE_Released, this, &UAshTravelSubsystem::OnActivateReleased);
	PC->InputComponent->BindKey(AshOptions::Key(TEXT("Rest")), IE_Pressed, this, &UAshTravelSubsystem::OnRestPressed);
}

void UAshTravelSubsystem::OnRestPressed()
{
	if (const UAshScriptSubsystem* Sc = UAshScriptSubsystem::Get(this); Sc && Sc->IsMenuMode()) return;
	if (UAshServicesSubsystem* S = UAshServicesSubsystem::Get(this)) S->Open(TEXT("Rest"));
}

void UAshTravelSubsystem::OnActivatePressed()
{
	if (const UAshCharacterSubsystem* Ch = UAshCharacterSubsystem::Get(this); Ch && !Ch->Controls.bControls) return;  // DisablePlayerControls
	// Not while a conversation, message box or window is up: the key would reach the door behind it.
	if (const UAshScriptSubsystem* Sc = UAshScriptSubsystem::Get(this); Sc && Sc->IsMenuMode()) return;
	UWorld* W = GetWorld();
	if (!W) return;
	// What can be lifted waits for what the hand does: a tap uses it, holding on lifts it.
	const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
	if (AshRide::Press(this, Reach)) return;
	if (AshHold::Press(W->GetFirstPlayerController(), Reach + (Mg ? Mg->Total(ash::magic::fx::Telekinesis) * 30.48f : 0.f))) return;
	Activate(W->GetFirstPlayerController());
}

void UAshTravelSubsystem::OnActivateReleased()
{
	UWorld* W = GetWorld();
	if (W && AshRide::Release(this)) return;
	if (!W || !AshHold::Release(W->GetFirstPlayerController())) return;
	if (const UAshScriptSubsystem* Sc = UAshScriptSubsystem::Get(this); Sc && Sc->IsMenuMode()) return;
	Activate(W->GetFirstPlayerController());
}

UAshDoorComponent* UAshTravelSubsystem::FindDoor(APlayerController* PC, bool bAnyDirection) const
{
	if (!PC) return nullptr;
	FVector Eye;
	FRotator Rot;
	AshView::Aim(PC, Eye, Rot);
	const FVector Fwd = Rot.Vector();
	UAshDoorComponent* Best = nullptr;
	float BestScore = 0.f;
	for (TObjectIterator<UAshDoorComponent> It; It; ++It)
	{
		UAshDoorComponent* D = *It;
		if (!D->GetOwner() || D->GetWorld() != PC->GetWorld()) continue;
		if (bAnyDirection && (D->bSwing || D->ResolveMap().IsEmpty())) continue;  // test mode: only doors that lead somewhere
		// Closest point of the door's bounds, so wide doors work from either side of their pivot.
		FVector Origin, Extent;
		D->GetOwner()->GetActorBounds(true, Origin, Extent);
		const FVector Closest = FBox(Origin - Extent, Origin + Extent).GetClosestPointTo(Eye);
		const FVector To = Closest - Eye;
		const float Dist = float(To.Size());
		if (Dist > Reach) continue;
		const float Facing = Dist < 1.f ? 1.f : float(FVector::DotProduct(To / Dist, Fwd));
		// The crosshair has to be on the door.
		FVector On, Normal;
		float Time = 0.f;
		const FBox Box = FBox(Origin - Extent, Origin + Extent).ExpandBy(6.f);
		if (!bAnyDirection && !Box.IsInside(Eye) && !FMath::LineExtentBoxIntersection(Box, Eye, Eye + Fwd * Reach, FVector::ZeroVector, On, Normal, Time)) continue;
		const float Score = Facing - Dist / Reach;
		if (!Best || Score > BestScore) { Best = D; BestScore = Score; }
	}
	return Best;
}

bool UAshTravelSubsystem::Activate(APlayerController* PC, bool bAnyDirection)
{
	if (AshRide::GetOff(this)) return true;
	// Telekinesis lengthens the arm (magnitude in feet).
	const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
	TGuardValue<float> Longer(Reach, Reach + (Mg ? Mg->Total(ash::magic::fx::Telekinesis) * 30.48f : 0.f));
	UAshScriptSubsystem* Scripts = UAshScriptSubsystem::Get(this);
	const UAshReferenceComponent* Asked = nullptr;
	if (Scripts && !bAnyDirection)
		if (UAshReferenceComponent* R = Scripts->FindActivationTarget(PC, Reach))
		{
			if (!AshLua::MayActivate(R)) return true;  // a mod keeps it from happening
			Asked = R;
			if (Scripts->HandleActivation(R)) return true;
			// Aiming at a person or creature never opens a door behind them (the door creaked when talking failed).
			if (R->GetOwner() && R->GetOwner()->FindComponentByClass<UAshCombatComponent>()) return false;
		}
	UAshDoorComponent* D = FindDoor(PC, bAnyDirection);
	if (!D)
	{
		// Say where the nearest door is, to tell "too far" from "behind you".
		FVector Eye;
		FRotator Rot;
		if (PC) AshView::Aim(PC, Eye, Rot);
		const UAshDoorComponent* Near = nullptr;
		double NearDist = 1e30;
		for (TObjectIterator<UAshDoorComponent> It; It; ++It)
			if (It->GetOwner() && PC && It->GetWorld() == PC->GetWorld())
				if (const double Dd = FVector::Dist(It->GetOwner()->GetActorLocation(), Eye); Dd < NearDist) { NearDist = Dd; Near = *It; }
		UE_LOG(LogAshDoor, Display, TEXT("No door in reach (view at %s; nearest door %s at %.0f cm)"), *Eye.ToString(),
			Near ? *Near->GetOwner()->GetActorNameOrLabel() : TEXT("none"), NearDist);
		return false;
	}
	UAshReferenceComponent* R = D->GetOwner()->FindComponentByClass<UAshReferenceComponent>();
	if (R && R != Asked && !AshLua::MayActivate(R)) return true;
	if (Scripts && R && Scripts->HandleActivation(R)) return true;
	return ActivateDoor(D, PC);
}

bool UAshTravelSubsystem::ActivateDoor(UAshDoorComponent* D, APlayerController* PC)
{
	if (!D || !PC) return false;
	UAshReferenceComponent* Ref = D->GetOwner()->FindComponentByClass<UAshReferenceComponent>();
	if (D->IsLocked())
	{
		UE_LOG(LogAshDoor, Display, TEXT("%s is locked (level %d%s%s)"), *D->GetOwner()->GetActorNameOrLabel(), D->LockLevel,
			D->KeyId.IsEmpty() ? TEXT("") : TEXT(", key "), *D->KeyId);
		const UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
		const AshLocks::EResult Got = AshLocks::TryUnlock(D, D->LockLevel, D->KeyId, (Inv && !Inv->TheftOwner(Ref).IsEmpty()) || AshLocks::IsSomebodysHome(GetGameInstance(), D->DestCellName), Ref, [Weak = TWeakObjectPtr<UAshDoorComponent>(D)]()
		{
			UAshDoorComponent* Of = Weak.Get();
			if (!Of) return;
			if (Of->UnlockSound) UGameplayStatics::PlaySoundAtLocation(Of, Of->UnlockSound, Of->GetOwner()->GetActorLocation(), 1.f, AshTone::Varied());
			Of->SetLock(0);
		});
		if (Got == AshLocks::EResult::Begun) return true;
		const bool bOpened = Got == AshLocks::EResult::Yes;
		if (USoundBase* Sound = bOpened ? D->UnlockSound : D->LockedSound)
			UGameplayStatics::PlaySoundAtLocation(D, Sound, D->GetOwner()->GetActorLocation(), 1.f, AshTone::Varied());
		if (bOpened) D->SetLock(0);
		return true;  // unlocking is one press, opening the next
	}
	if (AshLocks::SpringTrap(D, Ref, D->TrapSpell)) return true;  // a probe has cleared it: the next press opens
	if (D->bSwing)
	{
		FVector Eye;
		FRotator Rot;
		AshView::Aim(PC, Eye, Rot);
		D->Toggle(Eye);
		UE_LOG(LogAshDoor, Display, TEXT("%s %s"), *D->GetOwner()->GetActorNameOrLabel(), D->IsOpen() ? TEXT("opens") : TEXT("closes"));
		return true;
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
	AshCompanions::Travel(PC->GetWorld(), Map == FAshCellBuilder::ExteriorMap() ? FString() : Door.DestCellName, Door.DestLocation, true);
	bPendingArrival = true;
	bTravelling = true;
	ArrivalLocation = Door.DestLocation;
	ArrivalYaw = Door.DestYaw;
	LoadingTitle = Door.DestCellName;
	UE_LOG(LogAshDoor, Display, TEXT("Door %s -> %s (%s), sound %s"), *Door.GetOwner()->GetActorNameOrLabel(), *Door.DestCellName, *Map, *GetNameSafe(Door.OpenSound));
	// The door's open sound (DOOR SNAM), non-spatial and kept alive through the level change; then a short fade
	// to black, the level change, and a fade back in on arrival (remaster presentation, I).
	if (Door.OpenSound)
		UGameplayStatics::SpawnSound2D(PC, Door.OpenSound, 0.8f, AshTone::Varied(), 0.f, nullptr, /*bPersistAcrossLevelTransition*/ true);
	if (PC->PlayerCameraManager) PC->PlayerCameraManager->StartCameraFade(0.f, 1.f, FadeSeconds, FLinearColor::Black, false, /*bHoldWhenFinished*/ true);
	TWeakObjectPtr<APlayerController> WeakPC = PC;
	PC->GetWorldTimerManager().SetTimer(FadeTimer, FTimerDelegate::CreateWeakLambda(this, [this, WeakPC, Map]() {
		bTravelling = false;
		if (WeakPC.IsValid()) FAshCellBuilder::OpenMap(WeakPC.Get(), Map);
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

// Development stand-in for lockpicks, keys and Open spells: change the lock of the door in front of the player.
static void AshSetLockOfDoorInFront(int32 Level)
{
	for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
		if (UWorld* W = Ctx.World(); W && W->IsGameWorld())
			if (UGameInstance* GI = W->GetGameInstance())
				if (UAshTravelSubsystem* T = GI->GetSubsystem<UAshTravelSubsystem>())
				{
					UAshDoorComponent* D = T->FindDoor(W->GetFirstPlayerController());
					if (!D) { UE_LOG(LogAshDoor, Display, TEXT("No door in reach")); return; }
					const int32 Old = D->LockLevel;
					D->SetLock(Level);
					if (Old > 0 && Level == 0 && D->UnlockSound)
						UGameplayStatics::PlaySoundAtLocation(D, D->UnlockSound, D->GetOwner()->GetActorLocation(), 1.f, AshTone::Varied());
					UE_LOG(LogAshDoor, Display, TEXT("%s lock %d -> %d"), *D->GetOwner()->GetActorNameOrLabel(), Old, D->LockLevel);
					return;
				}
}

static FAutoConsoleCommand GAshUnlockCommand(
	TEXT("Ash.Unlock"), TEXT("Ash.Unlock: unlock the door in front of the player (development)"),
	FConsoleCommandDelegate::CreateLambda([]() { AshSetLockOfDoorInFront(0); }));

static FAutoConsoleCommand GAshLockCommand(
	TEXT("Ash.Lock"), TEXT("Ash.Lock <level>: lock the door in front of the player (development)"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args) {
		AshSetLockOfDoorInFront(Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 50);
	}));

void UAshTravelSubsystem::Rebind(UWorld* World)
{
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->InputComponent) return;
	PC->InputComponent->KeyBindings.RemoveAll([this](const FInputKeyBinding& B) { return B.KeyDelegate.IsBoundToObject(this); });
	BindKeys(World);
}
