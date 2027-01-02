#include "AshStray.h"
#include "AshRide.h"

#include "AshCells.h"
#include "AshCombatComponent.h"
#include "AshCompanions.h"
#include "AshReference.h"
#include "AshWanderComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshStray, Log, All);

namespace { constexpr double kFar = 300.0; }  // cm beyond their usual round (I)

void AshStray::Forget(UAshReferenceState& State, const FString& Key) { State.Strayed.Remove(Key); }

bool AshStray::OnTheirRound(const AActor& Who, const UAshReferenceComponent& Ref, const FVector& At)
{
	const UAshWanderComponent* Walk = Who.FindComponentByClass<UAshWanderComponent>();
	const FVector Put = Ref.PutAt.GetLocation();
	const double Round = Walk && Walk->PackageCode() == int32(UAshWanderComponent::EPackage::Wander) ? Walk->WanderDistance : 0.0;
	return FVector::Dist2D(At, Put) <= Round + kFar && FMath::Abs(At.Z - Put.Z) < kFar;
}

void AshStray::Keep(const AActor* Who, bool bExactly)
{
	const UAshCombatComponent* Body = Who ? Who->FindComponentByClass<UAshCombatComponent>() : nullptr;
	const UAshReferenceComponent* Ref = Body ? Who->FindComponentByClass<UAshReferenceComponent>() : nullptr;
	const UWorld* W = Who ? Who->GetWorld() : nullptr;
	UAshReferenceState* State = W && W->GetGameInstance() ? W->GetGameInstance()->GetSubsystem<UAshReferenceState>() : nullptr;
	// Those a plugin added have places of their own; the summoned do not stay.
	if (!Ref || !State || Ref->IsAdded() || Ref->Cell.EndsWith(TEXT("summon")) || Ref->PutAt.Equals(FTransform::Identity)) return;
	const FString Key = Ref->Key();
	// One's own mount is where it was left or called to, and nowhere else: brought here, it was put back at once to where it had been seen last.
	if (AshRide::IsMine(Ref)) { State->Strayed.Remove(Key); return; }
	if (Body->IsDead()) { State->Strayed.Remove(Key); return; }
	if (Ref->IsDisabled() || State->Companions.Contains(Key) || AshCompanions::Hunters().Contains(Key)) return;
	// Already on their way elsewhere, through a door or by a script.
	const FString Room = FAshCellBuilder::InteriorName(W);
	const FAshPlacement* Sent = State->Moved.Find(Key);
	const FString Theirs = Sent ? Sent->Cell : Ref->Cell;
	FString X, Y;
	const bool bLand = Theirs.Split(TEXT(","), &X, &Y) && X.IsNumeric() && Y.IsNumeric();
	if (Room.IsEmpty() ? !bLand : !Room.Equals(Theirs, ESearchCase::IgnoreCase)) return;
	const FVector At = Who->GetActorLocation(), Put = Ref->PutAt.GetLocation();
	const bool bStands = FVector::Dist(At, Put) < 15.0 && Who->GetActorQuat().AngularDistance(Ref->PutAt.GetRotation()) < 0.2;
	if (bExactly ? bStands : OnTheirRound(*Who, *Ref, At))
	{
		State->Strayed.Remove(Key);
		return;
	}
	State->Strayed.Add(Key, FTransform(Who->GetActorRotation(), At, Who->GetActorScale3D()));
	UE_LOG(LogAshStray, Verbose, TEXT("%s is kept %.0f m from their place"), *Ref->BaseId.ToString(), FVector::Dist(At, Put) / 100.0);
}

void AshStray::Return(AActor& Who, UAshReferenceComponent& Ref)
{
	Ref.PutAt = Who.GetActorTransform();
	const UGameInstance* GI = Who.GetGameInstance();
	const UAshReferenceState* State = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
	const FString Key = Ref.Key();
	if (!State || State->Dead.Contains(Key)) return;  // a body is laid down by its combat component
	if (const FTransform* Put = State->Posed.Find(Key)) { Who.SetActorTransform(*Put); Ref.PutAt = *Put; }
	if (const FTransform* Went = State->Strayed.Find(Key); Went && !AshRide::IsMine(&Ref)) Who.SetActorTransform(*Went);
}

void AshStray::KeepAll(UWorld* World)
{
	if (!World) return;
	for (const UAshCombatComponent* C : UAshCombatComponent::All(World)) Keep(C->GetOwner(), true);
}
