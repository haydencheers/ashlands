// People leap up a ledge, down from one and over a gap, in a fight and when they follow somebody (B-100). The movements are the data's own
// ("Jump", and one for each way of holding a weapon); when and how far is ours (spec/rules.md 18).
#include "AshCombatComponent.h"

#include "AshActors.h"
#include "AshActors.h"
#include "Engine/World.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshLeap, Log, All);

namespace
{
constexpr float kLeapUp = 120.f, kLeapDown = 350.f, kLeapLedge = 45.f;
}

bool UAshCombatComponent::LedgeAhead(const FVector& Dir, float Ground) const
{
	const FVector Loc = GetOwner()->GetActorLocation();
	const auto At = [&](float Ahead) { return GroundBelow(FVector(Loc.X + Dir.X * Ahead, Loc.Y + Dir.Y * Ahead, Ground + 5.f)); };
	const TOptional<float> Far = At(70.f);
	if (Far && FMath::Abs(*Far - Ground) < kLeapLedge) return false;
	// A steep slope or a stair goes up as much, but bit by bit.
	float Before = Ground;
	for (float Ahead : {25.f, 40.f, 55.f, 70.f})
	{
		const TOptional<float> G = At(Ahead);
		if (!G || FMath::Abs(*G - Before) > kLeapLedge) return true;
		Before = *G;
	}
	return false;
}

bool UAshCombatComponent::TryLeap(const FVector& Dir, float Ground, const FVector& Goal)
{
	const double Now = GetWorld()->GetTimeSeconds();
	const int32 Held = IsFighting() ? 1 + Grip() : 0;
	if (bCreature || bDead || bAfloat || bLaden || Now < NextLeap || !Jumps.IsValidIndex(Held) || !Jumps[Held]) return false;
	NextLeap = Now + 0.3;  // looked, and may look again
	AActor* Owner = GetOwner();
	const FVector Loc = Owner->GetActorLocation();
	const FCollisionQueryParams Q(SCENE_QUERY_STAT(AshLeap), false, Owner);
	bool bGap = false;
	// How much higher the one they go to stands. Without asking they hopped on and off an altar in their way for ever.
	const TOptional<float> There = GroundBelow(FVector(Goal.X, Goal.Y, Goal.Z + 5.f));
	const float Above = There ? *There - Ground : 0.f;
	for (float Ahead : {70.f, 105.f, 140.f, 180.f, 230.f})
	{
		const FVector To(Loc.X + Dir.X * Ahead, Loc.Y + Dir.Y * Ahead, Ground + 5.f);
		const TOptional<float> G = GroundBelow(To);
		const float Rise = G ? *G - Ground : -1000.f;
		if (Rise < -70.f) bGap = true;
		if (Rise > kLeapUp) return false;  // a wall
		const bool bUp = Rise > kLeapLedge, bDown = Rise < -70.f && Rise > -kLeapDown && Ahead > 100.f, bOver = bGap && FMath::Abs(Rise) <= kLeapLedge;
		if ((bUp && Above < kLeapLedge) || (bDown && Above > -kLeapLedge)) continue;
		// A drop may be the near side of a gap: look on, and take the way down only if nothing better comes.
		if (!bUp && !bOver && !(bDown && Ahead > 200.f)) continue;
		if (!G || GroundUpright < 0.7f || Deep(*G)) continue;
		// Room for the head and the body on the way.
		const float High = Ground + FMath::Max(0.f, Rise) + 100.f;
		FHitResult Bar;
		const FCollisionShape Body = FCollisionShape::MakeSphere(28.f);
		if (GetWorld()->SweepSingleByChannel(Bar, FVector(Loc.X, Loc.Y, Ground + 100.f), FVector(Loc.X, Loc.Y, High + 1.f), FQuat::Identity, ECC_Visibility, Body, Q)) return false;
		if (GetWorld()->SweepSingleByChannel(Bar, FVector(Loc.X, Loc.Y, High), FVector(To.X, To.Y, High), FQuat::Identity, ECC_Visibility, Body, Q)) return false;
		LeapFrom = Loc;
		LeapTo = FVector(To.X, To.Y, *G + float(Loc.Z) - Ground);
		LeapAt = 0.f;
		LeapFor = 0.35f + Ahead * 0.0008f + FMath::Max(0.f, Rise) * 0.0015f + FMath::Max(0.f, -Rise) * 0.0012f;
		NextLeap = Now + LeapFor + 0.8;
		++Leaps;
		Playing = nullptr;
		Play(Jumps[Held], false);
		UE_LOG(LogAshLeap, Display, TEXT("%s leaps %.0f cm, %.0f up"), *Owner->GetActorNameOrLabel(), Ahead, Rise);
		return true;
	}
	return false;
}

bool UAshCombatComponent::Leap(float DeltaTime)
{
	if (LeapFor <= 0.f) return false;
	LeapAt = FMath::Min(LeapAt + DeltaTime, LeapFor);
	const float Share = LeapAt / LeapFor, Rise = float(LeapTo.Z - LeapFrom.Z);
	FVector At = FMath::Lerp(LeapFrom, LeapTo, Share);
	// A throw's curve: up first, whatever the end.
	At.Z = LeapFrom.Z + Rise * Share + (25.f + 0.35f * FMath::Abs(Rise)) * 4.f * Share * (1.f - Share);
	GetOwner()->SetActorLocation(At);
	if (Share >= 1.f) { LeapFor = 0.f; Playing = nullptr; }
	return true;
}
