#include "AshWanderComponent.h"
#include "AshStreet.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/SkinnedMeshComponent.h"
#include "AshCombatComponent.h"
#include "AshCompanions.h"
#include "AshDoors.h"
#include "AshScripts.h"

#include "AshActors.h"
#include "AshCells.h"
#include "AshReference.h"
#include "AshStray.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "UObject/UObjectIterator.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshWander, Log, All);

UAshWanderComponent::UAshWanderComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UAshWanderComponent::BeginPlay()
{
	Super::BeginPlay();
	AActor* Owner = GetOwner();
	Mesh = Owner ? Owner->FindComponentByClass<USkinnedMeshComponent>() : nullptr;
	if (!Mesh || !Idle) { SetComponentTickEnabled(false); return; }
	Owner->GetRootComponent()->SetMobility(EComponentMobility::Movable);
	Home = Owner->GetActorLocation();
	// Found in the middle of their round in a save: it stays the same round, or it would move on with every save.
	if (const UAshReferenceComponent* Ref = Owner->FindComponentByClass<UAshReferenceComponent>(); Ref && !Ref->PutAt.Equals(FTransform::Identity) && AshStray::OnTheirRound(*Owner, *Ref, Home)) Home = Ref->PutAt.GetLocation();
	if (const TOptional<float> G = GroundBelow(Home)) FootOffset = float(Home.Z) - *G;
	StartIdle(false);
	// Neighbours start out of step.
	Timer = FMath::FRandRange(0.f, MaxIdleSeconds);
	if (Playing) AshAnim::Seek(Mesh, bInStep ? float(FMath::Fmod(GetWorld()->GetTimeSeconds(), double(FMath::Max(0.1f, AshAnim::Length(Playing))))) : FMath::FRandRange(0.f, AshAnim::Length(Playing)));
	bool bVariants = false;
	for (int32 I = 0; I < IdleVariants.Num() && I < IdleChances.Num(); ++I) bVariants |= IdleVariants[I] && IdleChances[I] > 0;
	if (!CanWander() && !bVariants && !WalksRound()) SetComponentTickEnabled(false);
}

void UAshWanderComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (Reason == EEndPlayReason::LevelTransition) AshStray::Keep(GetOwner());  // the player goes through a door
	Super::EndPlay(Reason);
}

void UAshWanderComponent::Play(UObject* Anim, bool bLoop)
{
	if (!Anim || (Anim == Playing && bLoop)) return;
	Playing = Anim;
	AshAnim::Play(Mesh, Anim, bLoop);
}

UObject* UAshWanderComponent::PickVariant() const
{
	float Total = PlainIdleWeight;
	for (int32 I = 0; I < IdleVariants.Num() && I < IdleChances.Num(); ++I)
		if (IdleVariants[I]) Total += IdleChances[I];
	float R = FMath::FRandRange(0.f, Total) - PlainIdleWeight;
	if (R < 0.f) return nullptr;
	for (int32 I = 0; I < IdleVariants.Num() && I < IdleChances.Num(); ++I)
	{
		if (!IdleVariants[I]) continue;
		R -= IdleChances[I];
		if (R < 0.f) return IdleVariants[I];
	}
	return nullptr;
}

float UAshWanderComponent::TurnBy(float Delta, float DeltaTime)
{
	Turning = FMath::FInterpConstantTo(Turning, FMath::Clamp(Delta * 5.f, -TurnRateDegrees, TurnRateDegrees), DeltaTime, TurnRateDegrees * 5.f);
	return FMath::Clamp(Turning * DeltaTime, -FMath::Abs(Delta), FMath::Abs(Delta));
}

FString UAshWanderComponent::Doing() const
{
	return FString::Printf(TEXT("%s %s, package %d, going %.0f, clip %s, target %.0f cm away, range %.0f, stroll %d, watch %s facing %d, stuck %.1f, tick %d, at %s"), IsComponentTickEnabled() ? TEXT("awake") : TEXT("asleep"),
		State == EState::Idle ? TEXT("idle") : State == EState::Variant ? TEXT("variant") : State == EState::Turn ? TEXT("turn") : TEXT("walk"), int32(Package), Going, *GetNameSafe(Playing), FVector::Dist2D(Target, GetOwner()->GetActorLocation()),
		WanderDistance, bStroll, *GetNameSafe(Watch.Get()), bFacing, StuckTime, IsComponentTickEnabled(), *GetOwner()->GetActorLocation().ToCompactString());
}

void UAshWanderComponent::StartIdle(bool bAllowVariant)
{
	Going = 0.f;
	if (bAllowVariant)
		if (UObject* V = PickVariant())
		{
			State = EState::Variant;
			UE_LOG(LogAshWander, Verbose, TEXT("%s plays %s"), *GetOwner()->GetActorNameOrLabel(), *V->GetName());
			Timer = AshAnim::Length(V);
			Play(V, false);
			return;
		}
	State = EState::Idle;
	Timer = FMath::FRandRange(MinIdleSeconds, MaxIdleSeconds);
	Play(Idle);
}

// Somebody walks into them: a step to the side, and back when the way is free.
bool UAshWanderComponent::StepAside(float DeltaTime)
{
	if (Package != EPackage::Wander || !Walk || WalkSpeed <= 0.f) return false;
	const auto Go = [this](const FVector& To)
	{
		const TOptional<float> G = GroundBelow(To);
		const FVector Loc = GetOwner()->GetActorLocation();
		FHitResult Wall;
		const TOptional<float> Here = GroundBelow(Loc);
		if (!G || !Here || TooDeep(*G) || FMath::Abs(*G - *Here) > 45.f) return false;
		const FVector Waist(Loc.X, Loc.Y, *Here + 60.f);
		if (GetWorld()->LineTraceSingleByChannel(Wall, Waist, FVector(To.X, To.Y, Waist.Z), ECC_Visibility, FCollisionQueryParams(SCENE_QUERY_STAT(AshStepAside), false, GetOwner())))
		{
			UE_LOG(LogAshWander, Verbose, TEXT("%s cannot step aside: %s"), *GetOwner()->GetActorNameOrLabel(), *GetNameSafe(Wall.GetActor()));
			return false;
		}
		Target = To;
		bStroll = false;
		State = EState::Turn;
		StuckTime = 0.f;
		return true;
	};
	FVector Aside;
	if (AshStreet::Pressed(*GetOwner(), Aside))
	{
		if ((PressedFor += DeltaTime) < 0.3f) return false;
		PressedFor = 0.f;
		if (BackIn < 0.f) Post = GetOwner()->GetActorLocation();
		BackIn = 5.f;
		const FVector Loc = GetOwner()->GetActorLocation();
		if (Go(Aside) || Go(Loc * 2.f - Aside)) return true;  // to the other side, if there is a wall on this one
		// Between walls: back the way they are pushed.
		const FVector Out = (Aside - Loc).GetSafeNormal2D();
		const FVector Back(-Out.Y, Out.X, 0.f);
		const APawn* P = GetWorld()->GetFirstPlayerController() ? GetWorld()->GetFirstPlayerController()->GetPawn() : nullptr;
		const float Way = P && ((Loc - P->GetActorLocation()) | Back) < 0.0 ? -1.f : 1.f;
		return Go(Loc + Back * Way * 110.f);
	}
	PressedFor = 0.f;
	if (BackIn >= 0.f && (BackIn -= DeltaTime) < 0.f && FVector::Dist2D(Post, GetOwner()->GetActorLocation()) > 30.f) return Go(Post);
	return false;
}

bool UAshWanderComponent::StartWalk()
{
	// Along the paths the data gives a town or a hall, where there are any in their round.
	bStroll = false;
	if (!bStopsKnown) { bStopsKnown = true; if (WanderDistance >= 250.f) Stops = AshStreet::Stops(*GetOwner(), Home, WanderDistance); }
	if (Stops.Num() >= 3)
	{
		const FVector Stop = Stops[FMath::RandHelper(Stops.Num())];
		const TOptional<float> G = GroundBelow(Stop + FVector(0, 0, 60.f));
		if (G && !TooDeep(*G) && FVector::Dist2D(Stop, GetOwner()->GetActorLocation()) > 150.f)
		{
			Target = FVector(Stop.X, Stop.Y, *G + FootOffset);
			State = EState::Turn;
			StuckTime = 0.f;
			bStroll = true;
			Path.Reset();
			return true;
		}
	}
	// Pick a point at least a quarter of the radius away so the walk is visible.
	const float Dist = FMath::FRandRange(0.25f, 1.f) * WanderDistance;
	const float Angle = FMath::FRandRange(0.f, 2.f * PI);
	const FVector Candidate = Home + FVector(FMath::Cos(Angle) * Dist, FMath::Sin(Angle) * Dist, 0.f);
	const TOptional<float> G = GroundBelow(Candidate);
	if (!G || TooDeep(*G)) return false;
	Target = Candidate;
	State = EState::Turn;
	StuckTime = 0.f;
	UE_LOG(LogAshWander, Verbose, TEXT("%s walks %.0f cm"), *GetOwner()->GetActorNameOrLabel(), Dist);
	return true;
}

void UAshWanderComponent::GoHome()
{
	if (Home.IsZero() || !Mesh) return;
	const UAshReferenceComponent* Ref = GetOwner()->FindComponentByClass<UAshReferenceComponent>();
	if (Ref && !Ref->PutAt.Equals(FTransform::Identity)) Home = Ref->PutAt.GetLocation();
	GetOwner()->SetActorLocation(Home);
	Resume();
}

void UAshWanderComponent::StartFall()
{
	if (bFalling || !Mesh) return;
	bFalling = true;
	FallSpeed = FallWait = 0.f;
	FallFrom = float(GetOwner()->GetActorLocation().Z);
	SetComponentTickEnabled(true);
}

void UAshWanderComponent::Fall(float DeltaTime)
{
	AActor* Owner = GetOwner();
	const FVector At = Owner->GetActorLocation();
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AshFall), false, Owner);
	if (!GetWorld()->LineTraceSingleByChannel(Hit, At + FVector(0, 0, 20), At - FVector(0, 0, 30000.f), ECC_Visibility, Params)) return;
	const float Ground = float(Hit.ImpactPoint.Z) + FootOffset;
	if (FallSpeed == 0.f && At.Z - Ground < 20.f)
	{
		// Still held up (the script takes the platform away a moment later).
		if ((FallWait += DeltaTime) > 10.f) bFalling = false;
		return;
	}
	FallSpeed = FMath::Min(FallSpeed + 980.f * DeltaTime, 2500.f);
	const float Z = FMath::Max(Ground, float(At.Z) - FallSpeed * DeltaTime);
	Owner->SetActorLocation(FVector(At.X, At.Y, Z));
	if (Z > Ground) return;
	bFalling = false;
	UE_LOG(LogAshWander, Display, TEXT("%s fell %.0f cm"), *Owner->GetActorNameOrLabel(), FallFrom - Z);
	if (UAshCombatComponent* Body = Owner->FindComponentByClass<UAshCombatComponent>(); Body && FallFrom - Z > 1200.f) Body->Kill();
}

TOptional<float> UAshWanderComponent::GroundBelow(const FVector& At) const
{
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AshWanderGround), false, GetOwner());
	const FVector From(At.X, At.Y, At.Z + 150.f), To(At.X, At.Y, At.Z - 600.f);
	if (GetWorld()->LineTraceSingleByChannel(Hit, From, To, ECC_Visibility, Params)) { GroundUpright = float(Hit.ImpactNormal.Z); return float(Hit.ImpactPoint.Z); }
	return {};
}

void UAshWanderComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	AActor* Owner = GetOwner();
	if (!Owner || !Mesh) return;
	// Who fights is moved by the fight alone. A script's order or a fall could wake this meanwhile, and the two then pulled them to and
	// fro (D140). Resume() wakes it after the fight.
	UAshCombatComponent* Body = Owner->FindComponentByClass<UAshCombatComponent>();
	if (Body && Body->IsFighting()) { bFalling = false; SetComponentTickEnabled(false); return; }
	if (bFalling) { Fall(DeltaTime); return; }
	// Nobody moves while a menu is up (the pose component holds their clips). Whoever is talked to stands, finishes a
	// gesture and turns to look.
	if (const UAshScriptSubsystem* Sc = UAshScriptSubsystem::Get(this); Sc && Sc->IsMenuMode())
	{
		if (!AshAnim::Talking(Owner)) return;
		if (State == EState::Walk || State == EState::Turn) StartIdle(false);
		if (State == EState::Idle) TurnToWatched(DeltaTime);
		else if ((Timer -= DeltaTime) <= 0.f) StartIdle(false);
		return;
	}
	if (Body && Body->Leap(DeltaTime)) { Playing = nullptr; return; }
	// In deep water: to whom or where they were going, else home. On the ground again they go on as before.
	// Under water by some mishap: up, and to land.
	if (Body && !Body->bAfloat && Body->bCanSwim && Body->GaspsForAir()) Body->bAfloat = true;
	if (Body && Body->bAfloat)
	{
		const bool bAfter = Package == EPackage::Follow && Other.IsValid();
		const FVector Goal = bAfter ? Other->GetActorLocation() : Package == EPackage::Travel || Package == EPackage::Escort ? Dest : Home;
		const bool bThere = bAfter && FVector::Dist2D(Goal, Owner->GetActorLocation()) < FollowDistance;
		const bool bMoves = Body->Swim(bThere ? FVector(Owner->GetActorLocation().X, Owner->GetActorLocation().Y, Goal.Z) : Goal, 200.f, DeltaTime);
		UObject* Clip = bMoves ? Body->SwimMove.Get() : Body->SwimIdle.Get();
		Play(Clip ? Clip : Idle.Get());
		if (!Body->bAfloat) { Settle = Owner->GetActorLocation(); Playing = nullptr; StartIdle(false); Timer = 0.2f; }
		return;
	}
	// Where the last step was headed: the height follows smoothly, so finish it after stopping.
	if (State == EState::Idle || State == EState::Variant)
		if (const FVector At = Owner->GetActorLocation(); FVector::Dist2D(At, Settle) < 1.f && FMath::Abs(float(At.Z - Settle.Z)) < 80.f)
			Owner->SetActorLocation(FVector(At.X, At.Y, AshSmoothZ(float(At.Z), float(Settle.Z), DeltaTime)));

	if (Package == EPackage::Follow && !Other.IsValid() && !Leader.IsNone())
		if (const UAshReferenceSubsystem* Refs = UAshReferenceSubsystem::Get(GetWorld()))
			if (const TArray<UAshReferenceComponent*> Found = Refs->Find(Leader); Found.Num()) Other = Found[0]->GetOwner();
	switch (State)
	{
		case EState::Variant:
			Timer -= DeltaTime;
			if (Timer <= 0.f) StartIdle(false);
			return;
		case EState::Idle:
			// Orders given for a number of hours run out; following somewhere ends on arrival.
			if ((Package == EPackage::Follow || Package == EPackage::Wander) && PackageTime > 0.f && (PackageTime -= DeltaTime) <= 0.f) bPackageDone = true;
			if (Package == EPackage::Follow && !FollowEnd.IsZero() && (FollowCell.IsEmpty() || FAshCellBuilder::InteriorName(GetWorld()).Equals(FollowCell, ESearchCase::IgnoreCase)) && FVector::Dist2D(FollowEnd, GetOwner()->GetActorLocation()) < 250.f) bPackageDone = true;
			if (Package != EPackage::Wander)
			{
				if (PackageStep()) return;
			}
			if (StepAside(DeltaTime)) return;
			Timer -= DeltaTime;
			if (TurnToWatched(DeltaTime)) return;
			if (Timer > 0.f) return;
			if (WalksRound() && Package == EPackage::Wander)
			{
				if (bOnRound) { ++RoundsWalked; RoundAt = (RoundAt + 1) % Round.Num(); bOnRound = false; if (RoundAt == 0 && bRests) { StartIdle(true); Timer = FMath::FRandRange(20.f, 60.f); return; } }
				bOnRound = true;
				WalkBack(Round[RoundAt]);
				return;
			}
			// Half the time wander (if allowed), otherwise idle on, maybe with a variant (I).
			if (CanWander() && Package == EPackage::Wander && FMath::RandBool() && StartWalk()) return;  // a finished travel stays put
			StartIdle(true);
			return;
		default: break;
	}

	if (Package == EPackage::Follow && Other.IsValid()) Target = Other->GetActorLocation();
	if (PackageWaits()) { StartIdle(false); return; }
	FVector Loc = Owner->GetActorLocation();
	if (Package == EPackage::Travel || Package == EPackage::Escort) Target = Dest;
	const float Remaining = float(FVector::Dist2D(Target, Loc));
	// Whoever is sent somewhere arrives: five metres walked in eight seconds and still in the same place is a ring, and from there they go straight.
	if (Package == EPackage::Travel || Package == EPackage::Escort)
	{
		if (RingTime <= 0.f) { RingFrom = RingLast = Loc; RingWay = 0.f; }
		RingWay += float(FVector::Dist2D(Loc, RingLast));
		RingLast = Loc;
		if ((RingTime += DeltaTime) > 8.f)
		{
			if (RingWay > 500.f && FVector::Dist2D(Loc, RingFrom) < 250.0 && Remaining > 100.f)
			{
				++Rings;
				Path.Straight(6.f);
				SlipTime = StuckSlipSeconds;
				UE_LOG(LogAshWander, Display, TEXT("%s walked %.0f cm and is where they were: straight on"), *Owner->GetActorNameOrLabel(), RingWay);
			}
			RingTime = 0.f;
		}
	}
	else RingTime = 0.f;
	// Random walks go straight; errands follow the pathgrid.
	// Up to the breast in water they go straight, as when they swim: the paths would lead them back out.
	const bool bWet = Body && Body->bHasWater && Body->bCanSwim && Loc.Z < Body->WaterLevel - Body->BodyTop * 0.6f && Package != EPackage::Wander;
	const FVector Steer = bWet || (Package == EPackage::Wander && !bStroll) ? Target
		: Path.Next(Owner, Target, Package == EPackage::Follow ? Other.Get() : nullptr, DeltaTime);
	FVector ToTarget = Steer - Loc;
	ToTarget.Z = 0.f;
	const float Ahead = FMath::Max(1.f, float(ToTarget.Size()));
	// A follower left well behind breaks into a run.
	const bool bHurry = Run && RunSpeed > WalkSpeed && (bForceRun || (Package == EPackage::Follow && Remaining > FollowDistance + 350.f));
	const bool bCreep = !bHurry && bForceSneak && Sneak && SneakSpeed > 0.f;
	const float Speed = (bHurry ? RunSpeed : bCreep ? SneakSpeed : WalkSpeed) * float(Owner->GetActorScale3D().Z);
	const float Arrive = Package == EPackage::Follow ? FollowDistance : FMath::Max(10.f, Speed * DeltaTime);
	// Under or over the goal is not there yet, while there is still a way to walk.
	const bool bDeckAway = Package != EPackage::Wander && !Path.IsDirect() && FMath::Abs(float(Loc.Z - Target.Z)) > 170.f && FVector::Dist2D(Steer, Loc) > 20.f;
	if (Remaining < Arrive && !bDeckAway)
	{
		if (Package == EPackage::Travel || Package == EPackage::Escort)
		{
			bPackageDone = true;
			// Above or below the destination (another deck and no way there): settle on the destination's floor, not on a beam over it.
			if (FMath::Abs(float(Loc.Z) - FootOffset - float(Dest.Z)) > 100.f)
				if (const TOptional<float> DG = GroundBelow(Dest); DG && *DG < float(Dest.Z) + 20.f) Owner->SetActorLocation(FVector(Dest.X, Dest.Y, *DG + FootOffset));
		}
		StartIdle(Package == EPackage::Wander);
		return;
	}

	// Turn towards the target. Positive yaw turns clockwise seen from above, i.e. to the right.
	const float WantYaw = float(ToTarget.Rotation().Yaw) + ForwardYawOffset;
	FRotator Rot = Owner->GetActorRotation();
	const float Delta = FMath::FindDeltaAngleDegrees(float(Rot.Yaw), WantYaw);
	Owner->SetActorRotation(FRotator(0.f, float(Rot.Yaw) + TurnBy(Delta, DeltaTime), 0.f));
	if (State == EState::Turn)
	{
		// Turn in place with the turn clip until roughly facing the target, then walk.
		if (FMath::Abs(Delta) > 20.f)
		{
			UObject* T = Delta > 0.f ? TurnRight.Get() : TurnLeft.Get();
			if (T && T != Playing) UE_LOG(LogAshWander, Verbose, TEXT("%s turns %s (%.0f deg)"), *GetOwner()->GetActorNameOrLabel(), Delta > 0.f ? TEXT("right") : TEXT("left"), Delta);
			Play(T ? T : Idle.Get());
			return;
		}
		State = EState::Walk;
	}
	if (FMath::Abs(Delta) > 60.f) { State = EState::Turn; return; }

	// Up to speed over the first steps, and slower before the end.
	const float Gather = Speed / (bHurry ? 0.6f : 0.4f);
	const float Slowest = 0.45f * WalkSpeed * float(Owner->GetActorScale3D().Z);
	const float Top = FMath::Clamp(FMath::Sqrt(2.f * Gather * FMath::Max(0.f, Remaining - Arrive)), FMath::Min(Slowest, Speed), Speed);
	Going = FMath::FInterpConstantTo(FMath::Max(Going, FMath::Min(Slowest, Speed)), Top, DeltaTime, Gather);
	// Round whoever is in the way.
	const FVector Straight = ToTarget / Ahead;
	float Slow = 1.f;
	FVector Dir = AshStreet::Round(*Owner, Straight, Package == EPackage::Follow ? Other.Get() : nullptr, Slow);
	if (!Dir.Equals(Straight, 0.01))
	{
		FHitResult Side;
		const FVector Waist = Loc - FVector(0, 0, FootOffset - 60.f);
		if (GetWorld()->LineTraceSingleByChannel(Side, Waist, Waist + Dir * 70.f, ECC_Visibility, FCollisionQueryParams(SCENE_QUERY_STAT(AshStreetSide), false, Owner))) Dir = Straight;  // a wall there
	}
	const FVector Next = Loc + Dir * Going * Slow * DeltaTime;
	// Blocked: a wall at knee-to-chest height ahead, or no ground, or a step of more than 45 cm, or deep water.
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AshWanderAhead), false, Owner);
	float Ground = float(Loc.Z) - FootOffset;
	// The height lags behind on stairs: judge steps from the floor itself.
	if (const TOptional<float> Here = GroundBelow(Loc); Here && FMath::Abs(*Here - Ground) < 60.f) Ground = *Here;
	UObject* Gait = bHurry ? Run.Get() : bCreep ? Sneak.Get() : Walk.Get();
	const FVector Eye(Loc.X, Loc.Y, Ground + 60.f);
	const bool bWall = GetWorld()->LineTraceSingleByChannel(Hit, Eye, Eye + Dir * 60.f, ECC_Visibility, Params);
	TOptional<float> G = GroundBelow(FVector(Next.X, Next.Y, Ground + FootOffset));
	// A gap no wider than a step is stepped over (between the ramp and the deck of the prison ship: the guard stood there for good).
	if (!bWall && (!G || *G < Ground - 45.f))
		for (const float Over : {15.f, 30.f, 45.f, 60.f})
			if (const TOptional<float> There = GroundBelow(FVector(Loc.X + Dir.X * Over, Loc.Y + Dir.Y * Over, Ground + FootOffset)); There && FMath::Abs(*There - Ground) <= 45.f)
			{
				G = Ground + (*There - Ground) * FMath::Min(1.f, float(FVector::Dist2D(Next, Loc)) / Over);
				break;
			}
	if (bWall && UAshDoorComponent::OpenForWalker(Hit.GetActor(), Loc)) return;  // wait for it to swing
	const bool bErrand = Package != EPackage::Wander && Body && Body->bCanSwim;  // they wade on, and swim where it is deep
	if (bErrand && !bWall && (G ? Body->Deep(*G) : Loc.Z < WaterLevel + 30.f && bHasWaterLevel)) { Body->bAfloat = true; return; }
	if (bWall || !G || FMath::Abs(*G - Ground) > 45.f || (TooDeep(*G) && !bErrand))
	{
		if (Package == EPackage::Follow && Other.IsValid() && Body && Body->TryLeap(Straight, Ground, Other->GetActorLocation())) { StuckTime = SlipTime = 0.f; return; }
		StuckTime += DeltaTime;
		if (Package != EPackage::Wander)
		{
			// A scripted walk must arrive: after a while, slip through (keeps the ground height where there is ground).
			LongestStuck = FMath::Max(LongestStuck, SlipTime);
			if ((SlipTime += DeltaTime) < StuckSlipSeconds) { Play(Idle); return; }  // no walking on the spot
			Play(Gait ? Gait : Walk.Get());
			Owner->SetActorLocation(FVector(Next.X, Next.Y, G ? *G + FootOffset : Loc.Z));
			return;
		}
		Play(Idle);
		if (StuckTime > 0.5f) StartIdle(false);
		return;
	}
	SlipTime = 0.f;
	Play(Gait ? Gait : Walk.Get());
	if (UAshPoseComponent* Pose = Cast<UAshPoseComponent>(Mesh); Pose && Speed > 1.f) Pose->Rate = FMath::Clamp(Going / Speed, 0.45f, 1.f);
	Settle = FVector(Next.X, Next.Y, *G + FootOffset);
	Owner->SetActorLocation(FVector(Next.X, Next.Y, AshSmoothZ(float(Loc.Z), float(Settle.Z), DeltaTime, GroundUpright)));
}

bool UAshWanderComponent::TurnToWatched(float DeltaTime)
{
	const AActor* Seen = Watch.Get();
	if (!Seen || Package != EPackage::Wander)
	{
		// Whom they were turning to has gone on: the feet rest too. They stepped on the spot for seconds (the owner, 30 December).
		if (bFacing && State == EState::Idle) Play(Idle);
		bFacing = false;
		Turning = 0.f;
		return false;
	}
	const FRotator Now = GetOwner()->GetActorRotation();
	const float Want = float((Seen->GetActorLocation() - GetOwner()->GetActorLocation()).Rotation().Yaw) + ForwardYawOffset;
	// The head follows on its own (UAshPoseComponent::Live); the feet move when that is no longer comfortable.
	const float Delta = FMath::FindDeltaAngleDegrees(float(Now.Yaw), Want);
	if (FMath::Abs(Delta) > 40.f) bFacing = true;
	else if (FMath::Abs(Delta) < 4.f) bFacing = false;
	if (bFacing) GetOwner()->SetActorRotation(FRotator(0.f, float(Now.Yaw) + TurnBy(Delta, DeltaTime), 0.f));
	else Turning = 0.f;
	if (State == EState::Idle)
	{
		UObject* Step = Delta > 0.f ? TurnRight.Get() : TurnLeft.Get();
		Play(bFacing && FMath::Abs(Delta) > 15.f && Step ? Step : Idle.Get());
	}
	return true;
}

void UAshWanderComponent::AiWander(float Range, float DurationSeconds)
{
	PackageTime = DurationSeconds;
	Round.Reset();  // a script's order takes its place
	FollowEnd = FVector::ZeroVector;
	SetComponentTickEnabled(true);  // BeginPlay switches it off for actors that neither wander nor vary their idles
	Package = EPackage::Wander;
	bPackageDone = false;
	WanderDistance = Range;
	bStopsKnown = false;
	Stops.Reset();
	if (AActor* Owner = GetOwner()) Home = Owner->GetActorLocation();
	if (State == EState::Walk || State == EState::Turn) StartIdle(false);
}

void UAshWanderComponent::WalkBack(const FVector& To)
{
	if (Package != EPackage::Wander || !Walk || WalkSpeed <= 0.f) return;
	const TOptional<float> G = GroundBelow(To);
	Target = FVector(To.X, To.Y, G ? *G + FootOffset : To.Z);
	bStroll = true;  // by the paths
	Path.Reset();
	State = EState::Turn;
	StuckTime = 0.f;
}

void UAshWanderComponent::AiTravel(const FVector& InDest)
{
	SetComponentTickEnabled(true);
	Package = EPackage::Travel;
	Dest = InDest;
	bPackageDone = false;
	Other.Reset();
	SlipTime = 0.f;
	Path.Reset();
	StartIdle(false);
	Timer = 0.f;
	UE_LOG(LogAshWander, Display, TEXT("%s travels to %s (from %s; tick %d, mesh %d, walk %d, speed %.0f)"), *GetOwner()->GetActorNameOrLabel(), *Dest.ToCompactString(),
		*GetOwner()->GetActorLocation().ToCompactString(), IsComponentTickEnabled() ? 1 : 0, Mesh ? 1 : 0, Walk ? 1 : 0, WalkSpeed);
}

void UAshWanderComponent::AiEscort(AActor* Who, const FVector& InDest)
{
	AiTravel(InDest);
	Package = EPackage::Escort;
	Other = Who;
}

void UAshWanderComponent::AiFollow(AActor* Who, float DurationSeconds, const FVector& End, const FString& EndCell)
{
	FollowEnd = End;
	FollowCell = EndCell;
	SetComponentTickEnabled(true);
	Package = EPackage::Follow;
	Other = Who;
	Leader = NAME_None;
	Path.Reset();
	PackageTime = DurationSeconds;
	bPackageDone = false;
	SlipTime = 0.f;
	StartIdle(false);
	Timer = 0.f;
}

bool UAshWanderComponent::PackageWaits() const
{
	if (Package != EPackage::Escort || !Other.IsValid()) return false;
	return FVector::Dist(Other->GetActorLocation(), GetOwner()->GetActorLocation()) > EscortWaitDistance;
}

bool UAshWanderComponent::PackageStep()
{
	if (!Walk || WalkSpeed <= 0.f) return false;
	FVector Goal = Dest;
	if (Package == EPackage::Follow)
	{
		if (!Other.IsValid()) return false;
		Goal = Other->GetActorLocation();
		if (FVector::Dist2D(Goal, GetOwner()->GetActorLocation()) < FollowDistance + 60.f && FMath::Abs(float(Goal.Z - GetOwner()->GetActorLocation().Z)) <= 170.f) return false;
	}
	else
	{
		if (bPackageDone) return false;
		if (FVector::Dist2D(Goal, GetOwner()->GetActorLocation()) < 15.f) { bPackageDone = true; return false; }
		if (PackageWaits()) return false;
	}
	Target = Goal;
	State = EState::Turn;
	StuckTime = 0.f;
	return true;
}

void UAshWanderComponent::PlayIdle(int32 Group)
{
	const int32 I = Group - 2;
	if (!Mesh || !IdleVariants.IsValidIndex(I) || !IdleVariants[I]) return;
	SetComponentTickEnabled(true);
	State = EState::Variant;
	Timer = AshAnim::Length(IdleVariants[I]);
	Play(IdleVariants[I], false);
}

void UAshWanderComponent::Resume()
{
	if (!Mesh || !Idle) return;
	if (const AActor* Owner = GetOwner())
		if (const TOptional<float> G = GroundBelow(Owner->GetActorLocation()); G && !(Owner->FindComponentByClass<UAshCombatComponent>() && Owner->FindComponentByClass<UAshCombatComponent>()->bAfloat)) FootOffset = float(Owner->GetActorLocation().Z) - *G;
	Playing = nullptr;
	StartIdle(false);
	SetComponentTickEnabled(true);
}

// Ash.Follow <id>: a loaded actor follows the player (tests of pathfinding).
static FAutoConsoleCommandWithWorldAndArgs GAshFollowCmd(TEXT("Ash.Follow"), TEXT("Ash.Follow <id>: the actor follows the player"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		if (!PC || !PC->GetPawn() || !A.Num()) return;
		const FString Id = FString::Join(A, TEXT(" "));
		for (TObjectIterator<UAshWanderComponent> It; It; ++It)
			if (It->GetWorld() == W && It->GetOwner())
				if (const UAshReferenceComponent* R = It->GetOwner()->FindComponentByClass<UAshReferenceComponent>(); R && R->BaseId.ToString().Equals(Id, ESearchCase::IgnoreCase))
				{
					It->AiFollow(PC->GetPawn(), 0.f);
					AshCompanions::Ordered(R, PC->GetPawn(), false, FVector::ZeroVector);
					UE_LOG(LogAshWander, Display, TEXT("%s follows from %s"), *Id, *It->GetOwner()->GetActorLocation().ToCompactString());
					return;
				}
	}));
// Ash.Who <id>: where an actor is (* for everyone).
static FAutoConsoleCommandWithWorldAndArgs GAshWhoCmd(TEXT("Ash.Who"), TEXT("Ash.Who <id|*>: log where an actor is"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		const FString Id = FString::Join(A, TEXT(" "));
		for (TObjectIterator<UAshReferenceComponent> It; It; ++It)
			if (It->GetWorld() == W && It->GetOwner() && (Id == TEXT("*") ? It->GetOwner()->FindComponentByClass<UAshWanderComponent>() || It->GetOwner()->FindComponentByClass<UAshCombatComponent>() : It->BaseId.ToString().Equals(Id, ESearchCase::IgnoreCase)))
				UE_LOG(LogAshWander, Display, TEXT("%s is at %s"), *It->BaseId.ToString(), *It->GetOwner()->GetActorLocation().ToCompactString());
	}));
