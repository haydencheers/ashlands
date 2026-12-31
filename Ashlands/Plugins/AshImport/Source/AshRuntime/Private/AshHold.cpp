#include "AshHold.h"

#include "AshBehind.h"
#include "AshCombat.h"
#include "AshCombatComponent.h"
#include "AshGamepad.h"
#include "AshActors.h"
#include "AshInventory.h"
#include "AshLimp.h"
#include "AshMessages.h"
#include "AshOptions.h"
#include "AshPlayer.h"
#include "AshReference.h"
#include "AshRules.h"
#include "AshScripts.h"
#include "AshStealth.h"
#include "Components/MeshComponent.h"
#include "Components/SkinnedMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "UObject/UObjectIterator.h"
#include "Kismet/GameplayStatics.h"
#include "ash/character/Character.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/items/Weight.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshHold, Log, All);

namespace
{
constexpr float kTap = 0.28f;      // s: shorter is a use, longer a lift
constexpr float kTooFar = 10000.f;  // cm from where it lay: beyond that one had better pack it
constexpr float kDragArm = 120.f;

struct FThing
{
	TWeakObjectPtr<AActor> Actor;
	TWeakObjectPtr<UAshReferenceComponent> Ref;
	FVector Middle = FVector::ZeroVector;  // of its shape, in its own frame
	FVector Half = FVector(5.0);
	FVector At = FVector::ZeroVector;      // the middle, in the world
	FQuat Rot = FQuat::Identity, Lies = FQuat::Identity;  // now; and as it lies when at rest
	FVector Speed = FVector::ZeroVector, Spin = FVector::ZeroVector;
	FTransform Start;
	float Weight = 1.f, Age = 0.f, Still = 0.f, Wet = 0.f;
	bool bFloats = false, bLanded = false, bBody = false, bLoud = false, bFell = false;  // bFell: it died a moment ago
	float Foot = 0.f;                      // a body: its origin above the ground
	double Slim = 0.92;                    // how much of its breadth has to find room
	TArray<FTransform, TInlineAllocator<2>> Homes;  // where it was put by the data, and where it was lifted from
	int32 Home = INDEX_NONE;               // the hand is before that one: let go it is put back there
	bool bAway = false;                    // it has left the place it was lifted from
	FQuat Carried = FQuat::Identity;       // as it was turned in the hand before
	TSharedPtr<FAshLimpBody> Limp;         // and its joints; none: it has too few, and comes along stiff
};

struct FHeld
{
	TWeakObjectPtr<UAshReferenceComponent> Wanted;
	float Since = -1.f;
	bool bHeld = false, bTurn = false;
	FThing Thing;
	float Far = 120.f, Yaw = 0.f, Caught = 0.f;
	TArray<FThing> Loose, Bodies;  // things that fall; the dead who were let go and are not still yet
	float SettleIn = 3.f;
	TWeakObjectPtr<UWorld> World;
} Grip;

UAshInventorySubsystem* Bag(UGameInstance* GI) { return GI ? GI->GetSubsystem<UAshInventorySubsystem>() : nullptr; }

bool Dead(const UAshReferenceComponent* R) { return R && UAshScriptSubsystem::IsDeadActor(R); }

float WeightOf(UGameInstance* GI, const UAshReferenceComponent* R, bool& bFloats, const FVector& Half)
{
	const UAshInventorySubsystem* Inv = Bag(GI);
	const ash::esm::BaseObject* B = Inv && R ? Inv->ItemRecord(R->BaseId.ToString()) : nullptr;
	if (!B) return 1.f;
	bFloats = ash::items::floats(*B, float(8.0 * Half.X * Half.Y * Half.Z) / 1000.f);
	return FMath::Max(0.1f, ash::items::weightOf(*B)) * FMath::Max(1, R->Count);
}

// Its shape, without the lights and flames that hang on it.
bool Measure(FThing& T)
{
	AActor* A = T.Actor.Get();
	if (!A) return false;
	FBox Box(ForceInit);
	const FTransform To = A->GetActorTransform();
	A->ForEachComponent<UMeshComponent>(false, [&](const UMeshComponent* M)
	{
		if (M->IsRegistered() && M->IsVisible()) Box += M->CalcBounds(M->GetComponentTransform().GetRelativeTransform(To)).GetBox();
	});
	if (!Box.IsValid) return false;
	const FVector Scale = To.GetScale3D();
	T.Middle = Box.GetCenter() * Scale;
	T.Half = (Box.GetExtent() * Scale).GetAbs().ComponentMax(FVector(1.0));
	T.Rot = To.GetRotation();
	T.At = To.GetLocation() + T.Rot.RotateVector(T.Middle);
	return true;
}

// The box it fills, turned about the upright only.
FVector Room(const FThing& T)
{
	FVector H = FVector::ZeroVector;
	const FQuat Q = FQuat(FVector::UpVector, T.Lies.Rotator().Yaw * UE_DOUBLE_PI / 180.0).Inverse() * T.Lies;  // (its own turn, or a thing turned in the hand grew)
	for (int32 I = 0; I < 3; ++I)
	{
		FVector Axis = FVector::ZeroVector;
		Axis[I] = T.Half[I];
		H += Q.RotateVector(Axis).GetAbs();
	}
	return H.ComponentMax(FVector(1.0));
}

bool Sweep(const FThing& T, const FVector& To, FHitResult& Hit, double Size = 0.92)
{
	const AActor* A = T.Actor.Get();
	UWorld* W = A ? A->GetWorld() : nullptr;
	if (!W) return false;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(AshHold), false, A);
	Q.AddIgnoredActor(UGameplayStatics::GetPlayerPawn(W, 0));
	FCollisionObjectQueryParams Of;
	Of.AddObjectTypesToQuery(ECC_WorldStatic);
	Of.AddObjectTypesToQuery(ECC_WorldDynamic);
	Of.AddObjectTypesToQuery(ECC_Pawn);
	// Slimmer for a narrow gap, but never lower, or what stands there would sink into the shelf.
	const FVector Full = Room(T), Tried(Full.X * Size, Full.Y * Size, FMath::Max(Full.Z * 0.92, Full.Z - 0.5));
	return W->SweepSingleByObjectType(Hit, T.At, To, FQuat(FVector::UpVector, T.Rot.Rotator().Yaw * UE_DOUBLE_PI / 180.0), Of, FCollisionShape::MakeBox(Tried), Q);
}

bool IsThing(const AActor* A)
{
	const UAshReferenceComponent* R = A ? A->FindComponentByClass<UAshReferenceComponent>() : nullptr;
	return R && !Dead(R) && AshHold::CanLift(A->GetGameInstance(), R);
}

// In the hand: other loose things give way more than walls and shelves do, or a book would need a gap of its own size to the millimetre.
bool SweepInHand(const FThing& T, const FVector& To, FHitResult& Hit)
{
	if (!Sweep(T, To, Hit, 0.85)) return false;
	return !IsThing(Hit.GetActor()) || Sweep(T, To, Hit, 0.6);
}

FVector MiddleAt(const FThing& T, const FTransform& Home) { return Home.GetLocation() + Home.GetRotation().RotateVector(T.Middle); }

// The place of its own that one looks at with it in the hand, if it is free and in sight (the owner, 1 January 2027: a book would not go back on its shelf).
int32 HomeAhead(const FThing& T, const FVector& Eye, const FVector& Way, float Far)
{
	if (!T.bAway) return INDEX_NONE;
	const AActor* A = T.Actor.Get();
	int32 Best = INDEX_NONE;
	double Near = 1e9;
	for (int32 I = 0; I < T.Homes.Num(); ++I)
	{
		const FVector At = MiddleAt(T, T.Homes[I]), Off = At - Eye;
		const double Ahead = Off | Way, Beside = (Off - Way * Ahead).Size();
		if (Ahead < 20.0 || Ahead > Far + 60.0 || Beside > 10.0 + 0.6 * T.Half.GetMax() + (T.Home == I ? 6.0 : 0.0) || Beside > Near) continue;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(AshHold), false, A);
		Q.AddIgnoredActor(UGameplayStatics::GetPlayerPawn(A, 0));
		FHitResult Wall;
		if (A->GetWorld()->LineTraceSingleByObjectType(Wall, Eye, At, FCollisionObjectQueryParams(ECC_WorldStatic), Q) && !IsThing(Wall.GetActor()) && Wall.Distance < Off.Size() - T.Half.Size() - 10.0) continue;
		FThing There = T;  // something else may stand there now
		There.Rot = There.Lies = T.Homes[I].GetRotation();
		There.At = At;
		FHitResult Taken;
		if (Sweep(There, At + FVector(0, 0, 0.05), Taken, 0.45) && Taken.bStartPenetrating && IsThing(Taken.GetActor())) continue;
		Near = Beside;
		Best = I;
	}
	return Best;
}

void Put(FThing& T)
{
	if (AActor* A = T.Actor.Get()) A->SetActorLocationAndRotation(T.At - T.Rot.RotateVector(T.Middle), T.Rot, false, nullptr, ETeleportType::None);
}

// Where it is now is where it will be found.
void Keep(FThing& T)
{
	AActor* A = T.Actor.Get();
	UAshReferenceComponent* R = T.Ref.Get();
	UAshReferenceState* State = A ? UAshReferenceState::Get(A) : nullptr;
	if (!State || !R) return;
	State->Posed.Add(R->Key(), A->GetActorTransform());
	R->PutAt = A->GetActorTransform();
}

void Rest(FThing& T)
{
	AActor* A = T.Actor.Get();
	if (!A) return;
	T.Rot = FQuat(FVector::UpVector, T.Rot.Rotator().Yaw * UE_DOUBLE_PI / 180.0) * (FQuat(FVector::UpVector, T.Lies.Rotator().Yaw * UE_DOUBLE_PI / 180.0).Inverse() * T.Lies);
	Put(T);
	A->SetActorEnableCollision(true);
	Keep(T);
	if (UAshReferenceState* State = UAshReferenceState::Get(A)) State->Flags.Add(TEXT("laid|") + T.Ref->Key());  // (saved) by hand, not by a script that may want it in the air
	UE_LOG(LogAshHold, Verbose, TEXT("%s lies still at %s"), *A->GetActorNameOrLabel(), *A->GetActorLocation().ToString());
}

float Water(const UWorld* W)
{
	const AAshPlayerCharacter* P = Cast<AAshPlayerCharacter>(UGameplayStatics::GetPlayerPawn(W, 0));
	return P && P->HasWater() ? P->GetWaterLevel() : -1e9f;
}

// One step of falling, sliding, floating. False: it lies still.
bool Step(FThing& T, float Dt)
{
	AActor* A = T.Actor.Get();
	if (!A || !T.Ref.IsValid()) return false;
	T.Age += Dt;
	const float Surface = Water(A->GetWorld());
	const FVector H = Room(T);
	const double Under = (Surface - (T.At.Z - H.Z)) / FMath::Max(2.0, 2.0 * H.Z);  // how much of it is under water
	if (Under > 0.0)
	{
		const double In = FMath::Min(1.0, Under);
		T.Speed.Z += (T.bFloats ? -980.0 + 1500.0 * In : -980.0 * (1.0 - 0.75 * In)) * Dt;
		T.Speed *= FMath::Max(0.0, 1.0 - 3.2 * In * Dt);
		T.Spin *= FMath::Max(0.0, 1.0 - 4.0 * Dt);
		T.Wet += Dt;
	}
	else T.Speed.Z -= 980.0 * Dt;
	T.Speed = T.Speed.GetClampedToMaxSize(2500.0);
	FVector Go = T.Speed * Dt;
	for (int32 I = 0; I < 3 && !Go.IsNearlyZero(0.001); ++I)
	{
		FHitResult Hit;
		if (!Sweep(T, T.At + Go, Hit, T.Slim)) { T.At += Go; break; }
		if (Hit.bStartPenetrating) { T.At += Hit.Normal * FMath::Min(Hit.PenetrationDepth + 0.2, 6.0); T.Speed -= Hit.Normal * FMath::Min(0.0, T.Speed | Hit.Normal); break; }
		T.At = Hit.Location + Hit.Normal * 0.1;
		const double Into = T.Speed | Hit.Normal;
		const double Loud = -Into;
		if (Loud > 260.0 && !T.bLoud)
		{
			// What falls hard is heard where it falls, not where the hand was.
			T.bLoud = true;
			if (AshRules::IsNew(EAshRule::Stealth)) AshStealth::Noise(A->GetWorld(), T.At, ash::items::fallReach(T.Weight, float(Loud)));
		}
		const FVector Along = T.Speed - Hit.Normal * Into;
		T.Speed = Along * (Hit.ImpactNormal.Z > 0.6 ? FMath::Max(0.0, 1.0 - 7.0 * FMath::Max(Dt, 0.016f)) : 0.85) - Hit.Normal * Into * (Loud > 120.0 ? 0.28 : 0.0);
		Go = (Go * (1.0 - Hit.Time));
		Go -= Hit.Normal * (Go | Hit.Normal);
		if (Hit.ImpactNormal.Z > 0.6) T.bLanded = true;
	}
	if (T.bLanded || Under > 0.3) T.Rot = FMath::QInterpTo(T.Rot, FQuat(FVector::UpVector, T.Rot.Rotator().Yaw * UE_DOUBLE_PI / 180.0), Dt, 12.f);
	else if (!T.Spin.IsNearlyZero()) T.Rot = FQuat(T.Spin.GetSafeNormal(), T.Spin.Size() * Dt) * T.Rot;
	Put(T);
	if (T.At.Z < T.Start.GetLocation().Z - 6000.0)  // through the world: back where it was
	{
		T.Rot = T.Start.GetRotation();
		T.At = T.Start.GetLocation() + T.Rot.RotateVector(T.Middle);
		return false;
	}
	const bool bAfloat = T.bFloats && Under > 0.0 && T.Wet > 3.f && FMath::Abs(T.Speed.Z) < 6.0;
	T.Still = T.Speed.Size() < 14.0 || bAfloat ? T.Still + Dt : 0.f;
	return T.Still < 0.3f && T.Age < 14.f;
}

// What was laid on something that is there no more (a pack's boat, a lid) falls again. Near the player only, now and then.
void Settle(UWorld* W, const APawn* P)
{
	const UAshReferenceState* State = UAshReferenceState::Get(P);
	if (!State) return;
	const float Surface = Water(W);
	for (TObjectIterator<UAshReferenceComponent> It; It; ++It)
	{
		AActor* A = It->GetOwner();
		if (!A || It->GetWorld() != W || It->IsDisabled() || FVector::DistSquared(A->GetActorLocation(), P->GetActorLocation()) > FMath::Square(3000.0)) continue;
		if (!State->Flags.Contains(TEXT("laid|") + It->Key()) || Grip.Loose.ContainsByPredicate([A](const FThing& L) { return L.Actor == A; }) || (Grip.bHeld && Grip.Thing.Actor == A)) continue;
		FThing T;
		T.Actor = A;
		T.Ref = *It;
		T.Start = A->GetActorTransform();
		if (!Measure(T)) continue;
		T.Lies = T.Rot;
		T.Weight = WeightOf(W->GetGameInstance(), *It, T.bFloats, T.Half);
		FHitResult Hit;
		if (Sweep(T, T.At - FVector(0, 0, 8), Hit) || (T.bFloats && FMath::Abs(T.At.Z - Surface) < 40.0)) continue;
		T.bLanded = true;
		A->SetActorEnableCollision(false);
		Grip.Loose.Add(MoveTemp(T));
	}
}

void Say(UGameInstance* GI, const TCHAR* Text) {
 if (UAshMessageSubsystem* M = UAshMessageSubsystem::Get(GI)) M->Show(Text); }

int32 Strength(UGameInstance* GI)
{
	UAshCombatSubsystem* Cb = GI->GetSubsystem<UAshCombatSubsystem>();
	return Cb ? Cb->PlayerStats().attributes[ash::character::Strength] : 40;
}

TOptional<float> GroundAt(const AActor* A, const FVector& At)
{
	FCollisionQueryParams Q(SCENE_QUERY_STAT(AshHold), false, A);
	Q.AddIgnoredActor(UGameplayStatics::GetPlayerPawn(A, 0));
	FHitResult Hit;
	if (!A->GetWorld()->LineTraceSingleByObjectType(Hit, At + FVector(0, 0, 90), At - FVector(0, 0, 400), FCollisionObjectQueryParams(ECC_WorldStatic), Q)) return {};
	return float(Hit.ImpactPoint.Z);
}

// One step of a limp body: its joints go, its place goes with its hips, and its bones lie as the joints say.
void Trail(FThing& T, float Dt)
{
	AActor* A = T.Actor.Get();
	UAshPoseComponent* Body = A ? A->FindComponentByClass<UAshPoseComponent>() : nullptr;
	if (!Body || !T.Limp) return;
	T.Limp->Surface = Water(A->GetWorld());
	T.Limp->Step(*Body, Dt);
	const FVector Hips = T.Limp->Middle();
	const TOptional<float> G = GroundAt(A, Hips);
	// (in the air its place is where its hips are)
	// (Moved, not teleported: a teleport makes the engine forget where the bones were, and whoever was dragged or fell drew a trail; the owner, 31 December.)
	A->SetActorLocation(FVector(Hips.X, Hips.Y, G && FMath::Abs(*G - Hips.Z) < 120.f ? *G + T.Foot : T.bFell || Hips.Z < T.Limp->Surface + 30.f ? Hips.Z - 60.0 : A->GetActorLocation().Z), false, nullptr, ETeleportType::None);
	Body->Lie(T.Limp->Slack(*Body));
}

void KeepBody(FThing& T)
{
	Keep(T);
	AActor* A = T.Actor.Get();
	const UAshPoseComponent* Body = A ? A->FindComponentByClass<UAshPoseComponent>() : nullptr;
	UAshReferenceState* State = A ? UAshReferenceState::Get(A) : nullptr;
	if (Body && State && T.Limp && T.Ref.IsValid()) State->Slack.Add(T.Ref->Key(), T.Limp->Slack(*Body));
}

void Lift(UGameInstance* GI, APlayerController* PC)
{
	UAshReferenceComponent* R = Grip.Wanted.Get();
	Grip.Since = -1.f;
	if (!R || !R->GetOwner() || !PC->GetPawn()) return;
	FThing T;
	T.Actor = R->GetOwner();
	T.Ref = R;
	T.Start = R->GetOwner()->GetActorTransform();
	T.bBody = Dead(R);
	if (T.bBody)
	{
		const TOptional<float> G = GroundAt(R->GetOwner(), T.Start.GetLocation());
		T.Foot = G ? FMath::Clamp(float(T.Start.GetLocation().Z) - *G, -20.f, 130.f) : 0.f;
		T.Weight = 60.f;
		if (const UAshPoseComponent* Body = R->GetOwner()->FindComponentByClass<UAshPoseComponent>())
		{
			T.Limp = MakeShared<FAshLimpBody>();
			if (!T.Limp->Begin(*Body)) T.Limp.Reset();
			else T.Limp->Start(*const_cast<UAshPoseComponent*>(Body));
		}
		Grip.Bodies.RemoveAll([&](const FThing& B) { return B.Actor == T.Actor; });
	}
	else
	{
		if (!Measure(T)) return;
		T.Lies = T.Rot;
		T.Homes.Add(T.Start);
		if (!R->PlacedAt.Equals(FTransform::Identity) && FVector::Dist(R->PlacedAt.GetLocation(), T.Start.GetLocation()) > 2.0)
			T.Homes.Add(FTransform(R->PlacedAt.GetRotation(), R->PlacedAt.GetLocation(), T.Start.GetScale3D()));
		T.Weight = WeightOf(GI, R, T.bFloats, T.Half);
		if (T.Weight > ash::items::liftsUpTo(Strength(GI))) { Say(GI, TEXT("That is too heavy for you to lift.")); return; }
	}
	if (USceneComponent* Root = R->GetOwner()->GetRootComponent()) Root->SetMobility(EComponentMobility::Movable);
	Grip.Loose.RemoveAll([&](const FThing& L) { return L.Actor == T.Actor; });
	FVector Eye;
	FRotator Way;
	AshView::Aim(PC, Eye, Way);
	if (T.Limp) T.Limp->TakeHold(Eye, Way.Vector());
	Grip.Far = FMath::Clamp(float(FVector::Dist(Eye, T.At)), 70.f + float(T.Half.GetMax()), 190.f);
	Grip.Yaw = 0.f;
	Grip.Caught = 0.f;
	Grip.bHeld = true;
	Grip.Thing = T;
	if (!T.bBody) R->GetOwner()->SetActorEnableCollision(false);
	UE_LOG(LogAshHold, Display, TEXT("%s %s (%.1f%s)"), T.bBody ? TEXT("Drags") : TEXT("Lifts"), *R->BaseId.ToString(), T.Weight, T.bFloats ? TEXT(", floats") : TEXT(""));
}

void Carry(UGameInstance* GI, APlayerController* PC, float Dt)
{
	FThing& T = Grip.Thing;
	AActor* A = T.Actor.Get();
	const APawn* P = PC->GetPawn();
	if (!A || !T.Ref.IsValid() || T.Ref->IsDisabled() || !P) { Grip.bHeld = false; return; }
	const UAshCombatSubsystem* Cb = GI->GetSubsystem<UAshCombatSubsystem>();
	if (Cb && Cb->IsPlayerDead()) { AshHold::LetGo(); return; }
	if (FVector::Dist(T.Start.GetLocation(), A->GetActorLocation()) > kTooFar) { AshHold::LetGo(); return; }
	if (T.bBody)
	{
		if (T.Limp)
		{
			FVector Eye;
			FRotator Way;
			AshView::Aim(PC, Eye, Way);
			const double Feet = P->GetActorLocation().Z - P->GetDefaultHalfHeight();
			FVector Hand = P->GetActorLocation() + Way.Vector().GetSafeNormal2D() * 112.0;
			Hand.Z = FMath::Clamp((Eye + Way.Vector() * 110.0).Z, Feet + 22.0, Feet + 58.0);  // dragged, not carried
			if (const double Top = Water(A->GetWorld()) - 12.0; Hand.Z < Top) Hand.Z = Top;  // towed along the surface
			T.Limp->Hand(Hand);
			Trail(T, Dt);
			Grip.Caught = FVector::Dist(T.Limp->Held(), Hand) > 130.0 ? Grip.Caught + Dt : 0.f;
			if (Grip.Caught > 1.f) AshHold::LetGo();  // it is stuck somewhere
			return;
		}
		// It comes along behind the hand as one goes, and lies on whatever is under it.
		const FVector At = A->GetActorLocation(), From = P->GetActorLocation();
		FVector Off = At - From;
		Off.Z = 0.0;
		if (FVector::Dist(At, From) > 420.0) { AshHold::LetGo(); return; }
		if (Off.Size() <= kDragArm) return;
		FVector To = From + Off.GetSafeNormal() * kDragArm;
		To = At + (To - At).GetClampedToMaxSize2D(260.0 * Dt);
		const TOptional<float> G = GroundAt(A, FVector(To.X, To.Y, At.Z - T.Foot));
		if (!G || FMath::Abs(*G - (At.Z - T.Foot)) > 70.f) return;
		A->SetActorLocation(FVector(To.X, To.Y, *G + T.Foot), false, nullptr, ETeleportType::None);
		return;
	}
	FVector Eye;
	FRotator Way;
	AshView::Aim(PC, Eye, Way);
	if (Grip.bTurn) Grip.Yaw += 120.f * Dt;
	if (Grip.bTurn) T.Rot = FQuat(FVector::UpVector, FMath::DegreesToRadians(120.0 * Dt)) * T.Rot;
	const FVector To = Eye + Way.Vector() * Grip.Far - FVector(0, 0, 6);
	T.bAway |= FVector::Dist(To, MiddleAt(T, T.Homes[0])) > 30.0;
	if (const int32 Home = HomeAhead(T, Eye, Way.Vector(), Grip.Far); Home != INDEX_NONE)
	{
		if (T.Home == INDEX_NONE) T.Carried = T.Rot;
		T.Home = Home;
		const float Quick = FMath::Min(1.f, 14.f * Dt);
		T.Rot = FQuat::Slerp(T.Rot, T.Homes[Home].GetRotation(), Quick);
		T.At = FMath::Lerp(T.At, MiddleAt(T, T.Homes[Home]), double(Quick));
		Put(T);
		Grip.Caught = 0.f;
		return;
	}
	if (T.Home != INDEX_NONE) { T.Rot = T.Carried; T.Home = INDEX_NONE; }
	const double Fast = 900.0 / (1.0 + T.Weight / 25.0);
	FVector Go = (To - T.At).GetClampedToMaxSize(FMath::Min((To - T.At).Size() * FMath::Min(1.0, 14.0 * Dt), Fast * Dt));
	for (int32 I = 0; I < 3 && !Go.IsNearlyZero(0.01); ++I)
	{
		FHitResult Hit;
		if (!SweepInHand(T, T.At + Go, Hit)) { T.At += Go; break; }
		if (Hit.bStartPenetrating) { T.At += Hit.Normal * FMath::Min(Hit.PenetrationDepth + 0.2, 4.0) + FVector(0, 0, 0.5); break; }
		T.At = Hit.Location + Hit.Normal * 0.1;
		Go *= 1.0 - Hit.Time;
		Go -= Hit.Normal * (Go | Hit.Normal);
	}
	Put(T);
	T.Speed = FVector::ZeroVector;
	Grip.Caught = FVector::Dist(T.At, To) > 150.0 ? Grip.Caught + Dt : 0.f;
	if (Grip.Caught > 0.7f) AshHold::LetGo();  // caught on something, or left behind
}

void Loosen(FThing T)
{
	if (T.Lies.Equals(FQuat::Identity)) T.Lies = T.Rot;
	Grip.Loose.Add(MoveTemp(T));
}
}  // namespace

bool AshHold::CanLift(UGameInstance* GI, const UAshReferenceComponent* R)
{
	const UAshInventorySubsystem* Inv = Bag(GI);
	return AshRules::IsNew(EAshRule::Objects) && Inv && R && R->GetOwner() && !R->IsDisabled() && (Dead(R) || Inv->IsItem(R));
}

bool AshHold::Press(APlayerController* PC, float Reach)
{
	UGameInstance* GI = PC ? PC->GetGameInstance() : nullptr;
	const UAshScriptSubsystem* Sc = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	if (!Sc || !AshRules::IsNew(EAshRule::Objects)) return false;
	if (Grip.bHeld) LetGo();
	UAshReferenceComponent* R = Sc->FindActivationTarget(PC, Reach);
	if (!CanLift(GI, R)) return false;
	Grip.Wanted = R;
	Grip.Since = 0.f;
	return true;
}

bool AshHold::Release(APlayerController* PC)
{
	const bool bTap = Grip.Since >= 0.f;
	Grip.Since = -1.f;
	if (Grip.bHeld) LetGo();
	return bTap;
}

bool AshHold::Holding() { return Grip.bHeld; }
void AshHold::Turn(bool bOn) { Grip.bTurn = bOn && Grip.bHeld; }

void AshHold::LetGo()
{
	if (!Grip.bHeld) return;
	UE_LOG(LogAshHold, Display, TEXT("Lets go of %s"), *Held());
	Grip.bHeld = Grip.bTurn = false;
	if (Grip.Thing.bBody)
	{
		KeepBody(Grip.Thing);
		if (Grip.Thing.Limp) { Grip.Thing.Limp->LetGo(); Grip.Thing.Age = 0.f; Grip.Bodies.Add(Grip.Thing); }
	}
	else if (FThing& T = Grip.Thing; T.Home != INDEX_NONE && T.Actor.IsValid() && T.Ref.IsValid())
	{
		// Put back: just as it stood, and nothing about it is ours any more.
		T.Actor->SetActorTransform(T.Homes[T.Home], false, nullptr, ETeleportType::None);
		T.Actor->SetActorEnableCollision(true);
		Keep(T);
		if (FVector::Dist(T.Homes[T.Home].GetLocation(), T.Ref->PlacedAt.GetLocation()) < 2.0)
			if (UAshReferenceState* State = UAshReferenceState::Get(T.Actor.Get())) State->Flags.Remove(TEXT("laid|") + T.Ref->Key());
		UE_LOG(LogAshHold, Display, TEXT("%s is put back"), *T.Ref->BaseId.ToString());
	}
	else
	{
		// Set down upright, not dropped tumbling; as slim as the gap it was put into asks for.
		T.bLanded = true;
		FHitResult Hit;
		for (const double Size : {0.92, 0.75, 0.6}) { T.Slim = Size; if (!Sweep(T, T.At + FVector(0, 0, 0.05), Hit, Size)) break; }
		Loosen(T);
	}
}

void AshHold::Throw()
{
	if (!Grip.bHeld) return;
	if (Grip.Thing.bBody) { LetGo(); return; }
	AActor* A = Grip.Thing.Actor.Get();
	APlayerController* PC = A ? A->GetWorld()->GetFirstPlayerController() : nullptr;
	Grip.bHeld = Grip.bTurn = false;
	if (!PC) return;
	FVector Eye;
	FRotator Way;
	AshView::Aim(PC, Eye, Way);
	FThing T = Grip.Thing;
	T.Speed = Way.Vector() * ash::items::throwSpeed(Strength(A->GetGameInstance()), T.Weight) + FVector(0, 0, 120);
	T.Spin = FRotationMatrix(Way).GetScaledAxis(EAxis::Y) * 7.0;
	Loosen(MoveTemp(T));
}

float AshHold::Pace()
{
	return !Grip.bHeld ? 1.f : Grip.Thing.bBody ? 0.5f : 1.f - 0.4f * FMath::Clamp(Grip.Thing.Weight / 40.f, 0.f, 1.f);
}

FString AshHold::Words()
{
	if (!Grip.bHeld) return FString();
	if (Grip.Thing.Home != INDEX_NONE) return TEXT("Let go: put it back");
	const bool bPad = AshPad::Active();
	if (Grip.Thing.bBody) return TEXT("Let go: leave it here");
	return bPad ? AshPad::Say(TEXT("Let go: set it down    RT: throw it    LT: turn it"))
		: FString::Printf(TEXT("Let go: set it down    %s: throw it    %s: turn it"), *AshOptions::KeyName(TEXT("Attack")), *AshOptions::KeyName(TEXT("Block")));
}

void AshHold::Strike(APlayerController* PC, float Reach, float Hard)
{
	UGameInstance* GI = PC ? PC->GetGameInstance() : nullptr;
	const UAshScriptSubsystem* Sc = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	UAshReferenceComponent* R = Sc && AshRules::IsNew(EAshRule::Objects) ? Sc->FindActivationTarget(PC, Reach) : nullptr;
	const UAshInventorySubsystem* Inv = Bag(GI);
	if (!R || !Inv || !Inv->IsItem(R) || R->IsDisabled() || Grip.Loose.ContainsByPredicate([R](const FThing& L) { return L.Ref == R; })) return;
	FThing T;
	T.Actor = R->GetOwner();
	T.Ref = R;
	T.Start = R->GetOwner()->GetActorTransform();
	if (!Measure(T)) return;
	T.Lies = T.Rot;
	T.Weight = WeightOf(GI, R, T.bFloats, T.Half);
	if (USceneComponent* Root = R->GetOwner()->GetRootComponent()) Root->SetMobility(EComponentMobility::Movable);
	R->GetOwner()->SetActorEnableCollision(false);
	FVector Eye;
	FRotator Way;
	AshView::Aim(PC, Eye, Way);
	const float By = ash::items::throwSpeed(Strength(GI), T.Weight) * 0.45f * Hard;
	T.Speed = Way.Vector().GetSafeNormal2D() * By + FVector(0, 0, 0.35 * By);
	T.Spin = FRotationMatrix(Way).GetScaledAxis(EAxis::Y) * 5.0;
	Grip.Loose.Add(MoveTemp(T));
}

bool AshHold::Collapse(AActor* Dead, const AActor* By)
{
	constexpr int32 kMostAtOnce = 8;
	constexpr double kSeen = 8000.0;  // cm: further off the original's movement does
	const UWorld* W = Dead ? Dead->GetWorld() : nullptr;
	const APawn* P = W ? UGameplayStatics::GetPlayerPawn(W, 0) : nullptr;
	UAshPoseComponent* Body = Dead ? Dead->FindComponentByClass<UAshPoseComponent>() : nullptr;
	UAshReferenceComponent* Ref = Dead ? Dead->FindComponentByClass<UAshReferenceComponent>() : nullptr;
	if (!P || !Body || !Ref || !Body->bPosed || !AshRules::IsNew(EAshRule::Objects) || Grip.Bodies.Num() >= kMostAtOnce) return false;
	if (FVector::DistSquared(P->GetActorLocation(), Dead->GetActorLocation()) > FMath::Square(kSeen)) return false;
	FThing T;
	T.Actor = Dead;
	T.Ref = Ref;
	T.Start = Dead->GetActorTransform();
	T.bBody = T.bFell = true;
	T.Weight = 60.f;
	T.Limp = MakeShared<FAshLimpBody>();
	if (!T.Limp->Begin(*Body)) return false;
	T.Limp->Start(*Body);
	FVector Way = By && By != Dead ? (Dead->GetActorLocation() - By->GetActorLocation()).GetSafeNormal2D() : FVector::ZeroVector;
	if (Way.IsNearlyZero()) Way = FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f).Vector();
	Way = Way.RotateAngleAxis(FMath::FRandRange(-25.f, 25.f), FVector::UpVector);
	T.Limp->Push(Way * FMath::FRandRange(110.f, 190.f) + FVector(0, 0, FMath::FRandRange(-20.f, 40.f)));
	if (USceneComponent* Root = Dead->GetRootComponent()) Root->SetMobility(EComponentMobility::Movable);
	if (Grip.World != W) { Grip = FHeld(); Grip.World = const_cast<UWorld*>(W); }
	Grip.Bodies.Add(MoveTemp(T));
	UE_LOG(LogAshHold, Display, TEXT("%s goes limp"), *Ref->BaseId.ToString());
	return true;
}

void AshHold::Tick(UGameInstance* GI, float DeltaTime)
{
	UWorld* W = GI ? GI->GetWorld() : nullptr;
	if (!W) return;
	if (Grip.World != W) { Grip = FHeld(); Grip.World = W; }  // another place: what was held stayed behind
	if (UGameplayStatics::IsGamePaused(W)) return;
	APlayerController* PC = W->GetFirstPlayerController();
	const UAshScriptSubsystem* Sc = GI->GetSubsystem<UAshScriptSubsystem>();
	if (Grip.bHeld && (!PC || !PC->GetPawn() || (Sc && Sc->IsMenuMode()))) LetGo();
	if (Grip.Since >= 0.f && PC && (Grip.Since += DeltaTime) > kTap) Lift(GI, PC);
	if ((Grip.SettleIn -= DeltaTime) <= 0.f && PC && PC->GetPawn()) { Grip.SettleIn = 2.f; Settle(W, PC->GetPawn()); }
	if (Grip.bHeld && PC) Carry(GI, PC, FMath::Min(DeltaTime, 0.05f));
	for (int32 I = Grip.Bodies.Num() - 1; I >= 0; --I)
	{
		FThing& B = Grip.Bodies[I];
		if (!B.Actor.IsValid() || !Dead(B.Ref.Get())) { Grip.Bodies.RemoveAtSwap(I); continue; }
		if (Sc && Sc->IsMenuMode()) { B.Limp->Halt(); continue; }  // menus stop the world
		Trail(B, DeltaTime);
		if (!B.Limp->AtRest() && (B.Age += DeltaTime) < (B.Limp->Middle().Z < B.Limp->Surface + 20.f ? 25.f : 10.f)) continue;  // (from the bottom up it takes a while)
		KeepBody(B);
		Grip.Bodies.RemoveAtSwap(I);
	}
	for (int32 I = Grip.Loose.Num() - 1; I >= 0; --I)
	{
		FThing& T = Grip.Loose[I];
		bool bGoes = true;
		// Small steps, so that nothing falls through a table; no more than a tenth of a second at once.
		for (float Left = FMath::Min(DeltaTime, 0.1f); Left > 0.f && bGoes; Left -= 1.f / 60.f) bGoes = Step(T, FMath::Min(Left, 1.f / 60.f));
		if (bGoes) continue;
		Rest(T);
		Grip.Loose.RemoveAtSwap(I);
	}
}

FString AshHold::Held() { return Grip.bHeld && Grip.Thing.Ref.IsValid() ? Grip.Thing.Ref->BaseId.ToString() : FString(TEXT("nothing")); }
int32 AshHold::Awake() { return Grip.Loose.Num() + Grip.Bodies.Num(); }

// Ash.Loosen <id>: let that thing go where it is, as if set down (tests).
static FAutoConsoleCommandWithWorldAndArgs GAshLoosenCmd(TEXT("Ash.Loosen"), TEXT("Ash.Loosen [here] <id>: let that thing fall or float from where it is, or from before the player (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		FString Id = FString::Join(A, TEXT(" "));
		const bool bHere = Id.RemoveFromStart(TEXT("here "));
		for (TObjectIterator<UAshReferenceComponent> It; It; ++It)
		{
			if (It->GetWorld() != W || !It->GetOwner() || !It->BaseId.ToString().Equals(Id, ESearchCase::IgnoreCase)) continue;
			FThing T;
			T.Actor = It->GetOwner();
			T.Ref = *It;
			T.Start = It->GetOwner()->GetActorTransform();
			if (!Measure(T)) return;
			T.Lies = T.Rot;
			T.bLanded = true;
			T.Weight = WeightOf(W->GetGameInstance(), *It, T.bFloats, T.Half);
			if (const APawn* P = bHere ? UGameplayStatics::GetPlayerPawn(W, 0) : nullptr) T.At = P->GetActorLocation() + P->GetActorForwardVector() * 120.0 - FVector(0, 0, 60);
			if (USceneComponent* Root = It->GetOwner()->GetRootComponent()) Root->SetMobility(EComponentMobility::Movable);
			It->GetOwner()->SetActorEnableCollision(false);
			Grip.Loose.Add(MoveTemp(T));
			return;
		}
	}));

// Ash.HoldCheck: how many of the things lying here could be put back where they lie, and what is in the way of the others.
static FAutoConsoleCommandWithWorldAndArgs GAshHoldCheckCmd(TEXT("Ash.HoldCheck"), TEXT("Ash.HoldCheck: which things of the loaded place would find room where they lie, by the size they are tried with (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* W)
	{
		int32 All = 0, Fit[3] = {}, House[3] = {};
		const double Sizes[3] = {0.92, 0.75, 0.55};
		for (TObjectIterator<UAshReferenceComponent> It; It; ++It)
		{
			if (It->GetWorld() != W || !It->GetOwner() || !AshHold::CanLift(W->GetGameInstance(), *It) || Dead(*It)) continue;
			FThing T;
			T.Actor = It->GetOwner();
			T.Ref = *It;
			if (!Measure(T)) continue;
			T.Lies = T.Rot;
			++All;
			for (int32 I = 0; I < 3; ++I)
			{
				FHitResult Hit;
				if (!Sweep(T, T.At + FVector(0, 0, 0.05), Hit, Sizes[I])) { ++Fit[I]; continue; }
				const UAshReferenceComponent* R = Hit.GetActor() ? Hit.GetActor()->FindComponentByClass<UAshReferenceComponent>() : nullptr;
				const bool bThing = R && AshHold::CanLift(W->GetGameInstance(), R);
				if (!bThing) ++House[I];
				if (I == 2) UE_LOG(LogAshHold, Display, TEXT("HoldCheck: %s (%s) is in %s by %.1f"), *It->BaseId.ToString(), *Room(T).ToCompactString(), R ? *R->BaseId.ToString() : *GetNameSafe(Hit.GetActor()), Hit.PenetrationDepth);
			}
		}
		for (int32 I = 0; I < 3; ++I) UE_LOG(LogAshHold, Display, TEXT("HoldCheck: at %.2f of their size %d of %d fit; %d stand in the house, %d in other things"), Sizes[I], Fit[I], All, House[I], All - Fit[I] - House[I]);
	}));

// Ash.AimHome: look at where the thing in the hand was placed by the data (tests).
static FAutoConsoleCommandWithWorldAndArgs GAshAimHomeCmd(TEXT("Ash.AimHome"), TEXT("Ash.AimHome: look at the place where the thing in the hand belongs (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* W)
	{
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		const FThing& T = Grip.Thing;
		if (!PC || !Grip.bHeld || T.Homes.IsEmpty()) return;
		FVector Eye;
		FRotator Way;
		AshView::Aim(PC, Eye, Way);
		const FVector At = MiddleAt(T, T.Homes.Last());
		PC->SetControlRotation((At - Eye).Rotation());
		UE_LOG(LogAshHold, Display, TEXT("AimHome: at %s, %.0f cm from the eye (held at %.0f), its half %s, away %d"), *At.ToCompactString(), FVector::Dist(At, Eye), Grip.Far, *T.Half.ToCompactString(), T.bAway);
	}));
