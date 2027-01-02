#include "AshSaddle.h"

#include "AshActors.h"
#include "AshAssets.h"
#include "AshReference.h"
#include "AshRide.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "ash/nif/NifScene.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshSaddle, Log, All);

// ---- The hide -----------------------------------------------------------------------------------------------

bool FAshHide::Read(const UAshPoseComponent* Beast)
{
	const USkeletalMesh* Mesh = Beast ? Cast<USkeletalMesh>(Beast->GetSkinnedAsset()) : nullptr;
	const FSkeletalMeshRenderData* Data = Mesh ? Mesh->GetResourceForRendering() : nullptr;
	if (!Data || Data->LODRenderData.IsEmpty()) return false;
	const FSkeletalMeshLODRenderData& L = Data->LODRenderData[0];
	const FPositionVertexBuffer& From = L.StaticVertexBuffers.PositionVertexBuffer;
	const FRawStaticIndexBuffer16or32Interface* Order = L.MultiSizeIndexContainer.GetIndexBuffer();
	if (!Order || !From.GetVertexData()) return false;
	Of = Mesh;
	Points.SetNumUninitialized(From.GetNumVertices());
	for (int32 I = 0; I < Points.Num(); ++I) Points[I] = From.VertexPosition(I);
	Index.SetNumUninitialized(Order->Num());
	for (int32 I = 0; I < Index.Num(); ++I) Index[I] = Order->Get(I);
	return true;
}

FAshHideSpot FAshHide::Out(const FVector& From, const FVector& Way, double AtMost) const
{
	TArray<FAshHideSpot> All;
	for (int32 I = 0; I + 2 < Index.Num(); I += 3)
	{
		const FVector A(Points[Index[I]]), E1 = FVector(Points[Index[I + 1]]) - A, E2 = FVector(Points[Index[I + 2]]) - A, P = Way ^ E2;
		const double Det = E1 | P;
		if (FMath::Abs(Det) < 1e-9) continue;
		const FVector T = From - A, Q = T ^ E1;
		const double U = (T | P) / Det, V = (Way | Q) / Det, D = (E2 | Q) / Det;
		if (U < 0.0 || V < 0.0 || U + V > 1.0 || D < 3.0) continue;
		FAshHideSpot& S = All.AddDefaulted_GetRef();
		for (int32 K = 0; K < 3; ++K) S.Corner[K] = int32(Index[I + K]);
		S.Share[0] = float(1.0 - U - V); S.Share[1] = float(U); S.Share[2] = float(V);
		S.Far = D;
	}
	if (All.IsEmpty()) return FAshHideSpot();
	All.Sort([](const FAshHideSpot& X, const FAshHideSpot& Y) { return X.Far < Y.Far; });
	int32 Best = 0;
	if (AtMost > 0.0)
	{
		while (Best + 1 < All.Num() && All[Best + 1].Far < AtMost) ++Best;
		return All[Best];
	}
	while (Best + 1 < All.Num() && All[Best + 1].Far < All[0].Far * 1.35 + 3.0) ++Best;
	return All[Best];
}

FVector FAshHide::Rest(const FAshHideSpot& S) const
{
	FVector3f Sum = FVector3f::ZeroVector;
	for (int32 K = 0; K < 3; ++K) Sum += Points[S.Corner[K]] * S.Share[K];
	return FVector(Sum);
}

void FAshHide::Bones(const UAshPoseComponent* Beast, TArray<FMatrix44f>& To) const { Bones(Beast->GetBoneSpaceTransforms(), To); }

void FAshHide::Bones(const TArray<FTransform>& Local, TArray<FMatrix44f>& To) const
{
	const USkeletalMesh* Mesh = Of.Get();
	const int32 N = Mesh ? Mesh->GetRefSkeleton().GetNum() : 0;
	To.Reset();
	if (Local.Num() != N) return;
	TArray<FTransform> Whole;
	Whole.SetNum(N);
	for (int32 I = 0; I < N; ++I)
	{
		const int32 Up = Mesh->GetRefSkeleton().GetParentIndex(I);
		Whole[I] = Up == INDEX_NONE ? Local[I] : Local[I] * Whole[Up];
		To.Add(Mesh->GetRefBasesInvMatrix()[I] * FMatrix44f(Whole[I].ToMatrixWithScale()));
	}
}

FVector FAshHide::Now(const FAshHideSpot& S, const TArray<FMatrix44f>& By) const
{
	const USkeletalMesh* Mesh = Of.Get();
	if (!Mesh || By.IsEmpty()) return Rest(S);
	const auto& Skin = Mesh->GetResourceForRendering()->LODRenderData[0].SkinWeightVertexBuffer;
	FVector Out = FVector::ZeroVector;
	for (int32 K = 0; K < 3; ++K)
		for (uint32 J = 0; J < 4; ++J)
			if (const float W = float(Skin.GetBoneWeight(S.Corner[K], J)) / 65535.f; W > 0.f)
				if (const int32 B = int32(Skin.GetBoneIndex(S.Corner[K], J)); By.IsValidIndex(B)) Out += FVector(By[B].TransformPosition(Points[S.Corner[K]])) * W * S.Share[K];
	return Out;
}

static FVector3f HidePoint(const USkeletalMesh& Mesh, const TArray<FVector3f>& Points, int32 P, const TArray<FMatrix44f>& By)
{
	const auto& Skin = Mesh.GetResourceForRendering()->LODRenderData[0].SkinWeightVertexBuffer;
	FVector3f At = FVector3f::ZeroVector;
	for (uint32 J = 0; J < 4; ++J)
		if (const float W = float(Skin.GetBoneWeight(P, J)) / 65535.f; W > 0.f)
			if (const int32 B = int32(Skin.GetBoneIndex(P, J)); By.IsValidIndex(B)) At += FVector3f(By[B].TransformPosition(Points[P])) * W;
	return At;
}

double FAshHide::Lowest(const UAshClip& Clip) const
{
	const USkeletalMesh* Mesh = Of.Get();
	TArray<FTransform> Local;
	TArray<FMatrix44f> By;
	UAshPoseComponent::Sample(Clip, 0.f, Local);
	Bones(Local, By);
	double Low = 0.0;
	if (Mesh && !By.IsEmpty())
	{
		Low = MAX_dbl;
		for (int32 P = 0; P < Points.Num(); ++P) Low = FMath::Min(Low, double(HidePoint(*Mesh, Points, P, By).Z));
	}
	return Low == MAX_dbl ? 0.0 : Low;
}

FVector FAshHide::LowestNow(const UAshPoseComponent* Beast) const
{
	const USkeletalMesh* Mesh = Of.Get();
	TArray<FMatrix44f> By;
	Bones(Beast, By);
	FVector Low = Beast->GetComponentLocation();
	if (Mesh && !By.IsEmpty())
	{
		Low.Z = MAX_dbl;
		for (int32 P = 0; P < Points.Num(); ++P)
			if (const FVector At = Beast->GetComponentTransform().TransformPosition(FVector(HidePoint(*Mesh, Points, P, By))); At.Z < Low.Z) Low = At;
	}
	return Low;
}

double FAshHide::Ahead(const UAshClip& Clip, float From, float To, double Beside) const
{
	const USkeletalMesh* Mesh = Of.Get();
	if (!Mesh) return 0.0;
	const auto& Skin = Mesh->GetResourceForRendering()->LODRenderData[0].SkinWeightVertexBuffer;
	constexpr int32 kLooks = 10;
	double Most = 0.0;
	TArray<FTransform> Local;
	TArray<FMatrix44f> By;
	for (int32 I = 0; I <= (To > From ? kLooks : 0); ++I)
	{
		UAshPoseComponent::Sample(Clip, FMath::Lerp(From, To, float(I) / kLooks), Local);
		Bones(Local, By);
		if (By.IsEmpty()) return 0.0;
		for (int32 P = 0; P < Points.Num(); ++P)
		{
			FVector3f At = FVector3f::ZeroVector;
			for (uint32 J = 0; J < 4; ++J)
				if (const float W = float(Skin.GetBoneWeight(P, J)) / 65535.f; W > 0.f)
					if (const int32 B = int32(Skin.GetBoneIndex(P, J)); By.IsValidIndex(B)) At += FVector3f(By[B].TransformPosition(Points[P])) * W;
			if (FMath::Abs(double(At.X)) < Beside) Most = FMath::Max(Most, double(-At.Y));
		}
	}
	return Most;
}

void FAshHide::Weights(const FAshHideSpot& S, TMap<int32, float>& To) const
{
	const USkeletalMesh* Mesh = Of.Get();
	if (!Mesh) return;
	const auto& Skin = Mesh->GetResourceForRendering()->LODRenderData[0].SkinWeightVertexBuffer;
	for (int32 K = 0; K < 3; ++K)
		for (uint32 J = 0; J < 4; ++J)
			if (const float W = float(Skin.GetBoneWeight(S.Corner[K], J)) / 65535.f; W > 0.f) To.FindOrAdd(int32(Skin.GetBoneIndex(S.Corner[K], J))) += W * S.Share[K];
}

// ---- The saddle ---------------------------------------------------------------------------------------------

namespace
{
struct FSaddleShape
{
	struct FPiece { TArray<FVector3f> At; TArray<FVector2f> Uv; TArray<FSkinWeightInfo> Skin; TArray<uint32> Index; };
	FPiece Cloth, Leather;

	static FSkinWeightInfo Pack(const TMap<int32, float>& W)
	{
		TArray<TPair<int32, float>> All;
		for (const auto& P : W) All.Add({P.Key, P.Value});
		All.Sort([](const auto& A, const auto& B) { return A.Value > B.Value; });
		float Sum = 0.f;
		for (int32 I = 0; I < FMath::Min(4, All.Num()); ++I) Sum += All[I].Value;
		FSkinWeightInfo Out;
		FMemory::Memzero(Out);
		int32 Left = 255;
		for (int32 I = 1; I < FMath::Min(4, All.Num()); ++I)
		{
			const int32 Byte = FMath::Clamp(FMath::RoundToInt(All[I].Value / FMath::Max(Sum, 1e-4f) * 255.f), 0, Left);
			Left -= Byte;
			Out.InfluenceBones[I] = FBoneIndexType(All[I].Key);
			Out.InfluenceWeights[I] = uint16(Byte * 257);
		}
		Out.InfluenceBones[0] = All.IsEmpty() ? 0 : FBoneIndexType(All[0].Key);
		Out.InfluenceWeights[0] = uint16(Left * 257);
		return Out;
	}

	// A piece laid round the body: rows along the back, columns round it. Thick: over the hide, by how far along (-1 the front, 1 the rear) and round (-1 to 1).
	static bool Lay(FPiece& To, const FAshHide& Hide, const FVector& Axis, double Front, double Rear, double FromAngle, double ToAngle, int32 Rows, int32 Columns,
		TFunctionRef<double(double, double)> Thick, const FVector2f& Repeats, bool bClose = false)
	{
		const int32 First = To.At.Num();
		TArray<double> Far;
		TArray<FAshHideSpot> Spots;
		const auto Ray = [&](int32 C) { const double A = FMath::DegreesToRadians(FMath::Lerp(FromAngle, ToAngle, double(C) / Columns)); return FVector(FMath::Sin(A), 0.0, FMath::Cos(A)); };
		for (int32 R = 0; R <= Rows; ++R)
			for (int32 C = 0; C <= Columns; ++C)
			{
				const FAshHideSpot S = Hide.Out(Axis + FVector(0.0, FMath::Lerp(Front, Rear, double(R) / Rows), 0.0), Ray(C));
				if (!S.IsValid()) return false;
				Spots.Add(S);
				Far.Add(S.Far);
			}
		// A strap goes from both sides under the belly, close to the body: behind the thighs, not round them.
		if (bClose)
			for (int32 R = 0; R <= Rows; ++R)
				for (const int32 Way : {1, -1})
					for (int32 C = Way > 0 ? 1 : Columns - 1; Way > 0 ? C <= Columns / 2 : C > Columns / 2; C += Way)
					{
						const int32 I = R * (Columns + 1) + C;
						const double Before = Far[I - Way];
						Spots[I] = Hide.Out(Axis + FVector(0.0, FMath::Lerp(Front, Rear, double(R) / Rows), 0.0), Ray(C), Before * 1.05 + 0.8);
						Far[I] = FMath::Min(Spots[I].Far, Before * 1.05 + 0.8);
					}
		for (int32 R = 0; R <= Rows; ++R)
			for (int32 C = 0; C <= Columns; ++C)
			{
				// It bridges hollows, as leather does, and goes into nothing.
				double Sum = 0.0;
				int32 N = 0;
				for (int32 Y = FMath::Max(0, R - 1); Y <= FMath::Min(Rows, R + 1); ++Y)
					for (int32 X = FMath::Max(0, C - 1); X <= FMath::Min(Columns, C + 1); ++X) { Sum += Far[Y * (Columns + 1) + X]; ++N; }
				const int32 I = R * (Columns + 1) + C;
				const double U = double(C) / Columns * 2.0 - 1.0, V = double(R) / Rows * 2.0 - 1.0;
				To.At.Add(FVector3f(Axis + FVector(0.0, FMath::Lerp(Front, Rear, double(R) / Rows), 0.0) + Ray(C) * (FMath::Max(Far[I], FMath::Min(Sum / N, Far[I] + 2.0)) + Thick(V, U))));
				To.Uv.Add(FVector2f(float(C) / Columns * Repeats.X, float(R) / Rows * Repeats.Y));
				TMap<int32, float> W;
				Hide.Weights(Spots[I], W);
				To.Skin.Add(Pack(W));
			}
		for (int32 R = 0; R < Rows; ++R)
			for (int32 C = 0; C < Columns; ++C)
			{
				const uint32 A = First + R * (Columns + 1) + C, B = A + 1, D = A + Columns + 1, E = D + 1;
				To.Index.Append({A, D, B, B, D, E});
			}
		return true;
	}

	// A bar between two points, all of it moved by the same bones, or its far end by others.
	static void Bar(FPiece& To, const FVector& A, const FVector& B, const FVector& Broad, double Wide, double Thin, const FSkinWeightInfo& W, const FSkinWeightInfo* Far = nullptr)
	{
		const FVector Along = (B - A).GetSafeNormal(), X = (Broad - Along * (Broad | Along)).GetSafeNormal() * Wide * 0.5, Y = (Along ^ X).GetSafeNormal() * Thin * 0.5;
		const FVector Ring[4] = {X + Y, X - Y, -X - Y, -X + Y};
		for (int32 S = 0; S < 4; ++S)
		{
			const uint32 N = To.At.Num();
			const FVector P = Ring[S], Q = Ring[(S + 1) % 4];
			for (const FVector& V : {A + P, A + Q, B + P, B + Q}) To.At.Add(FVector3f(V));
			To.Skin.Append({W, W, Far ? *Far : W, Far ? *Far : W});
			const float Long = float((B - A).Size() / 20.0);
			To.Uv.Append({FVector2f(0.f, 0.f), FVector2f(0.3f, 0.f), FVector2f(0.f, Long), FVector2f(0.3f, Long)});
			To.Index.Append({N, N + 1, N + 2, N + 2, N + 1, N + 3, N, N + 2, N + 1, N + 2, N + 3, N + 1});  // seen from both sides
		}
	}
};
}

static USkeletalMesh* SaddleMesh(const UAshPoseComponent* Beast, const FAshSeat& Seat, bool bInHand)
{
	const USkeletalMesh* Back = Cast<USkeletalMesh>(Beast->GetSkinnedAsset());
	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(Beast);
	FAshHide Hide;
	if (!Back || !Assets || !Hide.Read(Beast)) return nullptr;
	static TMap<TPair<TWeakObjectPtr<const USkeletalMesh>, bool>, TWeakObjectPtr<USkeletalMesh>> Made;
	TWeakObjectPtr<USkeletalMesh>& Known = Made.FindOrAdd({Back, bInHand});
	if (Known.IsValid()) return Known.Get();
	const double Size = FMath::Max(0.1, Beast->GetComponentScale().Z), Cm = 1.0 / Size;
	const FReferenceSkeleton& Bones = Back->GetRefSkeleton();
	FTransform Rest = FTransform::Identity;
	for (int32 I = Bones.FindBoneIndex(Seat.Bone); I != INDEX_NONE; I = Bones.GetParentIndex(I)) Rest = Rest * Bones.GetRefBonePose()[I];
	const FVector Mid = Rest.GetLocation() - FVector(0.0, Seat.Fore * Cm, 0.0);
	const FAshHideSpot Top = Hide.Out(Mid, FVector::UpVector);
	if (!Top.IsValid()) return nullptr;
	const FVector Axis(0.0, Mid.Y, Mid.Z + Top.Far - 42.0 * Cm);
	const auto Hem = [](double V, double U) { return FMath::SmoothStep(0.0, 0.16, 1.0 - FMath::Max(FMath::Abs(V), FMath::Abs(U))); };
	FSaddleShape S;
	if (!FSaddleShape::Lay(S.Cloth, Hide, Axis, -36.0 * Cm, 36.0 * Cm, -80.0, 80.0, 12, 20, [&](double V, double U) { return (0.3 + 1.3 * Hem(V, U)) * Cm; }, FVector2f(1.f, 1.f))) return nullptr;
	FSaddleShape::Lay(S.Leather, Hide, Axis, -25.0 * Cm, 27.0 * Cm, -46.0, 46.0, 14, 16, [&](double V, double U)
	{
		// Higher before and behind, so that one sits in it.
		const double Over = FMath::Square(FMath::Cos(U * UE_DOUBLE_HALF_PI)), Rear = FMath::SmoothStep(0.45, 0.92, V), Front = FMath::SmoothStep(0.5, 0.92, -V);
		return (0.8 + (UAshSaddleComponent::kThick - 0.8 + Over * (Rear * 8.0 + Front * 6.0)) * Hem(V * 0.97, U)) * Cm;
	}, FVector2f(2.f, 2.f));
	for (const double At : {-9.0, 9.0}) FSaddleShape::Lay(S.Leather, Hide, Axis, (At - 2.6) * Cm, (At + 2.6) * Cm, 44.0, 316.0, 1, 30, [&](double, double) { return 1.9 * Cm; }, FVector2f(8.f, 0.3f), true);
	// Stirrups: a strap from under the seat's edge, and an iron about the foot (AshRide.h says where that is).
	const FVector Hips = Mid + FVector(0.0, 0.0, Seat.Up * 1.0 + (Mid.Z - Rest.GetLocation().Z) * 0.0);
	for (const double Way : {-1.0, 1.0})
	{
		const FAshHideSpot From = Hide.Out(Axis + FVector(0.0, -2.0 * Cm, 0.0), FVector(Way * FMath::Sin(FMath::DegreesToRadians(50.0)), 0.0, FMath::Cos(FMath::DegreesToRadians(50.0))));
		if (!From.IsValid()) continue;
		TMap<int32, float> W;
		Hide.Weights(Top, W);  // as the one who sits there moves
		const FSkinWeightInfo Same = FSaddleShape::Pack(W);
		const FVector Foot = Hips + FVector(Way * Seat.FootOut, -Seat.FootFore - 7.0, -Seat.FootDown - 8.0) * Cm, Ahead(0.0, 1.0, 0.0), Side(1.0, 0.0, 0.0);
		const FVector Neck = Foot + FVector(0.0, 0.0, 16.0 * Cm), Begins = Hide.Rest(From) + FVector(Way * 2.5, 0.0, 1.0) * Cm;
		FSaddleShape::Bar(S.Leather, Begins, Neck, Ahead, 3.2 * Cm, 0.6 * Cm, Same);
		for (const double In : {-5.5, 5.5}) FSaddleShape::Bar(S.Leather, Neck, Foot + Side * In * Cm, Ahead, 1.6 * Cm, 1.0 * Cm, Same);
		FSaddleShape::Bar(S.Leather, Foot - Side * 6.2 * Cm, Foot + Side * 6.2 * Cm, Ahead, 5.0 * Cm, 1.0 * Cm, Same);
	}

	// A band over the nose, and reins from it along the neck to the hands, or to the front of the saddle while nobody sits there. They begin with the head and
	// end with the seat, and go by the hide in between.
	if (const int32 Skull = Bones.FindBoneIndex(TEXT("Bip01 Head")); Skull != INDEX_NONE)
	{
		FTransform At = FTransform::Identity;
		for (int32 I = Skull; I != INDEX_NONE; I = Bones.GetParentIndex(I)) At = At * Bones.GetRefBonePose()[I];
		const FVector Head = At.GetLocation();
		const FAshHideSpot Nose = Hide.Out(Head, FVector(0.0, -1.0, 0.0));
		const FVector Muzzle = Head - FVector(0.0, (Nose.IsValid() ? Nose.Far * 0.55 : 30.0 * Cm), 0.0);
		FSaddleShape::Lay(S.Leather, Hide, FVector(0.0, Muzzle.Y, Muzzle.Z), -2.2 * Cm, 2.2 * Cm, -95.0, 95.0, 1, 20, [&](double, double) { return 1.0 * Cm; }, FVector2f(5.f, 0.3f), true);
		TMap<int32, float> Sits;
		Hide.Weights(Top, Sits);
		for (const double Way : {-1.0, 1.0})
		{
			const FAshHideSpot Bit = Hide.Out(Muzzle, FVector(Way, 0.0, -0.05).GetSafeNormal());
			if (!Bit.IsValid()) continue;
			const FVector From = Hide.Rest(Bit) + FVector(Way * 1.2, 0.0, 0.0) * Cm;
			const FVector To = bInHand ? Hips + FVector(Way * (Seat.HandOut - 1.0), -Seat.HandFore - 7.0, Seat.HandUp - 3.0) * Cm : Hide.Rest(Top) + FVector(Way * 5.0, -19.0, 11.0) * Cm;
			constexpr int32 kLinks = 22;
			FVector Last;
			FSkinWeightInfo LastSkin;
			for (int32 I = 0; I <= kLinks; ++I)
			{
				const double T = double(I) / kLinks, Hang = FMath::Sin(T * UE_DOUBLE_PI) * (bInHand ? 5.0 : 9.0) * Cm;
				FVector P = FMath::Lerp(From, To, T) - FVector(0.0, 0.0, Hang);
				// Over the hide, never in it.
				const FVector In(0.0, P.Y, FMath::Lerp(Head.Z, Axis.Z, T));
				TMap<int32, float> W;
				if (const FAshHideSpot On = Hide.Out(In, (P - In).GetSafeNormal()); On.IsValid())
				{
					if ((P - In).Size() < On.Far + 1.2 * Cm) P = In + (P - In).GetSafeNormal() * (On.Far + 1.2 * Cm);
					Hide.Weights(On, W);
				}
				const float End = float(FMath::SmoothStep(0.5, 0.95, T)), Start = float(1.0 - FMath::SmoothStep(0.0, 0.25, T));
				for (auto& [Bone, Share] : W) Share *= FMath::Max(0.f, 1.f - End - Start);
				TMap<int32, float> Bites;
				Hide.Weights(Bit, Bites);
				for (const auto& [Bone, Share] : Bites) W.FindOrAdd(Bone) += Share * Start;
				for (const auto& [Bone, Share] : Sits) W.FindOrAdd(Bone) += Share * End;
				const FSkinWeightInfo Skin_ = FSaddleShape::Pack(W);
				if (I > 0) FSaddleShape::Bar(S.Leather, Last, P, FVector(0.0, 0.0, 1.0), 2.2 * Cm, 0.5 * Cm, LastSkin, &Skin_);
				Last = P;
				LastSkin = Skin_;
			}
		}
	}

	USkeletalMesh* Mesh = NewObject<USkeletalMesh>(Assets, NAME_None, RF_Transient);
	Mesh->SetRefSkeleton(Bones);
	Mesh->CalculateInvRefMatrices();
	Mesh->NeverStream = true;
	Mesh->AllocateResourceForRendering();
	FSkeletalMeshLODInfo& Info = Mesh->AddLODInfo();
	Info.ScreenSize = 1.f;
	FSkeletalMeshLODRenderData* L = new FSkeletalMeshLODRenderData();
	Mesh->GetResourceForRendering()->LODRenderData.Add(L);
	const int32 Count = S.Cloth.At.Num() + S.Leather.At.Num();
	L->StaticVertexBuffers.PositionVertexBuffer.Init(Count, true);
	L->StaticVertexBuffers.StaticMeshVertexBuffer.Init(Count, 1, true);
	L->StaticVertexBuffers.ColorVertexBuffer.Init(Count, true);
	TArray<FSkinWeightInfo> Skin;
	TArray<uint32> Order;
	TArray<FSkeletalMaterial> Looks;
	FBox Box(ForceInit);
	const int32 BoneCount = Bones.GetNum();
	for (const auto& [Piece, Picture] : {TPair<const FSaddleShape::FPiece*, const char*>{&S.Cloth, "tx_rug_06.tga"}, TPair<const FSaddleShape::FPiece*, const char*>{&S.Leather, "tx_guar_leathr01.tga"}})
	{
		const int32 First = Skin.Num(), FirstIndex = Order.Num(), N = Piece->At.Num();
		TArray<FVector3f> Up;
		Up.SetNumZeroed(N);
		for (int32 I = 0; I + 2 < Piece->Index.Num(); I += 3)
		{
			const uint32 A = Piece->Index[I], B = Piece->Index[I + 1], C = Piece->Index[I + 2];
			const FVector3f Face = FVector3f::CrossProduct(Piece->At[C] - Piece->At[A], Piece->At[B] - Piece->At[A]);
			for (const uint32 K : {A, B, C}) Up[K] += Face;
		}
		for (int32 I = 0; I < N; ++I)
		{
			const FVector3f P = Piece->At[I];
			FVector3f Normal = Up[I].GetSafeNormal();
			if (Normal.IsNearlyZero()) Normal = (P - FVector3f(Axis.X, P.Y, Axis.Z)).GetSafeNormal();
			FVector3f X, Y;
			Normal.FindBestAxisVectors(X, Y);
			L->StaticVertexBuffers.PositionVertexBuffer.VertexPosition(First + I) = P;
			L->StaticVertexBuffers.StaticMeshVertexBuffer.SetVertexTangents(First + I, X, Y, Normal);
			L->StaticVertexBuffers.StaticMeshVertexBuffer.SetVertexUV(First + I, 0, Piece->Uv[I]);
			L->StaticVertexBuffers.ColorVertexBuffer.VertexColor(First + I) = FColor::White;
			Box += FVector(P);
		}
		Skin.Append(Piece->Skin);
		for (const uint32 I : Piece->Index) Order.Add(I + First);
		FSkelMeshRenderSection& Part = *new (L->RenderSections) FSkelMeshRenderSection();
		Part.MaterialIndex = uint16(Looks.Num());
		Part.BaseIndex = FirstIndex;
		Part.NumTriangles = Piece->Index.Num() / 3;
		Part.BaseVertexIndex = First;
		Part.NumVertices = N;
		Part.MaxBoneInfluences = 4;
		Part.bCastShadow = true;
		for (int32 B = 0; B < BoneCount; ++B) Part.BoneMap.Add(FBoneIndexType(B));
		Part.DuplicatedVerticesBuffer.Init(N, TMap<int32, TArray<int32>>());
		ash::nif::MeshMaterial M;
		M.baseTexture = Picture;
		Looks.Add(FSkeletalMaterial(Assets->Material(M), FName(*FString::Printf(TEXT("slot%d"), Looks.Num()))));
		Looks.Last().UVChannelData = FMeshUVChannelInfo(1.f);
	}
	L->SkinWeightVertexBuffer.SetMaxBoneInfluences(4);
	L->SkinWeightVertexBuffer.SetNeedsCPUAccess(true);
	L->SkinWeightVertexBuffer = Skin;
	L->MultiSizeIndexContainer.RebuildIndexBuffer(sizeof(uint32), Order);
	for (int32 B = 0; B < BoneCount; ++B) { L->ActiveBoneIndices.Add(FBoneIndexType(B)); L->RequiredBones.Add(FBoneIndexType(B)); }
	Mesh->SetMaterials(Looks);
	Mesh->SetImportedBounds(FBoxSphereBounds(Box));
	USkeleton* Skel = NewObject<USkeleton>(Assets, NAME_None, RF_Transient);
	Skel->MergeAllBonesToBoneTree(Mesh);
	Mesh->SetSkeleton(Skel);
	Mesh->InitResources();
	Known = Mesh;
	UE_LOG(LogAshSaddle, Display, TEXT("A saddle of %d triangles"), Order.Num() / 3);
	return Mesh;
}

UAshSaddleComponent::UAshSaddleComponent() { PrimaryComponentTick.bCanEverTick = true; }

UAshSaddleComponent* UAshSaddleComponent::PutOn(AActor* Beast)
{
	if (!Beast) return nullptr;
	if (UAshSaddleComponent* Has = Beast->FindComponentByClass<UAshSaddleComponent>()) return Has;
	UAshPoseComponent* Pose = Beast->FindComponentByClass<UAshPoseComponent>();
	const UAshReferenceComponent* R = Beast->FindComponentByClass<UAshReferenceComponent>();
	if (!Pose || !R) return nullptr;
	FAshSeat Seat = UAshRideComponent::SeatOf(R->BaseId.ToString());
	UAshRideComponent::Fit(Pose, Seat);
	USkeletalMesh* Mesh = SaddleMesh(Pose, Seat, false);
	if (!Mesh) { UE_LOG(LogAshSaddle, Warning, TEXT("No saddle fits %s"), *R->BaseId.ToString()); return nullptr; }
	UAshSaddleComponent* S = NewObject<UAshSaddleComponent>(Beast, TEXT("Saddle"));
	S->SetupAttachment(Pose);
	S->SetSkinnedAssetAndUpdate(Mesh);
	S->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	S->Under = Pose;
	S->Loose = Mesh;
	S->InHand = SaddleMesh(Pose, Seat, true);
	S->AddTickPrerequisiteComponent(Pose);
	Beast->AddInstanceComponent(S);
	S->RegisterComponent();
	return S;
}

void UAshSaddleComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	AshRide::Tick(GetOwner(), DeltaTime);
	const UAshPoseComponent* Pose = Under.Get();
	if (USkeletalMesh* Want = AshRide::Ridden(GetOwner()) ? InHand.Get() : Loose.Get(); Want && GetSkinnedAsset() != Want) SetSkinnedAssetAndUpdate(Want);
	if (!Pose || Pose->GetBoneSpaceTransforms().Num() != BoneSpaceTransforms.Num()) return;
	BoneSpaceTransforms = Pose->GetBoneSpaceTransforms();
	RefreshBoneTransforms();
}
