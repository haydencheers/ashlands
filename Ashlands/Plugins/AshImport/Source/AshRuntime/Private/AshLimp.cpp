#include "AshLimp.h"

#include "AshActors.h"
#include "AshAssets.h"
#include "AshReference.h"
#include "HAL/IConsoleManager.h"
#include "UObject/UObjectIterator.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/HitResult.h"
#include "Engine/SkinnedAsset.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "ReferenceSkeleton.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshLimp, Log, All);

namespace
{
FVector LimpVec(const ash::character::Limp::Point& P) { return FVector(P[0], P[1], P[2]); }
ash::character::Limp::Point LimpPoint(const FVector& V) { return {V.X, V.Y, V.Z}; }

// Small parts, and what only marks a place, go with the bone they hang on.
bool LimpSkips(const FString& Bone)
{
	for (const TCHAR* Part : {TEXT("Finger"), TEXT("Toe"), TEXT("Nub"), TEXT("Weapon"), TEXT("Shield"), TEXT("Tri "), TEXT("Footstep"), TEXT("Attach"), TEXT("Marker"), TEXT("Twist"),
		TEXT("Dummy"), TEXT("Bounding"), TEXT("Shadow"), TEXT("FootHold"), TEXT("Box"), TEXT("Projectile"), TEXT("Socket"), TEXT("Scoket")})
		if (Bone.Contains(Part)) return true;
	return false;
}

// Which bones of a skeleton are its joints. Most were made with the same tool and call their real bones "Bip01 ..."; what else hangs on those holds armour,
// shadows and boxes. (Of nearly fifty kinds of creature, 31 December: such things taken for limbs put bones up to 54 cm from where they should lie.)
TBitArray<> LimpBones(const FReferenceSkeleton& Ref)
{
	const int32 N = Ref.GetNum();
	int32 Named = 0;
	for (int32 I = 0; I < N; ++I) Named += Ref.GetBoneName(I).ToString().Contains(TEXT("Bip01 "));
	TBitArray<> Out(false, N);
	for (int32 I = 0; I < N; ++I)
	{
		const FString Name = Ref.GetBoneName(I).ToString();
		Out[I] = !LimpSkips(Name) && (Named < 12 || Name.Contains(TEXT("Bip01")));
	}
	return Out;
}
}  // namespace

// What a body can do. (Ours, from what people can do, a little less than that: the dead look broken long before they are.)
static FAshJointRange LimpRange(const FString& Bone, bool bPerson)
{
	const auto Is = [&Bone](const TCHAR* Part) { return Bone.Contains(Part); };
	if (!bPerson)
	{
		if (Is(TEXT("Spine")) || Is(TEXT("Pelvis")) || Is(TEXT("Body"))) return {-10.f, 14.f, -12.f, 12.f, 8.f};
		if (Is(TEXT("Neck"))) return {-30.f, 30.f, -30.f, 30.f, 20.f};
		if (Is(TEXT("Head"))) return {-25.f, 30.f, -25.f, 25.f, 25.f};
		if (Is(TEXT("Clavicle"))) return {-20.f, 20.f, -20.f, 20.f, 12.f};
		if (Is(TEXT("Calf"))) return {-80.f, 30.f, -8.f, 8.f, 10.f};
		if (Is(TEXT("Thigh"))) return {-50.f, 60.f, -20.f, 45.f, 25.f};
		if (Is(TEXT("Arm")) || Is(TEXT("arm"))) return {-85.f, 85.f, -85.f, 85.f, 45.f};
		if (Is(TEXT("Tail"))) return {-28.f, 28.f, -28.f, 28.f, 12.f};
		return {-50.f, 50.f, -50.f, 50.f, 25.f};
	}
	if (Is(TEXT("Pelvis"))) return {-4.f, 4.f, -4.f, 4.f, 4.f};
	if (Is(TEXT("Spine"))) return {-10.f, 20.f, -10.f, 10.f, 16.f};
	if (Is(TEXT("Neck"))) return {-22.f, 30.f, -22.f, 22.f, 25.f};
	if (Is(TEXT("Head"))) return {-18.f, 25.f, -18.f, 18.f, 35.f};
	if (Is(TEXT("Clavicle"))) return {-12.f, 14.f, -10.f, 18.f, 5.f};
	if (Is(TEXT("UpperArm"))) return {-60.f, 115.f, -98.f, 80.f, 110.f};  // the skeleton stands with its arms held out: inwards is down
	if (Is(TEXT("Forearm"))) return {-4.f, 135.f, -14.f, 14.f, 100.f};
	if (Is(TEXT("Hand"))) return {-55.f, 55.f, -20.f, 20.f, 10.f};
	if (Is(TEXT("Thigh"))) return {-18.f, 100.f, -18.f, 45.f, 30.f};
	if (Is(TEXT("Calf"))) return {-130.f, 2.f, -4.f, 4.f, 8.f};
	if (Is(TEXT("Foot"))) return {-35.f, 25.f, -12.f, 12.f, 8.f};
	return {-30.f, 30.f, -30.f, 30.f, 15.f};
}

FQuat FAshLimpBody::Kept(int32 J, const FQuat& Above, const FQuat& Turn) const
{
	const int32 P = Up[J];
	if (P < 0 || !Ranges.IsValidIndex(J)) return Turn;
	// From standing to now, of the bone before and of this one; the difference as the skeleton stands, face to the front.
	const FQuat Before = Above * Began[P] * Stands[P].Inverse(), Now = Turn * Began[J] * Stands[J].Inverse();
	FQuat By = Before.Inverse() * Now;
	By.EnforceShortestArcWith(FQuat::Identity);
	FQuat Swing, Twist;
	By.ToSwingTwist(Along[J], Swing, Twist);
	const float Loose = Age < 0.f ? 1.f : 1.f + 3.f * FMath::Max(0.f, 1.f - Age / 0.5f);
	const FAshJointRange& R = Ranges[J];
	const FVector S = Swing.ToRotationVector();  // radians
	const double F = FMath::RadiansToDegrees(S | ToFront[J]), O = FMath::RadiansToDegrees(S | ToSide[J]);
	double T = FMath::RadiansToDegrees(Twist.ToRotationVector() | Along[J]);
	const double F1 = FMath::Clamp(F, double(R.Back * Loose), double(R.Front * Loose)), O1 = FMath::Clamp(O, double(R.In * Loose), double(R.Out * Loose)), T1 = FMath::Clamp(T, -double(R.Twist * Loose), double(R.Twist * Loose));
	if (F1 == F && O1 == O && T1 == T) return Turn;
	const FQuat Fine = FQuat::MakeFromRotationVector(ToFront[J] * FMath::DegreesToRadians(F1) + ToSide[J] * FMath::DegreesToRadians(O1)) * FQuat(Along[J], FMath::DegreesToRadians(T1));
	return (Before * Fine * Stands[J] * Began[J].Inverse()).GetNormalized();
}

bool FAshLimpBody::Begin(const UAshPoseComponent& Body)
{
	const USkinnedAsset* Asset = Body.GetSkinnedAsset();
	const TArray<FTransform>& Space = Body.GetComponentSpaceTransforms();
	if (!Asset || Asset->GetRefSkeleton().GetNum() != Space.Num()) return false;
	const FReferenceSkeleton& Ref = Asset->GetRefSkeleton();
	const FTransform To = Body.GetComponentTransform();
	const int32 N = Space.Num();
	const TArray<FTransform> Locals = Body.LieLocals();  // as long as they are drawn
	if (Locals.Num() != N || Body.BoneSpaceTransforms.Num() != N) return false;
	Of.Reset();
	JointOf.Init(-1, N);
	From.Reset();
	Began.Reset();
	Up.Reset();
	// The first joint is where the body first branches: what is before it only says where the whole is.
	TArray<int32> Children;
	Children.Init(0, N);
	const TBitArray<> Real = LimpBones(Ref);
	// (what sits right on the bone before it and has nothing after it is the picture hung there, not a limb: a cliff racer has one on its very
	// first bone, which is 2.5 m below the animal when it flies, and that was taken for its hips)
	for (int32 I = N - 1; I > 0; --I)
		if (Real[I] && (Children[I] > 0 || Locals[I].GetTranslation().Size() > 4.0)) ++Children[Ref.GetParentIndex(I)];
	int32 First = 0;
	while (First < N && Children[First] < 2) ++First;
	if (First >= N) return false;
	std::vector<ash::character::LimpBone> Bones;
	// Turned as they are now, but as long as they are at the end of the last movement, since that is what they are drawn with: in a cliff racer's
	// the wings move along the body, and it was drawn up to 45 cm lower than its joints lay.
	TArray<FTransform> As = Space;
	// The first joint is where its bone is, unless that is well away from all that hangs on it: then in the midst of those.
	Root = FVector::ZeroVector;
	{
		const FVector At = (As[First] * To).GetLocation();
		FVector Sum = FVector::ZeroVector;
		double Nearest = DBL_MAX;
		int32 Count = 0;
		for (int32 I = First + 1; I < N; ++I)
			if (Real[I] && Ref.GetParentIndex(I) == First && Locals[I].GetTranslation().Size() > 4.0)
			{
				const FVector Kid = (Locals[I] * As[First] * To).GetLocation();
				Sum += Kid;
				Nearest = FMath::Min(Nearest, FVector::Dist(Kid, At));
				++Count;
			}
		if (Count && Nearest > 40.0) Root = At - Sum / Count;
	}
	for (int32 I = First; I < N && Of.Num() < 60; ++I)
	{
		// One that is no joint is drawn as the movement ends, whatever it did before.
		if (I > First)
			if (const int32 P = Ref.GetParentIndex(I); P >= First)
			{
				As[I] = Locals[I] * As[P];
				if (Real[I]) As[I].SetRotation(Space[I].GetRotation());
			}
		if (I != First && !Real[I]) continue;
		int32 Above = I == First ? -1 : Ref.GetParentIndex(I);
		while (Above >= 0 && JointOf[Above] < 0) Above = Ref.GetParentIndex(Above);
		if (I != First && Above < 0) continue;  // beside the first, not after it
		FTransform W = As[I] * To;
		if (I == First) W.AddToTranslation(-Root);
		const double Long = Above >= 0 ? FVector::Dist(W.GetLocation(), From[JointOf[Above]]) : 0.0;
		if (Above >= 0 && Long < 4.0) { As[I] = Locals[I] * As[Ref.GetParentIndex(I)]; continue; }  // as good as the one before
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
	// The skeleton as it stands, and what each joint can do from there.
	{
		TArray<FTransform> Standing = Ref.GetRefBonePose();
		for (int32 I = 1; I < N; ++I) Standing[I] = Standing[I] * Standing[Ref.GetParentIndex(I)];
		const FVector Front(0, -1, 0), Side(1, 0, 0), Upwards(0, 0, 1);
		Ranges.Reset(); Names.Reset(); Stands.Reset(); Along.Reset(); ToFront.Reset(); ToSide.Reset();
		Age = 0.f;
		for (int32 J = 0; J < Of.Num(); ++J)
		{
			const FVector At = Standing[Of[J]].GetLocation();
			FVector D = FVector::ZeroVector;
			for (const int32 K : Kids[J]) D += Standing[Of[K]].GetLocation() - At;
			if (D.Size() < 1.0 && Up[J] >= 0) D = At - Standing[Of[Up[J]]].GetLocation();
			D = D.GetSafeNormal(UE_SMALL_NUMBER, Upwards);
			// What points forwards itself (a foot, a tail backwards) turns up and down instead.
			const bool bLies = FMath::Abs(D | Front) > 0.75;
			const double Hand = At.X < -1.0 ? -1.0 : 1.0;  // outwards: to its own side
			const FVector F = (D ^ (bLies ? Upwards : Front)).GetSafeNormal();
			FVector O = (D ^ (FMath::Abs(D | Side) > 0.75 ? Upwards : Side * Hand)).GetSafeNormal();
			O = (O - F * (O | F)).GetSafeNormal();
			Stands.Add(Standing[Of[J]].GetRotation());
			Along.Add(D);
			ToFront.Add(F);
			ToSide.Add(O);
			Names.Add(Ref.GetBoneName(Of[J]).ToString());
			Ranges.Add(LimpRange(Names.Last(), Body.bPerson));
		}
	}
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

// The land is a thin shell: whatever gets below it falls on for ever and draws the rest after it. The tail of a guar that dies on a slope begins
// there, since the body stood level.
double FAshLimpBody::Depth(const UWorld* W, const FVector& At, double Thick)
{
	const FVector High = At + FVector(0, 0, 400), Low = At - FVector(0, 0, Thick);
	FHitResult Hit;
	for (const TWeakObjectPtr<UPrimitiveComponent>& L : Land)
		if (L.IsValid() && L->LineTraceComponent(Hit, High, At - FVector(0, 0, 3000), FCollisionQueryParams(SCENE_QUERY_STAT(AshLimpLand), true))) return Hit.ImpactPoint.Z - Low.Z;
	const UAshAssetSubsystem* Assets = W->GetGameInstance() ? W->GetGameInstance()->GetSubsystem<UAshAssetSubsystem>() : nullptr;
	TArray<FHitResult> All;
	if (Assets) W->LineTraceMultiByObjectType(All, High, At - FVector(0, 0, 3000), FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionQueryParams(SCENE_QUERY_STAT(AshLimpLand), true));
	for (const FHitResult& H : All)
		if (const UStaticMeshComponent* C = Cast<UStaticMeshComponent>(H.GetComponent()); C && Assets->IsLand(C->GetStaticMesh()))
		{
			Land[1] = Land[0];
			Land[0] = H.GetComponent();
			return H.ImpactPoint.Z - Low.Z;
		}
	return -1.0;
}

void FAshLimpBody::StayAbove(const UWorld* W)
{
	if (Over < 0) Over = Depth(W, Middle(), 0.0) <= 0.0 && Land[0].IsValid() ? 1 : 0;
	if (Over == 0) return;
	for (int32 J = 0; J < Of.Num(); ++J)
		if (const double Deep = Depth(W, LimpVec(Net.at()[size_t(J)]), 3.0); Deep > 0.0) Net.raise(J, Deep);  // all of it: from below, the land holds it under
}

double FAshLimpBody::Beyond(FString& Worst) const
{
	double Most = 0.0;
	for (int32 J = 1; J < Of.Num(); ++J)
		if (!Kids[J].IsEmpty())
			if (const double Off = FMath::RadiansToDegrees(Kept(J, FQuat::Identity, FQuat::Identity).AngularDistance(FQuat::Identity)); Off > Most) { Most = Off; Worst = Names[J]; }
	return Most;
}

double FAshLimpBody::Bent() const
{
	int32 Last = 0;
	for (int32 J = 0; J < Of.Num(); ++J) if (Names[J].Contains(TEXT("Spine"))) Last = J;
	return FMath::RadiansToDegrees((Began[Last] * Stands[Last].Inverse()).AngularDistance(Began[0] * Stands[0].Inverse()));
}

FBox FAshLimpBody::Extent(const UAshPoseComponent& Body) const
{
	FBox Out(ForceInit);
	const FTransform To(Body.GetComponentQuat(), Body.GetComponentLocation());
	for (const FVector& At : From) Out += To.InverseTransformPosition(At);
	return Out;
}

int32 FAshLimpBody::Sunk(const UWorld* W, double& Deepest)
{
	int32 N = 0;
	for (int32 J = 0; J < Of.Num(); ++J)
		if (const double Deep = Depth(W, LimpVec(Net.at()[size_t(J)]), 0.0); Deep > 0.0) { ++N; Deepest = FMath::Max(Deepest, Deep); }
	return N;
}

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
	if (Age >= 0.f) Age += Seconds;
	// Put right by the bones, but not through a floor: indoors as well it is a thin shell, and what gets below it falls for ever.
	const std::vector<ash::character::Limp::Point> Before = Net.at();
	for (int32 I = 0; I < 3; ++I) Agree();
	for (int32 J = 0; J < Of.Num(); ++J)
	{
		const FVector A = LimpVec(Before[size_t(J)]), B = LimpVec(Net.at()[size_t(J)]);
		FHitResult Hit;
		if (FVector::DistSquared(A, B) > 0.01 && W->SweepSingleByObjectType(Hit, A, B, FQuat::Identity, Hard, FCollisionShape::MakeSphere(2.5f), Q))
			Net.place(J, Hit.bStartPenetrating ? Before[size_t(J)] : LimpPoint(Hit.Location + Hit.Normal * 0.05));
	}
	if (!Net.atRest()) StayAbove(W);
}

TArray<FQuat> FAshLimpBody::Turned() const
{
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
			By.Add(Kept(J, Before, FRotationMatrix::MakeFromXY(A1, Side1).ToQuat() * FRotationMatrix::MakeFromXY(A0, From[B] - From[J]).ToQuat().Inverse()));
		else By.Add(Kept(J, Before, (FQuat::FindBetweenNormals(Before.RotateVector(A0), A1) * Before).GetNormalized()));
	}
	return By;
}

FAshSlack FAshLimpBody::Slack(const UAshPoseComponent& Body) const
{
	const FReferenceSkeleton& Ref = Body.GetSkinnedAsset()->GetRefSkeleton();
	const auto Now = [this](int32 J) { return LimpVec(Net.at()[size_t(J)]); };
	const TArray<FQuat> By = Turned();
	const FTransform To = Body.GetComponentTransform();
	const TArray<FTransform> Locals = Body.LieLocals();
	FAshSlack Out;
	Out.RootBone = Of[0];
	TArray<FQuat> World;  // of every bone
	TArray<FTransform> Space;
	for (int32 I = 0; I < Ref.GetNum(); ++I)
	{
		FTransform Own = Locals[I];
		const int32 P = Ref.GetParentIndex(I);
		const FTransform Above = P >= 0 ? Space[P] : FTransform::Identity;
		if (const int32 J = JointOf[I]; J >= 0)
		{
			Own.SetRotation(((Above * To).GetRotation().Inverse() * By[J] * Began[J]).GetNormalized());
			if (J == 0) { Own.SetLocation((Above * To).InverseTransformPosition(Now(0) + By[0].RotateVector(Root))); Out.Root = FVector3f(Own.GetLocation()); }
		}
		Space.Add(Own * Above);
		Out.Turns.Add(FQuat4f(Own.GetRotation()));
	}
	return Out;
}

// Ash.LimpCheck [creature]: drops every kind of creature about (or the one named, wherever it stands) limp on a floor below it and says how well
// its bones follow its joints: the farthest bone from its joint in cm, and how far the worst one is stretched. For whoever works on it.
static FAutoConsoleCommandWithWorldAndArgs GAshLimpCheckCmd(TEXT("Ash.LimpCheck"), TEXT("Ash.LimpCheck [verbose]: how well the bodies about would lie if they were limp"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		TSet<const USkinnedAsset*> Done;
		for (TObjectIterator<UAshPoseComponent> It; It; ++It)
		{
			if (It->GetWorld() != W || !It->GetSkinnedAsset() || !It->GetOwner() || Done.Contains(It->GetSkinnedAsset())) continue;
			Done.Add(It->GetSkinnedAsset());
			const UAshReferenceComponent* Who = It->GetOwner()->FindComponentByClass<UAshReferenceComponent>();
			const FString Name = Who ? Who->BaseId.ToString() : GetNameSafe(It->GetOwner());
			FAshLimpBody Body;
			if (!Body.Begin(**It)) { UE_LOG(LogAshLimp, Display, TEXT("%s: too few joints"), *Name); continue; }
			const double Floor = It->GetComponentLocation().Z;
			for (int32 I = 0; I < 480; ++I) { Body.StepOn(Floor, 1.f / 60.f); Body.Agree(); }
			FString Worst;
			const double Off = Body.Mismatch(**It, Worst);
			UE_LOG(LogAshLimp, Display, TEXT("%-28s joints %2d  off %6.1f cm at %-22s stretch %4.1f %%  %s"), *Name, Body.Joints(), Off, *Worst, Body.Stretch() * 100.0, Body.AtRest() ? TEXT("rests") : TEXT("restless"));
			if (Args.Num()) UE_LOG(LogAshLimp, Display, TEXT("%s"), *Body.Tell(**It));
		}
	}));

void FAshLimpBody::StepOn(double Floor, float Seconds)
{
	Net.step(Seconds, [Floor](const ash::character::Limp::Point&, const ash::character::Limp::Point& B, double Thick, ash::character::Limp::Point& Stop, ash::character::Limp::Point& Out)
	{
		if (B[2] >= Floor + Thick) return false;
		Stop = {B[0], B[1], Floor + Thick};
		Out = {0, 0, 1};
		return true;
	});
}

std::vector<ash::character::Limp::Point> FAshLimpBody::Places() const
{
	const TArray<FQuat> By = Turned();
	TArray<FVector> At;
	std::vector<ash::character::Limp::Point> Out;
	for (int32 J = 0; J < Of.Num(); ++J)
	{
		At.Add(Up[J] < 0 ? LimpVec(Net.at()[size_t(J)]) : At[Up[J]] + By[Up[J]].RotateVector(From[J] - From[Up[J]]));
		Out.push_back(LimpPoint(At.Last()));
	}
	return Out;
}

void FAshLimpBody::Agree() { Net.agree(Places(), 0.6); }

double FAshLimpBody::Mismatch(const UAshPoseComponent& Body, FString& Worst) const
{
	const FReferenceSkeleton& Ref = Body.GetSkinnedAsset()->GetRefSkeleton();
	const auto Bones = Places();
	double Most = 0.0;
	for (int32 J = 0; J < Of.Num(); ++J)
		if (const double Off = FVector::Dist(LimpVec(Bones[size_t(J)]), LimpVec(Net.at()[size_t(J)])); Off > Most) { Most = Off; Worst = Ref.GetBoneName(Of[J]).ToString(); }
	return Most;
}

FString FAshLimpBody::Tell(const UAshPoseComponent& Body) const
{
	const FReferenceSkeleton& Ref = Body.GetSkinnedAsset()->GetRefSkeleton();
	FString Out;
	for (int32 I = 0; I < Ref.GetNum(); ++I)
	{
		const int32 J = JointOf[I];
		Out += FString::Printf(TEXT("\n  %2d < %2d  %-24s %s"), I, Ref.GetParentIndex(I), *Ref.GetBoneName(I).ToString(),
			J < 0 ? TEXT("-") : *FString::Printf(TEXT("joint %d of %d, %.0f above, scale %.2f"), J, Up[J], LimpVec(Net.at()[size_t(J)]).Z - Body.GetComponentLocation().Z, Body.BoneSpaceTransforms[I].GetScale3D().X));
	}
	return Out;
}
