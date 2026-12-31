#include "AshLimp.h"

#include "AshActors.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Engine/HitResult.h"
#include "Engine/SkinnedAsset.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "ReferenceSkeleton.h"

namespace
{
FVector LimpVec(const ash::character::Limp::Point& P) { return FVector(P[0], P[1], P[2]); }
ash::character::Limp::Point LimpPoint(const FVector& V) { return {V.X, V.Y, V.Z}; }

// Small parts, and what only marks a place, go with the bone they hang on.
bool LimpSkips(const FString& Bone)
{
	for (const TCHAR* Part : {TEXT("Finger"), TEXT("Toe"), TEXT("Nub"), TEXT("Weapon"), TEXT("Shield"), TEXT("Tri "), TEXT("Footstep"), TEXT("Attach"), TEXT("Marker"), TEXT("Twist")})
		if (Bone.Contains(Part)) return true;
	return false;
}
}  // namespace

bool FAshLimpBody::Begin(const UAshPoseComponent& Body)
{
	const USkinnedAsset* Asset = Body.GetSkinnedAsset();
	const TArray<FTransform>& Space = Body.GetComponentSpaceTransforms();
	if (!Asset || Asset->GetRefSkeleton().GetNum() != Space.Num()) return false;
	const FReferenceSkeleton& Ref = Asset->GetRefSkeleton();
	const FTransform To = Body.GetComponentTransform();
	const int32 N = Space.Num();
	Of.Reset();
	JointOf.Init(-1, N);
	From.Reset();
	Began.Reset();
	Up.Reset();
	// The first joint is where the body first branches: what is before it only says where the whole is.
	TArray<int32> Children;
	Children.Init(0, N);
	for (int32 I = 1; I < N; ++I) if (!LimpSkips(Ref.GetBoneName(I).ToString())) ++Children[Ref.GetParentIndex(I)];
	int32 First = 0;
	while (First < N && Children[First] < 2) ++First;
	if (First >= N) return false;
	std::vector<ash::character::LimpBone> Bones;
	for (int32 I = First; I < N && Of.Num() < 40; ++I)
	{
		if (LimpSkips(Ref.GetBoneName(I).ToString())) continue;
		int32 Above = I == First ? -1 : Ref.GetParentIndex(I);
		while (Above >= 0 && JointOf[Above] < 0) Above = Ref.GetParentIndex(Above);
		if (I != First && Above < 0) continue;  // beside the first, not after it
		const FTransform W = Space[I] * To;
		const double Long = Above >= 0 ? FVector::Dist(W.GetLocation(), From[JointOf[Above]]) : 0.0;
		if (Above >= 0 && Long < 4.0) continue;  // as good as the one before
		JointOf[I] = Of.Num();
		Of.Add(I);
		Up.Add(Above >= 0 ? JointOf[Above] : -1);
		From.Add(W.GetLocation());
		Began.Add(W.GetRotation());
		Bones.push_back({Up.Last(), LimpPoint(W.GetLocation()), Above >= 0 ? FMath::Clamp(Long * 0.28, 4.0, 11.0) : 9.0});
		const FString Name = Ref.GetBoneName(I).ToString();
		for (const TCHAR* Stiff : {TEXT("Head"), TEXT("Neck"), TEXT("Spine"), TEXT("Clavicle")}) if (Name.Contains(Stiff)) Bones.back().folds = 0.94;
		for (const TCHAR* Little : {TEXT("Foot"), TEXT("Hand")}) if (Name.Contains(Little)) Bones.back().folds = 0.8;
		if (Name.Contains(TEXT("Head"))) Bones.back().thick = FMath::Max(Bones.back().thick, 9.0);
	}
	if (Of.Num() < 4) return false;
	Kids.Reset();
	Kids.SetNum(Of.Num());
	for (int32 J = 1; J < Of.Num(); ++J) Kids[Up[J]].Add(J);
	Net.build(Bones);
	return true;
}

void FAshLimpBody::TakeHold(const FVector& Eye, const FVector& Way)
{
	double Least = DBL_MAX;
	int32 Best = 0;
	for (int32 J = 0; J < Of.Num(); ++J)
	{
		const FVector P = LimpVec(Net.at()[size_t(J)]);
		const double Off = FMath::PointDistToLine(P, Way, Eye) + 0.15 * FVector::Dist(P, Eye);
		if (Off < Least) { Least = Off; Best = J; }
	}
	Net.hold(Best, Net.at()[size_t(Best)]);
}

void FAshLimpBody::Hand(const FVector& At) { if (Net.held() >= 0) Net.hold(Net.held(), LimpPoint(At)); }
FVector FAshLimpBody::Held() const { return LimpVec(Net.at()[size_t(FMath::Max(0, Net.held()))]); }
FVector FAshLimpBody::Middle() const { return LimpVec(Net.at()[0]); }

void FAshLimpBody::Step(const UAshPoseComponent& Body, float Seconds)
{
	const UWorld* W = Body.GetWorld();
	if (!W) return;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(AshLimp), false, Body.GetOwner());
	Q.AddIgnoredActor(UGameplayStatics::GetPlayerPawn(W, 0));
	const FCollisionObjectQueryParams Hard(ECC_WorldStatic);
	Net.step(Seconds, [&](const ash::character::Limp::Point& A, const ash::character::Limp::Point& B, double Thick, ash::character::Limp::Point& Stop, ash::character::Limp::Point& Out)
	{
		FVector From = LimpVec(A), Goal = LimpVec(B);
		if (FVector::DistSquared(From, Goal) < 0.0004) Goal.Z -= 0.02;
		FHitResult Hit;
		if (!W->SweepSingleByObjectType(Hit, From, Goal, FQuat::Identity, Hard, FCollisionShape::MakeSphere(float(Thick)), Q)) return false;
		if (Hit.bStartPenetrating) { Stop = LimpPoint(From + Hit.Normal * FMath::Min(double(Hit.PenetrationDepth) + 0.05, 4.0)); }
		else Stop = LimpPoint(Hit.Location + Hit.Normal * 0.03);
		Out = LimpPoint(Hit.Normal);
		return true;
	});
}

FAshSlack FAshLimpBody::Slack(const UAshPoseComponent& Body) const
{
	const FReferenceSkeleton& Ref = Body.GetSkinnedAsset()->GetRefSkeleton();
	const auto Now = [this](int32 J) { return LimpVec(Net.at()[size_t(J)]); };
	// How far each joint has turned since it began: so that what goes on from it points where the net says. One limb gives the direction, two the roll as well.
	TArray<FQuat> By;
	for (int32 J = 0; J < Of.Num(); ++J)
	{
		const FQuat Before = Up[J] >= 0 ? By[Up[J]] : FQuat::Identity;
		int32 A = INDEX_NONE, B = INDEX_NONE;
		double Most = 0.35;  // of a sine: nearer to one line they say nothing of the roll
		for (const int32 K : Kids[J]) if (A == INDEX_NONE || FVector::DistSquared(From[K], From[J]) > FVector::DistSquared(From[A], From[J])) A = K;
		if (A == INDEX_NONE) { By.Add(Before); continue; }
		const FVector A0 = (From[A] - From[J]).GetSafeNormal(), A1 = (Now(A) - Now(J)).GetSafeNormal();
		for (const int32 K : Kids[J])
			if (const double Sine = (A0 ^ (From[K] - From[J]).GetSafeNormal()).Size(); K != A && Sine > Most) { Most = Sine; B = K; }
		const FVector Side1 = B == INDEX_NONE ? FVector::ZeroVector : Now(B) - Now(J);
		if (B != INDEX_NONE && (A1 ^ Side1.GetSafeNormal()).Size() > 0.1)
			By.Add(FRotationMatrix::MakeFromXY(A1, Side1).ToQuat() * FRotationMatrix::MakeFromXY(A0, From[B] - From[J]).ToQuat().Inverse());
		else By.Add((FQuat::FindBetweenNormals(Before.RotateVector(A0), A1) * Before).GetNormalized());
	}
	const FTransform To = Body.GetComponentTransform();
	FAshSlack Out;
	Out.RootBone = Of[0];
	TArray<FQuat> World;  // of every bone
	TArray<FTransform> Space;
	for (int32 I = 0; I < Ref.GetNum(); ++I)
	{
		FTransform Own = Body.BoneSpaceTransforms[I];
		const int32 P = Ref.GetParentIndex(I);
		const FTransform Above = P >= 0 ? Space[P] : FTransform::Identity;
		if (const int32 J = JointOf[I]; J >= 0)
		{
			Own.SetRotation(((Above * To).GetRotation().Inverse() * By[J] * Began[J]).GetNormalized());
			if (J == 0) { Own.SetLocation((Above * To).InverseTransformPosition(Now(0))); Out.Root = FVector3f(Own.GetLocation()); }
		}
		Space.Add(Own * Above);
		Out.Turns.Add(FQuat4f(Own.GetRotation()));
	}
	return Out;
}
