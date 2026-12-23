#include "AshWanderComponent.h"

#include "Animation/AnimSequence.h"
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
	Mesh = Owner ? Owner->FindComponentByClass<USkeletalMeshComponent>() : nullptr;
	if (!Mesh || !Idle) { SetComponentTickEnabled(false); return; }
	Owner->GetRootComponent()->SetMobility(EComponentMobility::Movable);
	Home = Owner->GetActorLocation();
	if (const TOptional<float> G = GroundBelow(Home)) FootOffset = float(Home.Z) - *G;
	StartIdle(false);
	// Neighbours start out of step.
	Timer = FMath::FRandRange(0.f, MaxIdleSeconds);
	if (Playing) Mesh->SetPosition(FMath::FRandRange(0.f, Playing->GetPlayLength()), false);
	bool bVariants = false;
	for (int32 I = 0; I < IdleVariants.Num() && I < IdleChances.Num(); ++I) bVariants |= IdleVariants[I] && IdleChances[I] > 0;
	if (!CanWander() && !bVariants) SetComponentTickEnabled(false);
}

void UAshWanderComponent::Play(UAnimSequence* Anim, bool bLoop)
{
	if (!Anim || (Anim == Playing && bLoop)) return;
	Playing = Anim;
	Mesh->PlayAnimation(Anim, bLoop);
}

UAnimSequence* UAshWanderComponent::PickVariant() const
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

void UAshWanderComponent::StartIdle(bool bAllowVariant)
{
	if (bAllowVariant)
		if (UAnimSequence* V = PickVariant())
		{
			State = EState::Variant;
			UE_LOG(LogAshWander, Verbose, TEXT("%s plays %s"), *GetOwner()->GetActorNameOrLabel(), *V->GetName());
			Timer = V->GetPlayLength();
			Play(V, false);
			return;
		}
	State = EState::Idle;
	Timer = FMath::FRandRange(MinIdleSeconds, MaxIdleSeconds);
	Play(Idle);
}

bool UAshWanderComponent::StartWalk()
{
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

TOptional<float> UAshWanderComponent::GroundBelow(const FVector& At) const
{
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AshWanderGround), false, GetOwner());
	const FVector From(At.X, At.Y, At.Z + 150.f), To(At.X, At.Y, At.Z - 600.f);
	if (GetWorld()->LineTraceSingleByChannel(Hit, From, To, ECC_Visibility, Params)) return float(Hit.ImpactPoint.Z);
	return {};
}

void UAshWanderComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	AActor* Owner = GetOwner();
	if (!Owner || !Mesh) return;

	switch (State)
	{
		case EState::Variant:
			Timer -= DeltaTime;
			if (Timer <= 0.f) StartIdle(false);
			return;
		case EState::Idle:
			Timer -= DeltaTime;
			if (Timer > 0.f) return;
			// Half the time wander (if allowed), otherwise idle on, maybe with a variant (I).
			if (CanWander() && FMath::RandBool() && StartWalk()) return;
			StartIdle(true);
			return;
		default: break;
	}

	FVector Loc = Owner->GetActorLocation();
	FVector ToTarget = Target - Loc;
	ToTarget.Z = 0.f;
	const float Remaining = float(ToTarget.Size());
	const float Speed = WalkSpeed * float(Owner->GetActorScale3D().Z);
	if (Remaining < FMath::Max(10.f, Speed * DeltaTime)) { StartIdle(true); return; }

	// Turn towards the target. Positive yaw turns clockwise seen from above, i.e. to the right.
	const float WantYaw = float(ToTarget.Rotation().Yaw) + ForwardYawOffset;
	FRotator Rot = Owner->GetActorRotation();
	const float Delta = FMath::FindDeltaAngleDegrees(float(Rot.Yaw), WantYaw);
	const float Step = FMath::Clamp(Delta, -TurnRateDegrees * DeltaTime, TurnRateDegrees * DeltaTime);
	Owner->SetActorRotation(FRotator(0.f, float(Rot.Yaw) + Step, 0.f));
	if (State == EState::Turn)
	{
		// Turn in place with the turn clip until roughly facing the target, then walk.
		if (FMath::Abs(Delta) > 20.f)
		{
			UAnimSequence* T = Delta > 0.f ? TurnRight.Get() : TurnLeft.Get();
			if (T && T != Playing) UE_LOG(LogAshWander, Verbose, TEXT("%s turns %s (%.0f deg)"), *GetOwner()->GetActorNameOrLabel(), Delta > 0.f ? TEXT("right") : TEXT("left"), Delta);
			Play(T ? T : Idle.Get());
			return;
		}
		State = EState::Walk;
		Play(Walk);
	}
	if (FMath::Abs(Delta) > 60.f) { State = EState::Turn; return; }

	const FVector Dir = ToTarget / Remaining;
	const FVector Next = Loc + Dir * Speed * DeltaTime;
	// Blocked: a wall at knee-to-chest height ahead, or no ground, or a step of more than 45 cm, or deep water.
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AshWanderAhead), false, Owner);
	const float Ground = float(Loc.Z) - FootOffset;
	const FVector Eye(Loc.X, Loc.Y, Ground + 60.f);
	const bool bWall = GetWorld()->LineTraceSingleByChannel(Hit, Eye, Eye + Dir * 60.f, ECC_Visibility, Params);
	const TOptional<float> G = GroundBelow(FVector(Next.X, Next.Y, Ground + FootOffset));
	if (bWall || !G || FMath::Abs(*G - Ground) > 45.f || TooDeep(*G))
	{
		StuckTime += DeltaTime;
		if (StuckTime > 0.5f) StartIdle(false);
		return;
	}
	Owner->SetActorLocation(FVector(Next.X, Next.Y, *G + FootOffset));
}
