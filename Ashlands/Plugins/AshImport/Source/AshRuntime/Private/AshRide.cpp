#include "AshRide.h"

#include "AshActors.h"
#include "AshCombatComponent.h"
#include "AshReference.h"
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
