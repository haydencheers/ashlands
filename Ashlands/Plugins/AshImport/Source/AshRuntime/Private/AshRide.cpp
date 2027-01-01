#include "AshRide.h"

#include "AshActors.h"
#include "AshCombatComponent.h"
#include "AshBehind.h"
#include "AshCells.h"
#include "AshCombat.h"
#include "AshMessages.h"
#include "AshPlayer.h"
#include "AshReference.h"
#include "AshUnits.h"
#include "AshWorld.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "AshWanderComponent.h"
#include "Engine/SkinnedAsset.h"
#include "Engine/SkeletalMesh.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/UObjectIterator.h"

UAshRideComponent::UAshRideComponent() { PrimaryComponentTick.bCanEverTick = true; }

FAshSeat UAshRideComponent::SeatOf(const FString& Beast)
{
	FAshSeat S;
	if (Beast.Contains(TEXT("kagouti")))
	{
		S.Bone = TEXT("Bip01 Spine");
		S.Fore = -12.f;
		S.FootDown = 48.f;   // above its haunches
		S.FootFore = 20.f;
		S.HandUp = 26.f;
	}
	return S;
}

void UAshRideComponent::Mount(AActor* Beast)
{
	On = Beast;
	Back = Beast ? Beast->FindComponentByClass<UAshPoseComponent>() : nullptr;
	Rider = GetOwner()->FindComponentByClass<UAshPoseComponent>();
	if (!Back.IsValid() || !Rider.IsValid()) return;
	if (const UAshReferenceComponent* R = Beast->FindComponentByClass<UAshReferenceComponent>()) Seat = SeatOf(R->BaseId.ToString());
	Fit();
	Where = FVector::ZeroVector;
	AddTickPrerequisiteComponent(Back.Get());
	Rider->AddTickPrerequisiteComponent(this);
	Rider->Seat = Seat;
}

// The farthest point in which a line from From towards Way leaves the shape; less than nought: it does not meet it.
static double RideOut(const TArray<FVector>& Corners, const FVector& From, const FVector& Way)
{
	double Far = -1.0;
	for (int32 I = 0; I + 2 < Corners.Num(); I += 3)
	{
		const FVector A = Corners[I], E1 = Corners[I + 1] - A, E2 = Corners[I + 2] - A, P = Way ^ E2;
		const double Det = E1 | P;
		if (FMath::Abs(Det) < 1e-9) continue;
		const FVector T = From - A, Q = T ^ E1;
		const double U = (T | P) / Det, V = (Way | Q) / Det, D = (E2 | Q) / Det;
		if (U >= 0.0 && V >= 0.0 && U + V <= 1.0) Far = FMath::Max(Far, D);
	}
	return Far;
}

void UAshRideComponent::Fit()
{
	const UAshPoseComponent* B = Back.Get();
	const USkeletalMesh* Mesh = B ? Cast<USkeletalMesh>(B->GetSkinnedAsset()) : nullptr;
	const FSkeletalMeshRenderData* Data = Mesh ? Mesh->GetResourceForRendering() : nullptr;
	if (!Data || Data->LODRenderData.IsEmpty()) return;
	const FSkeletalMeshLODRenderData& L = Data->LODRenderData[0];
	const FPositionVertexBuffer& Points = L.StaticVertexBuffers.PositionVertexBuffer;
	const FRawStaticIndexBuffer16or32Interface* Index = L.MultiSizeIndexContainer.GetIndexBuffer();
	if (!Index || !Points.GetVertexData()) { UE_LOG(LogTemp, Warning, TEXT("Ride: the shape of the beast cannot be read")); return; }
	const double Scale = B->GetComponentScale().Z;
	TArray<FVector> Corners;
	Corners.Reserve(Index->Num());
	for (int32 I = 0; I < Index->Num(); ++I) Corners.Add(FVector(Points.VertexPosition(Index->Get(I))) * Scale);
	const FReferenceSkeleton& Bones = Mesh->GetRefSkeleton();
	FVector Bone = FVector::ZeroVector;
	FTransform Rest = FTransform::Identity;
	for (int32 I = Bones.FindBoneIndex(Seat.Bone); I != INDEX_NONE; I = Bones.GetParentIndex(I)) Rest = Rest * Bones.GetRefBonePose()[I];
	Bone = Rest.GetLocation() * Scale;
	// The back is highest anywhere under the seat.
	double Top = -1.0;
	const FVector Mid = Bone - FVector(0.0, Seat.Fore, 0.0);
	for (const double Y : {-14.0, -7.0, 0.0, 7.0, 14.0}) for (const double X : {-7.0, 0.0, 7.0}) Top = FMath::Max(Top, RideOut(Corners, Mid + FVector(X, Y, 0.0), FVector::UpVector));
	if (Top < 0.0) return;
	constexpr double kSeat = 11.0;  // from the skin to between the hip joints
	Seat.Up = float((Top + kSeat) / Scale);
	const FVector Hips = Mid + FVector(0.0, 0.0, Top + kSeat);
	// How far out it is at most between these heights below the hips, along the leg.
	const auto Wide = [&](double From, double To, double Ahead)
	{
		double Most = 0.0;
		for (double Z = From; Z <= To; Z += 6.0) for (const double Y : {-8.0, 0.0, 8.0}) for (const double Way : {-1.0, 1.0})
			Most = FMath::Max(Most, RideOut(Corners, FVector(0.0, Hips.Y - Ahead + Y, Hips.Z - Z), FVector(Way, 0.0, 0.0)));
		return Most;
	};
	Seat.KneeClear = float(Wide(14.0, 32.0, 22.0) + 8.0);
	// Not round the beast's own thighs: the feet hang before or above them.
	Seat.FootOut = FMath::Min(float(Wide(32.0, Seat.FootDown + 8.0, Seat.FootFore) + 8.0), Seat.KneeClear + 12.f);
	UE_LOG(LogTemp, Display, TEXT("Ride: back %.0f cm over the bone, %.0f wide at the knee, %.0f at the foot"), Top, Seat.KneeClear, Seat.FootOut);
}

void UAshRideComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	UAshPoseComponent *B = Back.Get(), *R = Rider.Get();
	if (bRiding)
	{
		if (!B || !On.IsValid()) { GetOff(); return; }
		Carry(DeltaTime);
		// Their body is there only while seen from behind, and is built anew with other clothes.
		const UAshBehindComponent* Own = GetOwner()->FindComponentByClass<UAshBehindComponent>();
		R = Own ? Own->GetBody() : nullptr;
	}
	if (!B || !R || !B->GetSkinnedAsset()) return;
	const FReferenceSkeleton& Bones = B->GetSkinnedAsset()->GetRefSkeleton();
	const int32 At = Bones.FindBoneIndex(Seat.Bone);
	if (At == INDEX_NONE) return;
	FTransform Rest = FTransform::Identity;
	for (int32 I = At; I != INDEX_NONE; I = Bones.GetParentIndex(I)) Rest = Rest * Bones.GetRefBonePose()[I];
	const FTransform Now = B->GetBoneTransformByName(Seat.Bone, EBoneSpaces::ComponentSpace);
	// Beasts face -Y, as people do.
	const FQuat Turned = Now.GetRotation() * Rest.GetRotation().Inverse();
	const FVector Here = Now.GetLocation() + Turned.RotateVector(FVector(0.0, -Seat.Fore, 0.0)) + FVector(0.0, 0.0, Seat.Up);
	const FQuat Tilts = FQuat::Slerp(FQuat::Identity, Turned, Seat.Tilt);
	// The hips give a little: they follow within a twentieth of a second.
	const float Soft = Where.IsZero() ? 1.f : 1.f - FMath::Exp(-DeltaTime * 22.f);
	Where = FMath::Lerp(Where, Here, Soft);
	Leans = FQuat::Slerp(Leans, Tilts, Soft).GetNormalized();
	const FTransform To = B->GetComponentTransform();
	R->Seat = Seat;
	R->SetWorldLocationAndRotation(To.TransformPosition(Where), To.GetRotation() * Leans);
}

static TSet<FString> GMine;  // the keys of the player's mounts

bool AshRide::IsMine(const UAshReferenceComponent* R) { return R && !GMine.IsEmpty() && GMine.Contains(R->Key()); }

void AshRide::SetMine(const UAshReferenceComponent* R)
{
	if (!R || !R->GetOwner()) return;
	GMine.Add(R->Key());
	// It has no quarrel with anybody any more.
	if (UAshCombatComponent* C = R->GetOwner()->FindComponentByClass<UAshCombatComponent>()) { C->StopCombat(); C->SetComponentTickEnabled(false); }
}

static AAshPlayerCharacter* RidePlayer(const UObject* Context)
{
	return Context ? Cast<AAshPlayerCharacter>(UGameplayStatics::GetPlayerPawn(Context, 0)) : nullptr;
}

bool AshRide::Riding(const UObject* Context) { const AAshPlayerCharacter* P = RidePlayer(Context); return P && P->IsRiding(); }

bool AshRide::GetOff(const UObject* Context)
{
	AAshPlayerCharacter* P = RidePlayer(Context);
	if (!P || !P->IsRiding()) return false;
	P->Ride->GetOff();
	return true;
}

bool AshRide::GetOn(UAshReferenceComponent* R)
{
	AAshPlayerCharacter* P = RidePlayer(R);
	if (!P || !R) return false;
	if (!P->Ride)
	{
		P->Ride = NewObject<UAshRideComponent>(P, TEXT("Ride"));
		P->AddInstanceComponent(P->Ride);
		P->Ride->RegisterComponent();
	}
	return P->Ride->GetOn(R->GetOwner());
}

namespace
{
// How a beast carries. Run: cm a second; nought: as fast as the rider would run themselves.
struct FMount { float Run = 0.f, TurnSlow = 190.f, TurnFast = 95.f, Haste = 420.f; };
FMount MountOf(const AActor* Beast)
{
	FMount M;
	const UAshReferenceComponent* R = Beast ? Beast->FindComponentByClass<UAshReferenceComponent>() : nullptr;
	if (R && R->BaseId.ToString().Contains(TEXT("kagouti"))) { M.Run = 1050.f; M.Haste = 700.f; }
	else if (R && R->BaseId.ToString().Contains(TEXT("alit"))) M.Run = 750.f;
	return M;
}
constexpr float kRideRadius = 48.f, kRideHalf = 125.f, kTooDeep = 110.f;  // cm
}

bool UAshRideComponent::GetOn(AActor* Beast)
{
	AAshPlayerCharacter* P = Cast<AAshPlayerCharacter>(GetOwner());
	if (!P || !Beast || bRiding) return false;
	const auto Say = [this](const TCHAR* Words) { if (UAshMessageSubsystem* M = UAshMessageSubsystem::Get(this)) M->Show(Words); return true; };
	if (!FAshCellBuilder::IsUnderSky(GetWorld())) return Say(TEXT("Not in here."));
	UAshPoseComponent* Pose = Beast->FindComponentByClass<UAshPoseComponent>();
	if (!Pose) return false;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(AshRideRoom), false, P);
	Q.AddIgnoredActor(Beast);
	FHitResult G;
	const FVector At = Beast->GetActorLocation();
	if (!GetWorld()->LineTraceSingleByChannel(G, At + FVector(0, 0, 150), At - FVector(0, 0, 400), ECC_Visibility, Q)) return false;
	if (GetWorld()->OverlapBlockingTestByChannel(G.ImpactPoint + FVector(0, 0, kRideHalf + 30.f), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(kRideRadius, kRideHalf - 20.f), Q)) return Say(TEXT("There is no room to ride here."));
	if (UAshCombatSubsystem* C = UAshCombatSubsystem::Get(this); C && C->IsWeaponReady()) C->ToggleWeapon();
	if (P->bIsCrouched) P->SetSneaking(false);
	On = Beast;
	Back = Pose;
	Foot = float(At.Z - G.ImpactPoint.Z);
	Seat = SeatOf(Beast->FindComponentByClass<UAshReferenceComponent>() ? Beast->FindComponentByClass<UAshReferenceComponent>()->BaseId.ToString() : FString());
	Fit();
	Where = FVector::ZeroVector;
	Yaw = float(Beast->GetActorRotation().Yaw) - 90.f;
	Speed = Pitch = 0.f;
	if (UActorComponent* C = Beast->FindComponentByClass<UAshWanderComponent>()) C->SetComponentTickEnabled(false);
	if (UActorComponent* C = Beast->FindComponentByClass<UAshCombatComponent>()) C->SetComponentTickEnabled(false);
	Beast->SetActorEnableCollision(false);
	if (USceneComponent* Root = Beast->GetRootComponent()) Root->SetMobility(EComponentMobility::Movable);
	UCapsuleComponent* Body = P->GetCapsuleComponent();
	WasRadius = Body->GetUnscaledCapsuleRadius();
	WasHalf = Body->GetUnscaledCapsuleHalfHeight();
	Body->SetCapsuleSize(kRideRadius, kRideHalf);
	P->SetActorLocation(G.ImpactPoint + FVector(0, 0, kRideHalf + 3.f), false, nullptr, ETeleportType::TeleportPhysics);
	P->GetCharacterMovement()->StopMovementImmediately();
	P->GetCharacterMovement()->MaxStepHeight = 60.f;
	// The eye over the seat as it is over the hips of who stands.
	const FReferenceSkeleton& Bones = Pose->GetSkinnedAsset()->GetRefSkeleton();
	FTransform Rest = FTransform::Identity;
	for (int32 I = Bones.FindBoneIndex(Seat.Bone); I != INDEX_NONE; I = Bones.GetParentIndex(I)) Rest = Rest * Bones.GetRefBonePose()[I];
	const float Hips = float((Rest.GetLocation().Z + Seat.Up) * Pose->GetComponentScale().Z + Pose->GetComponentLocation().Z - At.Z) + Foot;
	P->SetEye(Hips + 68.f - kRideHalf, 190.f);
	AddTickPrerequisiteComponent(Pose);
	AddTickPrerequisiteComponent(P->GetCharacterMovement());
	bRiding = true;
	bWasBehind = P->IsBehind();
	P->SetBehind(true);  // one wants to see it; the view can be changed as always
	UE_LOG(LogTemp, Display, TEXT("Ride: on %s, hips %.0f cm up"), *Beast->GetActorNameOrLabel(), Hips);
	return true;
}

void UAshRideComponent::GetOff()
{
	AAshPlayerCharacter* P = Cast<AAshPlayerCharacter>(GetOwner());
	if (!P || !bRiding) return;
	bRiding = false;
	AActor* Beast = On.Get();
	const FVector Feet = P->GetActorLocation() - FVector(0, 0, P->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	if (UAshPoseComponent* Pose = Back.Get()) RemoveTickPrerequisiteComponent(Pose);
	RemoveTickPrerequisiteComponent(P->GetCharacterMovement());
	// Beside it: to the left first, else wherever there is room.
	FCollisionQueryParams Q(SCENE_QUERY_STAT(AshRideOff), false, P);
	if (Beast) Q.AddIgnoredActor(Beast);
	FVector To = Feet;
	for (const float Way : {-90.f, 90.f, -135.f, 135.f, 180.f, 0.f})
	{
		const FVector Dir = FRotator(0.f, Yaw + Way, 0.f).Vector();
		const FVector Side = Feet + Dir * (FMath::Abs(Way) == 90.f ? 115.f : 230.f);
		FHitResult G, Wall;
		if (GetWorld()->SweepSingleByChannel(Wall, Feet + FVector(0, 0, 110), Side + FVector(0, 0, 110), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(28.f), Q)) continue;
		if (!GetWorld()->LineTraceSingleByChannel(G, Side + FVector(0, 0, 150), Side - FVector(0, 0, 200), ECC_Visibility, Q)) continue;
		if (GetWorld()->OverlapBlockingTestByChannel(G.ImpactPoint + FVector(0, 0, WasHalf + 6.f), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(WasRadius, WasHalf - 4.f), Q)) continue;
		To = G.ImpactPoint;
		break;
	}
	P->GetCapsuleComponent()->SetCapsuleSize(WasRadius, WasHalf);
	P->SetActorLocation(To + FVector(0, 0, WasHalf + 3.f), false, nullptr, ETeleportType::TeleportPhysics);
	P->GetCharacterMovement()->StopMovementImmediately();
	P->GetCharacterMovement()->MaxStepHeight = 45.f;
	P->SetEye(75.f, 0.f);
	P->SetBehind(bWasBehind);
	if (const UAshBehindComponent* Own = P->FindComponentByClass<UAshBehindComponent>(); Own && Own->GetBody()) Own->GetBody()->Seat.Reset();
	if (Beast)
	{
		Beast->SetActorEnableCollision(true);
		Beast->SetActorRotation(FRotator(0.f, Yaw + 90.f, 0.f));
		if (const UAshWanderComponent* W = Beast->FindComponentByClass<UAshWanderComponent>(); W && Back.IsValid()) { Back->Play(Cast<UAshClip>(W->Idle), true); Back->Rate = 1.f; }
		Keep(Beast);
	}
	On.Reset();
	Back.Reset();
}

void UAshRideComponent::Keep(AActor* Beast) const
{
	const UAshReferenceComponent* R = Beast->FindComponentByClass<UAshReferenceComponent>();
	UAshReferenceState* State = UAshReferenceState::Get(this);
	if (!R || !State) return;
	AAshWorldStreamer::Crossed(Beast);
	FAshPlacement Now;
	if (const FAshPlacement* Was = State->Moved.Find(R->Key())) Now = *Was;
	else { Now.BaseId = R->BaseId.ToString(); Now.Origin = R->Cell; Now.RefNum = R->RefNum; }
	const FVector At = Beast->GetActorLocation();
	Now.Position = FVector(At.X, -At.Y, At.Z) / AshConvert::DefaultUnitScale;
	Now.Cell = FAshCellBuilder::CellLabel(GetWorld(), Now.Position, true);
	State->Moved.Add(R->Key(), Now);
}

void UAshRideComponent::Steer(float DeltaTime, const FVector2D& In, bool bRun, float OwnRun)
{
	AAshPlayerCharacter* P = CastChecked<AAshPlayerCharacter>(GetOwner());
	AActor* Beast = On.Get();
	const UAshCombatSubsystem* C = UAshCombatSubsystem::Get(this);
	if (!Beast || (C && (C->IsDown() || C->IsPlayerDead()))) { GetOff(); return; }
	UCharacterMovementComponent* M = P->GetCharacterMovement();
	const FVector Feet = P->GetActorLocation() - FVector(0, 0, P->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	if (P->HasWater() && P->GetWaterLevel() - Feet.Z > kTooDeep + 60.f) { GetOff(); return; }  // it does not swim with one on its back
	const FMount How = MountOf(Beast);
	const UAshWanderComponent* W = Beast->FindComponentByClass<UAshWanderComponent>();
	const float Walk = W && W->WalkSpeed > 1.f ? W->WalkSpeed * 1.15f : 220.f;
	const float Top = bRun ? (How.Run > 0.f ? How.Run : OwnRun) : Walk;
	const float Push = FMath::Min(1.f, float(In.Size()));
	// It goes where its head points, and turns that towards where one wants to go: on the spot quickly, at a run in an arc.
	float Goal = 0.f;
	if (Push > 0.1f)
	{
		const float Want = float(P->GetControlRotation().Yaw) + FMath::RadiansToDegrees(FMath::Atan2(float(In.Y), float(In.X)));
		const float Off = FMath::FindDeltaAngleDegrees(Yaw, Want), Rate = FMath::GetMappedRangeValueClamped(FVector2f(150.f, 700.f), FVector2f(How.TurnSlow, How.TurnFast), Speed);
		Yaw = FRotator::NormalizeAxis(Yaw + FMath::Clamp(Off, -Rate * DeltaTime, Rate * DeltaTime));
		Goal = Top * Push * (FMath::Abs(Off) > 100.f ? 0.f : FMath::GetMappedRangeValueClamped(FVector2f(20.f, 100.f), FVector2f(1.f, 0.3f), FMath::Abs(Off)));
	}
	const FVector Ahead = FRotator(0.f, Yaw, 0.f).Vector();
	Said = FMath::Max(0.f, Said - DeltaTime);
	if (P->HasWater() && Goal > 0.f)
	{
		FCollisionQueryParams Q(SCENE_QUERY_STAT(AshRideWater), false, P);
		FHitResult G;
		const FVector Next = Feet + Ahead * (110.f + Speed * 0.35f);
		if (GetWorld()->LineTraceSingleByChannel(G, Next + FVector(0, 0, 250), Next - FVector(0, 0, 1500), ECC_Visibility, Q) && P->GetWaterLevel() - G.ImpactPoint.Z > kTooDeep)
		{
			Goal = 0.f;
			Speed = FMath::Min(Speed, 260.f);
			if (Said <= 0.f) { Said = 10.f; if (UAshMessageSubsystem* Words = UAshMessageSubsystem::Get(this)) Words->Show(TEXT("It will not go into deep water.")); }
		}
	}
	// What stopped one stops its legs as well.
	const float Real = float(M->Velocity.Size2D());
	if (Speed > 200.f && Real < Speed * 0.4f) Speed = FMath::FInterpTo(Speed, Real, DeltaTime, 10.f);
	Speed = FMath::FInterpConstantTo(Speed, Goal, DeltaTime, Goal > Speed ? How.Haste : 900.f);
	M->MaxWalkSpeed = FMath::Max(Speed, 1.f);
	M->MaxAcceleration = 6000.f;
	if (Speed > 5.f) P->AddMovementInput(Ahead, 1.f);
}

void UAshRideComponent::Carry(float DeltaTime)
{
	const AAshPlayerCharacter* P = CastChecked<AAshPlayerCharacter>(GetOwner());
	AActor* Beast = On.Get();
	UAshPoseComponent* Pose = Back.Get();
	const FVector Feet = P->GetActorLocation() - FVector(0, 0, P->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	const FVector Ahead = FRotator(0.f, Yaw, 0.f).Vector();
	// It leans with the slope: a look before it and behind it.
	FCollisionQueryParams Q(SCENE_QUERY_STAT(AshRideSlope), false, P);
	Q.AddIgnoredActor(Beast);
	FHitResult Front, Rear;
	float Want = 0.f;
	if (GetWorld()->LineTraceSingleByChannel(Front, Feet + Ahead * 90 + FVector(0, 0, 110), Feet + Ahead * 90 - FVector(0, 0, 160), ECC_Visibility, Q)
		&& GetWorld()->LineTraceSingleByChannel(Rear, Feet - Ahead * 90 + FVector(0, 0, 110), Feet - Ahead * 90 - FVector(0, 0, 160), ECC_Visibility, Q))
		Want = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(float(Front.ImpactPoint.Z - Rear.ImpactPoint.Z), 180.f)), -28.f, 28.f);
	Pitch = FMath::FInterpTo(Pitch, Want, DeltaTime, 7.f);
	const FQuat Turn = FQuat(FRotationMatrix(FRotator(0.f, Yaw, 0.f)).GetUnitAxis(EAxis::Y), FMath::DegreesToRadians(-Pitch)) * FQuat(FRotator(0.f, Yaw + 90.f, 0.f));
	Beast->SetActorLocationAndRotation(Feet + FVector(0, 0, Foot), Turn, false, nullptr, ETeleportType::None);
	const UAshWanderComponent* W = Beast->FindComponentByClass<UAshWanderComponent>();
	if (!W || !Pose) return;
	const float Real = float(P->GetVelocity().Size2D()), Size = float(Pose->GetComponentScale().Z);
	UAshClip *Gait = Cast<UAshClip>(W->Idle), *Walk = Cast<UAshClip>(W->Walk), *Run = Cast<UAshClip>(W->Run);
	float Rate = 1.f;
	if (Real > 25.f && Walk)
	{
		const bool bRuns = Run && Real > FMath::Lerp(W->WalkSpeed, W->RunSpeed, Pose->Playing() == Run ? 0.35f : 0.5f) * Size;
		Gait = bRuns ? Run : Walk;
		const float Made = (bRuns ? W->RunSpeed : W->WalkSpeed) * Size;
		Rate = Made > 1.f ? FMath::Clamp(Real / Made, 0.5f, 1.9f) : 1.f;
	}
	if (Gait && Pose->Playing() != Gait) Pose->Play(Gait, true);
	Pose->Rate = Rate;
	if ((CellIn -= DeltaTime) <= 0.f) { CellIn = 0.5f; AAshWorldStreamer::Crossed(Beast); }
}

static AActor* RideNearest(UWorld* W, const FString& Id)
{
	const APawn* P = UGameplayStatics::GetPlayerPawn(W, 0);
	AActor* Best = nullptr;
	for (TObjectIterator<UAshReferenceComponent> It; It && P; ++It)
		if (It->GetWorld() == W && It->IsRegistered() && It->GetOwner() && It->BaseId.ToString().Equals(Id, ESearchCase::IgnoreCase) && It->GetOwner()->FindComponentByClass<UAshPoseComponent>())
			if (!Best || FVector::DistSquared(It->GetOwner()->GetActorLocation(), P->GetActorLocation()) < FVector::DistSquared(Best->GetActorLocation(), P->GetActorLocation())) Best = It->GetOwner();
	return Best;
}

static TWeakObjectPtr<UAshRideComponent> GRider;

// Ash.Rider <person>, <beast>: the nearest of both, one on the other, neither with a will of their own. To look at.
static FAutoConsoleCommandWithWorldAndArgs GAshRiderCmd(TEXT("Ash.Rider"), TEXT("Ash.Rider <person>, <beast>: put one on the other, to look at"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		FString Who, What;
		if (!W || !FString::Join(Args, TEXT(" ")).Split(TEXT(","), &Who, &What)) return;
		AActor *Person = RideNearest(W, Who.TrimStartAndEnd()), *Beast = RideNearest(W, What.TrimStartAndEnd());
		if (!Person || !Beast) { UE_LOG(LogTemp, Warning, TEXT("Ash.Rider: nobody of that name here")); return; }
		for (AActor* A : {Person, Beast})
		{
			if (UActorComponent* C = A->FindComponentByClass<UAshWanderComponent>()) C->SetComponentTickEnabled(false);
			if (UActorComponent* C = A->FindComponentByClass<UAshCombatComponent>()) C->SetComponentTickEnabled(false);
		}
		Person->SetActorEnableCollision(false);
		UAshRideComponent* R = NewObject<UAshRideComponent>(Person);
		Person->AddInstanceComponent(R);
		R->RegisterComponent();
		R->Mount(Beast);
		GRider = R;
	}));

// Ash.RiderGait idle|walk|run|left|right [speed]: what the beast does, on the spot.
static FAutoConsoleCommandWithWorldAndArgs GAshRiderGaitCmd(TEXT("Ash.RiderGait"), TEXT("Ash.RiderGait idle|walk|run|left|right [speed]: what the beast under the rider does, on the spot"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		AActor* A = GRider.IsValid() ? GRider->On.Get() : nullptr;
		const UAshWanderComponent* C = A ? A->FindComponentByClass<UAshWanderComponent>() : nullptr;
		UAshPoseComponent* Pose = A ? A->FindComponentByClass<UAshPoseComponent>() : nullptr;
		if (!C || !Pose || Args.IsEmpty()) return;
		UObject* Clip = Args[0] == TEXT("walk") ? C->Walk.Get() : Args[0] == TEXT("run") ? C->Run.Get() : Args[0] == TEXT("left") ? C->TurnLeft.Get() : Args[0] == TEXT("right") ? C->TurnRight.Get() : C->Idle.Get();
		Pose->Play(Cast<UAshClip>(Clip), true);
		Pose->Rate = Args.Num() > 1 ? FCString::Atof(*Args[1]) : 1.f;
	}));

// Ash.RiderSeat <name> <number> ...: one of the seat's measures.
static FAutoConsoleCommandWithWorldAndArgs GAshRiderSeatCmd(TEXT("Ash.RiderSeat"), TEXT("Ash.RiderSeat <fore|up|footout|footfore|footdown|kneeout|kneefore|handout|handfore|handup|lean|tilt> <number> ...: how they sit"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		if (!GRider.IsValid()) return;
		FAshSeat& S = GRider->Seat;
		const TPair<const TCHAR*, float*> All[] = {{TEXT("fore"), &S.Fore}, {TEXT("up"), &S.Up}, {TEXT("footout"), &S.FootOut}, {TEXT("footfore"), &S.FootFore}, {TEXT("footdown"), &S.FootDown},
			{TEXT("kneeout"), &S.KneeOut}, {TEXT("kneefore"), &S.KneeFore}, {TEXT("kneeclear"), &S.KneeClear}, {TEXT("handout"), &S.HandOut}, {TEXT("handfore"), &S.HandFore}, {TEXT("handup"), &S.HandUp}, {TEXT("lean"), &S.Lean}, {TEXT("tilt"), &S.Tilt}};
		for (int32 I = 0; I + 1 < Args.Num(); I += 2)
			for (const auto& [Name, Value] : All) if (Args[I] == Name) *Value = FCString::Atof(*Args[I + 1]);
	}));

// Ash.Mine <beast>: the nearest of them is the player's from now on, and can be ridden. Until they can be bought and caught (docs/plan-mounts.md).
static FAutoConsoleCommandWithWorldAndArgs GAshMineCmd(TEXT("Ash.Mine"), TEXT("Ash.Mine <beast>: the nearest guar, kagouti or alit is yours to ride"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		if (const AActor* A = W ? RideNearest(W, FString::Join(Args, TEXT(" "))) : nullptr) AshRide::SetMine(A->FindComponentByClass<UAshReferenceComponent>());
	}));

// Ash.Mount [guar|kagouti|alit]: one of your own, before you.
static FAutoConsoleCommandWithWorldAndArgs GAshMountCmd(TEXT("Ash.Mount"), TEXT("Ash.Mount [guar|kagouti|alit]: one of your own stands before you"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		if (!W) return;
		const FString Kind = Args.IsEmpty() ? TEXT("guar") : Args[0];
		GEngine->Exec(W, *FString::Printf(TEXT("Ash.Run PlaceAtPC \"%s\" 1 220 0"), *Kind));
		GEngine->Exec(W, *FString::Printf(TEXT("Ash.Mine %s"), *Kind));
	}));
