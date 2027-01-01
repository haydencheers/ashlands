#include "AshStorm.h"

#include "AshAssets.h"
#include "AshCells.h"
#include "AshCombatComponent.h"
#include "AshPlayer.h"
#include "AshSky.h"

#include "Async/Async.h"
#include "Components/DecalComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/VolumeTexture.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "TextureResource.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshStorm, Log, All);

namespace
{
enum { Near, Far, Splash, Ash, Snow, Bolt, LayerCount };
constexpr float kNothing = -1.0e9f;
TAutoConsoleVariable<float> CVarAshPuddles(TEXT("Ash.Puddles"), 0.f, TEXT("How far puddles spread in rain: 0 as made, 0.1 clearly more, -1 none"));
// Red Mountain's mouth (cm): ash and blight blow away from it.
const FVector2D kRedMountain(26400.0, -91900.0);

}  // namespace

// A cloud of squares, laid out in rows: each corner carries which corner it is and four random numbers, and the material
// puts it where it belongs.
UStaticMesh* UAshAssetSubsystem::Squares(int32 Count, UMaterialInterface* Look)
{
	if (const TObjectPtr<UStaticMesh>* Made = SquaresMade.Find(Count)) return *Made;
	FMeshDescription Desc;
	FStaticMeshAttributes Attr(Desc);
	Attr.Register();
	Attr.GetVertexInstanceUVs().SetNumChannels(3);
	const FPolygonGroupID Group = Desc.CreatePolygonGroup();
	Attr.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Fall");
	Desc.ReserveNewVertices(Count * 4);
	Desc.ReserveNewVertexInstances(Count * 4);
	Desc.ReserveNewTriangles(Count * 2);
	FRandomStream Dice(20261230);
	static const FVector2f Corners[4] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
	for (int32 I = 0; I < Count; ++I)
	{
		const FVector2f A(Dice.FRand(), Dice.FRand()), B(Dice.FRand(), (I + 0.5f) / Count);
		FVertexInstanceID V[4];
		for (int32 K = 0; K < 4; ++K)
		{
			const FVertexID P = Desc.CreateVertex();
			Attr.GetVertexPositions()[P] = FVector3f(Corners[K].X + float(I % 200) * 3.f, float(I / 200) * 3.f, Corners[K].Y);  // apart: the builder compares what lies together, every corner with every other
			V[K] = Desc.CreateVertexInstance(P);
			Attr.GetVertexInstanceNormals()[V[K]] = FVector3f(0, 0, 1);
			Attr.GetVertexInstanceTangents()[V[K]] = FVector3f(1, 0, 0);
			Attr.GetVertexInstanceBinormalSigns()[V[K]] = 1.f;
			Attr.GetVertexInstanceColors()[V[K]] = FVector4f(1, 1, 1, 1);
			Attr.GetVertexInstanceUVs().Set(V[K], 0, Corners[K]);
			Attr.GetVertexInstanceUVs().Set(V[K], 1, A);
			Attr.GetVertexInstanceUVs().Set(V[K], 2, B);
		}
		Desc.CreateTriangle(Group, TArray<FVertexInstanceID>{V[0], V[1], V[2]});
		Desc.CreateTriangle(Group, TArray<FVertexInstanceID>{V[0], V[2], V[3]});
	}
	UStaticMesh* Mesh = NewObject<UStaticMesh>(this);
	SquaresMade.Add(Count, Mesh);
	Mesh->bSupportRayTracing = false;
	Mesh->GetStaticMaterials().Add(FStaticMaterial(Look, TEXT("Fall"), TEXT("Fall")));
	UStaticMesh::FBuildMeshDescriptionsParams P;
	P.bBuildSimpleCollision = false;
	P.bFastBuild = true;
	P.bAllowCpuAccess = false;
	Mesh->BuildFromMeshDescriptions({&Desc}, P);
	return Mesh;
}

namespace
{

UMaterialInterface* StormMaster(const TCHAR* Name)
{
	return LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Ashlands/Materials/%s.%s"), Name, Name));
}

constexpr int32 kSquares[LayerCount] = {9000, 5000, 3000, 9001, 11000, 1};  // no two alike: each cloud is a mesh of its own
}  // namespace

void UAshStormComponent::MakeReady(const UWorld* World)
{
	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(World);
	UMaterialInterface* Look = StormMaster(TEXT("M_AshSkyfall"));
	if (Assets && Look) for (const int32 Count : kSquares) Assets->Squares(Count, Look);
}

bool UAshStormComponent::Build()
{
	if (bFailed) return false;
	if (Meshes.Num()) return true;
	UMaterialInterface *FallLook = StormMaster(TEXT("M_AshSkyfall")), *DustLook = StormMaster(TEXT("M_AshDust")), *CoverLook = StormMaster(TEXT("M_AshGround")), *ShineLook = StormMaster(TEXT("M_AshGroundWet")), *PuddleLook = StormMaster(TEXT("M_AshPuddle"));
	if (!FallLook || !DustLook || !CoverLook || !ShineLook || !PuddleLook) { bFailed = true; UE_LOG(LogAshStorm, Warning, TEXT("No materials for the weather")); return false; }

	const double Began = FPlatformTime::Seconds();
	Map = UTexture2D::CreateTransient(kSide, kSide, PF_R32_FLOAT);
	Map->Filter = TF_Nearest;
	Map->AddressX = Map->AddressY = TA_Wrap;
	Map->SRGB = false;
	Heights.Init(kNothing, kSide * kSide);
	Known.Init(FIntPoint(MAX_int32, 0), kSide * kSide);
	if (FTexture2DMipMap& Mip = Map->GetPlatformData()->Mips[0]; void* To = Mip.BulkData.Lock(LOCK_READ_WRITE))
	{
		FMemory::Memcpy(To, Heights.GetData(), Heights.Num() * sizeof(float));
		Mip.BulkData.Unlock();
	}
	Map->UpdateResource();
	Hollows = UTexture2D::CreateTransient(kSide, kSide, PF_R32_FLOAT);
	Hollows->Filter = TF_Bilinear;
	Hollows->AddressX = Hollows->AddressY = TA_Wrap;
	Hollows->SRGB = false;
	if (FTexture2DMipMap& Mip = Hollows->GetPlatformData()->Mips[0]; void* To = Mip.BulkData.Lock(LOCK_READ_WRITE))
	{
		FMemory::Memzero(To, Heights.Num() * sizeof(float));
		Mip.BulkData.Unlock();
	}
	Hollows->UpdateResource();
	const int32 Half = kSide / 2 - 1;
	for (int32 Y = -Half; Y <= Half; ++Y) for (int32 X = -Half; X <= Half; ++X) Order.Add(FIntPoint(X, Y));
	Order.Sort([](const FIntPoint& A, const FIntPoint& B) { return A.X * A.X + A.Y * A.Y < B.X * B.X + B.Y * B.Y; });

	AActor* Owner = GetOwner();
	const auto Hang = [Owner](UPrimitiveComponent* C)
	{
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetVisibleInRayTracing(false);
		C->SetAffectDistanceFieldLighting(false);
		C->SetMobility(EComponentMobility::Movable);
		C->SetUsingAbsoluteLocation(true);
		C->SetUsingAbsoluteRotation(true);
		C->SetUsingAbsoluteScale(true);
		C->SetupAttachment(Owner->GetRootComponent());
	};
	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(this);
	if (!Assets) return false;
	Slid.SetNumZeroed(LayerCount);
	for (int32 I = 0; I < LayerCount; ++I)
	{
		UMaterialInstanceDynamic* Look = UMaterialInstanceDynamic::Create(FallLook, this);
		Look->SetTextureParameterValue(TEXT("Map"), Map);
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Owner);
		C->SetStaticMesh(Assets->Squares(kSquares[I], FallLook));
		C->SetMaterial(0, Look);
		Hang(C);
		C->SetBoundsScale(I == Bolt ? 400000.f : 5000.f);
		C->SetVisibility(false);
		C->RegisterComponent();
		Meshes.Add(C);
		Looks.Add(Look);
	}
	// Width and length or least and greatest (cm), what it is, how it is seen.
	const auto Dress = [this](int32 I, float Shape, float A, float B, const FLinearColor& Colour, float Opacity)
	{
		Looks[I]->SetScalarParameterValue(TEXT("Shape"), Shape);
		Looks[I]->SetScalarParameterValue(TEXT("SizeA"), A);
		Looks[I]->SetScalarParameterValue(TEXT("SizeB"), B);
		Looks[I]->SetVectorParameterValue(TEXT("Colour"), Colour);
		Looks[I]->SetScalarParameterValue(TEXT("Opacity"), Opacity);
	};
	Dress(Near, 0, 0.16f, 24.f, FLinearColor(0.62f, 0.68f, 0.75f), 0.30f);
	Dress(Far, 0, 0.9f, 75.f, FLinearColor(0.55f, 0.6f, 0.67f), 0.07f);
	Dress(Splash, 3, 4.2f, 4.2f, FLinearColor(0.62f, 0.67f, 0.72f), 0.30f);
	Dress(Ash, 1, 0.8f, 3.2f, FLinearColor(0.10f, 0.08f, 0.065f), 0.9f);
	Dress(Snow, 2, 1.1f, 2.6f, FLinearColor(1.15f, 1.2f, 1.25f), 0.95f);
	Dress(Bolt, 4, 26000.f, 52000.f, FLinearColor(0.72f, 0.78f, 1.f), 1.f);

	for (int32 I = 0; I < 2; ++I)
	{
		UMaterialInstanceDynamic* Look = UMaterialInstanceDynamic::Create(DustLook, this);
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Owner);
		C->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		C->SetMaterial(0, Look);
		Hang(C);
		C->SetWorldScale3D(FVector(190.f, 190.f, I ? 24.f : 90.f));
		C->SetVisibility(false);
		C->RegisterComponent();
		Clouds.Add(C);
		CloudLooks.Add(Look);
	}
	for (UMaterialInterface* Master : {CoverLook, ShineLook, PuddleLook})
	{
		UMaterialInstanceDynamic* Look = UMaterialInstanceDynamic::Create(Master, this);
		Look->SetTextureParameterValue(TEXT("Map"), Map);
		Look->SetTextureParameterValue(TEXT("Hollows"), Hollows);
		UDecalComponent* D = NewObject<UDecalComponent>(Owner);
		D->SetUsingAbsoluteLocation(true);
		D->SetUsingAbsoluteRotation(true);
		D->SetupAttachment(Owner->GetRootComponent());
		D->DecalSize = FVector(6000.f, 14000.f, 14000.f);
		D->SetWorldRotation(FRotator(-90.f, 0.f, 0.f));
		D->SetFadeScreenSize(0.f);
		D->SetSortOrder(Layers.Num());  // the water over the wet
		D->SetDecalMaterial(Look);
		D->SetVisibility(false);
		D->RegisterComponent();
		Layers.Add(D);
		LayerLooks.Add(Look);
	}
	UE_LOG(LogAshStorm, Display, TEXT("Weather made ready in %.0f ms"), (FPlatformTime::Seconds() - Began) * 1000.0);
	return true;
}

// The height of the highest thing at each place about the eye, kept in a map that repeats: what comes into reach takes the place of
// what goes out of it.
void UAshStormComponent::LookDown(const FVector& Eye)
{
	UWorld* W = GetWorld();
	const FIntPoint Here(FMath::FloorToInt(Eye.X / kCell), FMath::FloorToInt(Eye.Y / kCell));
	const bool bFirst = Middle.X == MAX_int32 || FMath::Abs(Here.X - Middle.X) + FMath::Abs(Here.Y - Middle.Y) > kSide / 2;
	if (Here != Middle) { Middle = Here; Cursor = 0; }
	FCollisionQueryParams Q(SCENE_QUERY_STAT(AshStormRoof), false, W->GetFirstPlayerController() ? W->GetFirstPlayerController()->GetPawn() : nullptr);
	bool bNew = false;
	const auto Slot = [](const FIntPoint& C) { return ((C.Y % kSide + kSide) % kSide) * kSide + (C.X % kSide + kSide) % kSide; };
	const auto Measure = [&](const FIntPoint& C)
	{
		const FVector From((C.X + 0.5) * kCell, (C.Y + 0.5) * kCell, Eye.Z + 4000.0);
		FHitResult Hit;
		const int32 S = Slot(C);
		const float Was = Heights[S];
		Heights[S] = W->LineTraceSingleByChannel(Hit, From, From - FVector(0, 0, 9000.0), ECC_Visibility, Q) && !Hit.bStartPenetrating ? float(Hit.ImpactPoint.Z) : kNothing;
		bNew |= Known[S] != C || FMath::Abs(Heights[S] - Was) > 1.f;
		Known[S] = C;
	};
	int32 Left = bFirst ? 5000 : 180;
	for (; Cursor < Order.Num() && Left > 0; ++Cursor)
		if (const FIntPoint C = Middle + Order[Cursor]; Known[Slot(C)] != C) { Measure(C); --Left; }
	// Doors, people's lamps, what a script raised: looked at again by and by.
	for (int32 I = 0; I < 12 && Left > 0; ++I) { Again = (Again + 1) % FMath::Min(4000, Order.Num()); Measure(Middle + Order[Again]); }
	bHollowsOld |= bNew;
	if (!bNew || !Map->GetResource()) return;
	// Only what is some two metres wide keeps the rain off: a rope, a branch or a post left a dry square on the ground (the owner, 31 December).
	// The lowest of three by three: what is narrower goes, and a rock whose rim hangs over part of a square no longer keeps all of it dry.
	{
		TArray<float> Between;
		Between.SetNumUninitialized(Heights.Num());
		Shelter = Heights;
		for (const int32 Step : {1, kSide})
			{
				for (int32 Y = 0; Y < kSide; ++Y)
					for (int32 X = 0; X < kSide; ++X)
					{
						const int32 A = Step == 1 ? Y * kSide + (X + kSide - 1) % kSide : ((Y + kSide - 1) % kSide) * kSide + X, B = Step == 1 ? Y * kSide + (X + 1) % kSide : ((Y + 1) % kSide) * kSide + X, C = Y * kSide + X;
						Between[C] = FMath::Min3(Shelter[A], Shelter[B], Shelter[C]);
					}
				Swap(Between, Shelter);
			}
	}
	const int32 Bytes = Shelter.Num() * sizeof(float);
	uint8* Copy = static_cast<uint8*>(FMemory::Malloc(Bytes));
	FMemory::Memcpy(Copy, Shelter.GetData(), Bytes);
	FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, kSide, kSide);
	Map->UpdateTextureRegions(0, 1, Region, kSide * sizeof(float), sizeof(float), Copy, [](uint8* Data, const FUpdateTextureRegion2D* Rg) { FMemory::Free(Data); delete Rg; });
}

// Water gathers where the ground is low and level. The old land is a grid of triangles 1.7 m wide, so the heights are first smoothed over
// more than that: nothing narrower than some four metres says anything here. Worked out beside the game.
static TArray<float> StormHollows(const TArray<float>& Heights, int32 Side, float Cell, float Nothing)
{
	constexpr int32 kReach = 8;
	const auto At = [Side](int32 X, int32 Y) { return ((Y + Side) % Side) * Side + (X + Side) % Side; };
	TArray<FVector4f> About;
	for (int32 Y = -kReach; Y <= kReach; ++Y)
		for (int32 X = -kReach; X <= kReach; ++X)
			About.Add(FVector4f(X, Y, FMath::Exp(-(X * X + Y * Y) / (2.f * 2.4f * 2.4f)), FMath::Exp(-(X * X + Y * Y) / (2.f * 5.f * 5.f))));
	TArray<float> Near, Out;
	TArray<float> Low;
	Near.SetNumUninitialized(Side * Side);
	Low.SetNumUninitialized(Side * Side);
	Out.SetNumUninitialized(Side * Side);
	for (int32 Y = 0; Y < Side; ++Y)
		for (int32 X = 0; X < Side; ++X)
		{
			const float Here = Heights[At(X, Y)];
			float A = 0.f, AW = 0.f, B = 0.f, BW = 0.f;
			if (Here > Nothing)
				for (const FVector4f& N : About)
				{
					const float Up = Heights[At(X + int32(N.X), Y + int32(N.Y))] - Here;
					if (FMath::Abs(Up) > 160.f) continue;  // a wall or a roof is no part of the ground
					A += Up * N.Z; AW += N.Z;
					B += Up * N.W; BW += N.W;
				}
			Near[At(X, Y)] = AW > 0.f ? Here + A / AW : Nothing;
			Low[At(X, Y)] = AW > 0.f ? FMath::Clamp((B / BW - A / AW) / 9.f, -1.f, 1.f) : -1.f;
		}
	for (int32 Y = 0; Y < Side; ++Y)
		for (int32 X = 0; X < Side; ++X)
		{
			const float E = Near[At(X + 2, Y)], W = Near[At(X - 2, Y)], N = Near[At(X, Y + 2)], S = Near[At(X, Y - 2)];
			const float Slope = FMath::Min(FMath::Min(E, W), FMath::Min(N, S)) > Nothing ? FMath::Sqrt(FMath::Square(E - W) + FMath::Square(N - S)) / (4.f * Cell) : 1.f;
			Out[At(X, Y)] = FMath::Clamp(Low[At(X, Y)] * 0.6f - FMath::Max(0.f, Slope - 0.04f) * 9.f, -1.5f, 1.f);
		}
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		Near = Out;
		for (int32 Y = 0; Y < Side; ++Y)
			for (int32 X = 0; X < Side; ++X)
			{
				float Sum = 0.f;
				for (int32 V = -1; V <= 1; ++V) for (int32 U = -1; U <= 1; ++U) Sum += Near[At(X + U, Y + V)];
				Out[At(X, Y)] = Sum / 9.f;
			}
	}
	return Out;
}

void UAshStormComponent::FindHollows(float DeltaTime)
{
	HollowsIn -= DeltaTime;
	if (!Finding.IsValid())
	{
		if (HollowsIn > 0.f || !bHollowsOld || Wet <= 0.01f) return;
		bHollowsOld = false;
		HollowsIn = 0.4f;
		Finding = Async(EAsyncExecution::ThreadPool, [Of = Heights]() { return StormHollows(Of, kSide, kCell, kNothing); });
		return;
	}
	if (!Finding.IsReady()) return;
	const TArray<float> Out = Finding.Get();
	Finding = {};
	HollowsNow = Out;
	if (!Hollows->GetResource()) return;
	const int32 Bytes = Out.Num() * sizeof(float);
	uint8* Copy = static_cast<uint8*>(FMemory::Malloc(Bytes));
	FMemory::Memcpy(Copy, Out.GetData(), Bytes);
	FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, kSide, kSide);
	Hollows->UpdateTextureRegions(0, 1, Region, kSide * sizeof(float), sizeof(float), Copy, [](uint8* Data, const FUpdateTextureRegion2D* Rg) { FMemory::Free(Data); delete Rg; });
}

// The patches of AshMaterials.cpp (GPatches), word for word: whoever changes one changes the other.
namespace StormPatch
{
static uint32 Stir(uint32 A) { A ^= A >> 16; A *= 0x9E3779B9u; A ^= A >> 15; A *= 0x9E3779B9u; return A ^ (A >> 16); }
static FVector2f Slope(FVector2f P) { const uint32 N = Stir(uint32(int32(P.X)) + Stir(uint32(int32(P.Y)))); return FVector2f(float(N & 65535u), float(N >> 16)) / 32767.5f - FVector2f(1.f, 1.f); }
static float One(FVector2f P)
{
	const FVector2f I(FMath::FloorToFloat(P.X), FMath::FloorToFloat(P.Y)), F = P - I;
	const FVector2f U = F * F * F * (F * (F * 6.f - FVector2f(15.f, 15.f)) + FVector2f(10.f, 10.f));
	const auto Dot = [&](float X, float Y) { return Slope(I + FVector2f(X, Y)) | (F - FVector2f(X, Y)); };
	return FMath::Lerp(FMath::Lerp(Dot(0, 0), Dot(1, 0), U.X), FMath::Lerp(Dot(0, 1), Dot(1, 1), U.X), U.Y);
}
static float Sum(FVector2f P)
{
	float S = 0.f, A = 0.5f;
	for (int32 I = 0; I < 5; ++I) { S += One(P) * A; P = FVector2f(P.X * 0.7986f - P.Y * 0.6018f, P.X * 0.6018f + P.Y * 0.7986f) * 2.13f + FVector2f(17.3f, 17.3f); A *= 0.52f; }
	return S;
}
static float At(FVector2f P)
{
	const FVector2f Bend(Sum(P * 0.7f + FVector2f(3.1f, 3.1f)), Sum(P * 0.7f + FVector2f(41.7f, 41.7f)));
	return FMath::Clamp(Sum(P + Bend * 1.6f) * 0.95f + 0.5f, 0.f, 1.f);
}
}  // namespace StormPatch

// At their fullest they cover most of a level yard (the owner likes it so).
float UAshStormComponent::Spread() const { return CVarAshPuddles.GetValueOnGameThread() - 0.25f * (1.f - Full); }

float UAshStormComponent::PuddleAt(const FVector& Here, float Level) const
{
	if (Wet <= 0.01f || Level < 0.75f || HollowsNow.Num() != kSide * kSide || IsUnderRoof(Here)) return 0.f;
	const FVector2f P{FVector2D(Here)};
	// Between the squares as the card reads them: a smooth curve over four by four.
	const FVector2f Tex = P / kCell - FVector2f(0.5f, 0.5f), I(FMath::FloorToFloat(Tex.X), FMath::FloorToFloat(Tex.Y)), F = Tex - I;
	const auto Weights = [](float T, float (&W)[4])
	{
		W[0] = (1 - T) * (1 - T) * (1 - T) / 6; W[1] = (4 - 6 * T * T + 3 * T * T * T) / 6;
		W[2] = (1 + 3 * T + 3 * T * T - 3 * T * T * T) / 6; W[3] = T * T * T / 6;
	};
	float Wx[4], Wy[4], Low = 0.f;
	Weights(F.X, Wx);
	Weights(F.Y, Wy);
	for (int32 Y = 0; Y < 4; ++Y)
		for (int32 X = 0; X < 4; ++X)
			Low += Wx[X] * Wy[Y] * HollowsNow[(((int32(I.Y) + Y - 1) % kSide + kSide) % kSide) * kSide + ((int32(I.X) + X - 1) % kSide + kSide) % kSide];
	const float Small = StormPatch::Sum(P / 120.f + FVector2f(5.3f, 5.3f)) * 0.13f + StormPatch::Sum(P / 30.f) * 0.025f;
	const float Water = (StormPatch::At(P / 1150.f + FVector2f(9.7f, 9.7f)) - 0.5f) * 0.9f + (StormPatch::At(P / 390.f + FVector2f(3.3f, 3.3f)) - 0.5f) * 0.75f + Small
		+ (Low < 0.f ? Low * 0.9f : FMath::Min(Low, 0.6f) * 0.35f) + 0.17f + Spread() + (Wet - 1.f) * 0.4f;
	return FMath::Clamp(Water / 0.2f, 0.f, 1.f);
}

const UAshStormComponent* UAshStormComponent::Of(const UWorld* World)
{
	for (TActorIterator<AAshSky> It(World); It; ++It) return It->GetStorm();
	return nullptr;
}

int32 UAshStormComponent::Unknown() const { return Order.Num() - Cursor; }

bool UAshStormComponent::IsUnderRoof(const FVector& At) const
{
	if (!Heights.Num()) return false;
	const FIntPoint C(FMath::FloorToInt(At.X / kCell), FMath::FloorToInt(At.Y / kCell));
	const int32 S = ((C.Y % kSide + kSide) % kSide) * kSide + (C.X % kSide + kSide) % kSide;
	return Known[S] == C && Shelter.IsValidIndex(S) && Shelter[S] > At.Z + 60.f;
}

FVector2D UAshStormComponent::Wind(const UWorld* World, const FVector& At, float& OutForce)
{
	OutForce = 0.f;
	const AAshSky* Sky = nullptr;
	for (TActorIterator<AAshSky> It(World); It; ++It) { Sky = *It; break; }
	if (!Sky) return FVector2D(1.0, 0.0);
	const FAshAir Air = Sky->Air();
	const float Dust = FMath::Max(Air.Ash, Air.Blight);
	OutForce = FMath::Max(Dust, Air.Storm * Air.Snow);
	if (Dust > 0.f && !FAshCellBuilder::IsExteriorUrl(World)) return FVector2D(0.707, 0.707);  // Mournhold lies to the south-east of it
	if (Dust > 0.f) return (FVector2D(At) - kRedMountain).GetSafeNormal();
	return FVector2D(0.92, 0.39);
}

void UAshStormComponent::Fall(int32 I, const FVector& Eye, const FVector& Speed, const FVector& Box, float Amount, float DeltaTime)
{
	UStaticMeshComponent* C = Meshes[I];
	const bool bShown = Amount > 0.002f;
	if (C->IsVisible() != bShown) C->SetVisibility(bShown);
	if (!bShown) return;
	// Where it has all gone, as a share of the box, so that the numbers stay small far from the middle of the world.
	Slid[I] += Speed * DeltaTime;
	for (int32 A = 0; A < 3; ++A) Slid[I][A] = FMath::Fmod(Slid[I][A], Box[A]);
	const auto Share = [](double V) { return float(V - FMath::FloorToDouble(V)); };
	C->SetWorldLocation(Eye);
	UMaterialInstanceDynamic* L = Looks[I];
	L->SetVectorParameterValue(TEXT("Slide"), FLinearColor(Share((Slid[I].X - Eye.X) / Box.X), Share((Slid[I].Y - Eye.Y) / Box.Y), Share((Slid[I].Z - Eye.Z) / Box.Z)));
	L->SetVectorParameterValue(TEXT("Box"), FLinearColor(Box));
	L->SetVectorParameterValue(TEXT("Along"), FLinearColor(Speed.IsNearlyZero() ? FVector::UpVector : Speed.GetSafeNormal()));
	L->SetScalarParameterValue(TEXT("Amount"), Amount);
}

void UAshStormComponent::Show(const FAshAir& Air, float DeltaTime)
{
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC || !PC->PlayerCameraManager || !Build()) return;
	const FVector Eye = PC->PlayerCameraManager->GetCameraLocation();
	const AAshPlayerCharacter* Me = Cast<AAshPlayerCharacter>(PC->GetPawn());
	const bool bUnder = Me && Me->IsCameraUnder();
	const float Dust = FMath::Max(Air.Ash, Air.Blight);

	// The ground: wet within the minute, dry in four; ash and snow take longer to lie and to go.
	const auto Settle = [&](float& Now, float To, float Up, float Down)
	{
		Now = Air.bAtOnce ? To : FMath::FInterpConstantTo(Now, To, DeltaTime, 1.f / (To > Now ? Up : Down));
	};
	// The puddles grow for some ten minutes of rain and dry in as many. Whoever comes out of a house finds them as long as the rain has had to fill
	// them: they were at their fullest at once, and a yard in Balmora was all water (the owner, 1 January 2027).
	UAshClockSubsystem* Clock = GetWorld()->GetGameInstance() ? GetWorld()->GetGameInstance()->GetSubsystem<UAshClockSubsystem>() : nullptr;
	const float WantWet = FMath::Min(1.f, Air.Rain * 1.6f);
	constexpr float kFills = 600.f, kDries = 600.f;
	if (!bCame && Clock && Clock->RainAt >= 0.f && Clock->RainAt <= Clock->GetElapsedHours())
	{
		const float Gone = (Clock->GetElapsedHours() - Clock->RainAt) * 3600.f / FMath::Max(1.f, Clock->TimeScale);  // seconds of play; sleep and journeys count
		Full = FMath::FInterpConstantTo(Clock->RainFull, WantWet, Gone, 1.f / (WantWet > Clock->RainFull ? kFills : kDries));
		Wet = WantWet > 0.f ? WantWet : FMath::FInterpConstantTo(Clock->RainWet, 0.f, Gone, 1.f / 240.f);
	}
	else
	{
		Settle(Wet, WantWet, 45.f, 240.f);
		if (Air.bAtOnce) Full = WantWet * 0.5f;  // it has rained for a while, nobody knows how long
		else Settle(Full, WantWet, kFills, kDries);
	}
	bCame = true;
	if (Clock) { Clock->RainWet = Wet; Clock->RainFull = Full; Clock->RainAt = Clock->GetElapsedHours(); }
	Settle(White, FMath::Min(1.f, Air.Snow * 1.2f), 200.f, 300.f);
	Settle(Dusty, FMath::Min(1.f, Dust * 1.2f), 120.f, 200.f);

	const bool bAnything = Air.Rain + Dust + Air.Snow + Air.Mist + Wet + White + Dusty + BoltFor > 0.002f;
	if (!bAnything)
	{
		for (UStaticMeshComponent* C : Meshes) if (C->IsVisible()) C->SetVisibility(false);
		for (UStaticMeshComponent* C : Clouds) if (C->IsVisible()) C->SetVisibility(false);
		for (UDecalComponent* D : Layers) if (D->IsVisible()) D->SetVisibility(false);
		return;
	}
	LookDown(Eye);
	FindHollows(DeltaTime);
	const FLinearColor Mid(float((Middle.X + 0.5) * kCell), float((Middle.Y + 0.5) * kCell), 0.f);
	const float Bright = FMath::Lerp(0.10f, 1.f, Air.Light);
	for (UMaterialInstanceDynamic* L : Looks)
	{
		L->SetVectorParameterValue(TEXT("Eye"), FLinearColor(Eye));
		L->SetVectorParameterValue(TEXT("Mid"), Mid);
		L->SetScalarParameterValue(TEXT("Bright"), Bright);
	}
	float Force = 0.f;
	const FVector2D Way = Wind(GetWorld(), Eye, Force);
	const FVector Gale(Way.X, Way.Y, 0.0);
	const double T = GetWorld()->GetTimeSeconds();
	const float Gust = 1.f + 0.25f * FMath::Sin(T * 0.5) + 0.15f * FMath::Sin(T * 1.3 + 2.0);
	const float Seen = bUnder ? 0.f : 1.f;

	Fall(Near, Eye, Gale * 170.0 * Gust + FVector(0, 0, -1150.0), FVector(2200, 2200, 1500), Air.Rain * Seen, DeltaTime);
	Fall(Far, Eye, Gale * 170.0 * Gust + FVector(0, 0, -1150.0), FVector(8000, 8000, 3600), Air.Rain * Seen, DeltaTime);
	Fall(Splash, Eye, FVector::ZeroVector, FVector(2400, 2400, 1000), Air.Rain * Seen, DeltaTime);
	Fall(Ash, Eye, Gale * 780.0 * Gust + FVector(0, 0, -70.0), FVector(2600, 2600, 1500), Dust * Seen, DeltaTime);
	const float Flakes = FMath::Lerp(0.6f, 1.f, Air.Storm);
	Fall(Snow, Eye, Gale * FMath::Lerp(70.0, 950.0, double(Air.Storm)) * Gust + FVector(0, 0, FMath::Lerp(-95.0, -190.0, double(Air.Storm))), FVector(2600, 2600, 1500), Air.Snow * Flakes * Seen, DeltaTime);
	Looks[Snow]->SetScalarParameterValue(TEXT("Swirl"), FMath::Lerp(28.f, 12.f, Air.Storm));
	Looks[Snow]->SetScalarParameterValue(TEXT("Stretch"), Air.Storm);
	Looks[Ash]->SetScalarParameterValue(TEXT("Stretch"), 0.25f);
	Looks[Ash]->SetScalarParameterValue(TEXT("Swirl"), 14.f);
	Looks[Ash]->SetVectorParameterValue(TEXT("Colour"), FMath::Lerp(FLinearColor(0.045f, 0.035f, 0.03f), FLinearColor(0.085f, 0.028f, 0.02f), Dust > 0.f ? Air.Blight / Dust : 0.f));

	// The stroke stands for a fifth of a second and flickers.
	BoltFor = FMath::Max(0.f, BoltFor - DeltaTime);
	const bool bBolt = BoltFor > 0.4f || (BoltFor > 0.f && FMath::Fmod(BoltFor * 14.f, 1.f) > 0.3f);
	Meshes[Bolt]->SetVisibility(bBolt);
	if (bBolt)
	{
		Meshes[Bolt]->SetWorldLocation(Eye);
		Looks[Bolt]->SetVectorParameterValue(TEXT("Slide"), FLinearColor(BoltAt));
		Looks[Bolt]->SetScalarParameterValue(TEXT("Bright"), 40.f);
		Looks[Bolt]->SetScalarParameterValue(TEXT("Amount"), 1.f);
	}

	// Dust that drives past in clouds, or the whirl of a blizzard; and mist that lies on the water.
	const float Whirl = Air.Snow * Air.Storm;
	Blown += Gale * (Dust > 0.f ? 900.0 : 1100.0) * Gust * DeltaTime;
	Crept += FVector(14.0, 9.0, 0.0) * DeltaTime;
	for (FVector* V : {&Blown, &Crept}) for (int32 A = 0; A < 3; ++A) (*V)[A] = FMath::Fmod((*V)[A], 38400.0);
	const auto Cloud = [&](int32 I, float Density, const FLinearColor& Colour, const FVector& Moved, float Base, float Floor, float Thick)
	{
		UStaticMeshComponent* C = Clouds[I];
		const bool bShown = Density > 0.0001f && !bUnder;
		if (C->IsVisible() != bShown) C->SetVisibility(bShown);
		if (!bShown) return;
		C->SetWorldLocation(FVector(Eye.X, Eye.Y, I ? Floor + 900.0 : Eye.Z));
		UMaterialInstanceDynamic* L = CloudLooks[I];
		L->SetScalarParameterValue(TEXT("Density"), Density);
		L->SetVectorParameterValue(TEXT("Colour"), Colour);
		L->SetVectorParameterValue(TEXT("Moved"), FLinearColor(Moved));
		L->SetScalarParameterValue(TEXT("Base"), Base);
		L->SetScalarParameterValue(TEXT("Floor"), Floor);
		L->SetScalarParameterValue(TEXT("Thick"), Thick);
	};
	const FLinearColor DustColour = FMath::Lerp(FLinearColor(0.56f, 0.47f, 0.39f), FLinearColor(0.54f, 0.37f, 0.31f), Dust > 0.f ? Air.Blight / Dust : 0.f);
	Cloud(0, FMath::Max(Dust * 0.10f, Whirl * 0.09f), Dust > Whirl ? DustColour : FLinearColor(0.93f, 0.95f, 1.f), Blown, 0.03f, 0.f, 0.f);
	Cloud(1, Air.Mist * 0.11f, FLinearColor(0.9f, 0.93f, 0.95f), Crept, 0.1f, Me && Me->HasWater() ? Me->GetWaterLevel() : Cast<AAshSky>(GetOwner()) ? CastChecked<AAshSky>(GetOwner())->Streets : 0.f, 260.f);

	// What lies on the ground is not for bodies: puddles stood on a rat's back, alive and dead (the owner, 31 December).
	if ((DryIn -= DeltaTime) <= 0.f)
	{
		DryIn = 0.5f;
		const auto Dry = [](const AActor* A)
		{
			if (A) A->ForEachComponent<UMeshComponent>(true, [](UMeshComponent* M) { if (M->bReceivesDecals) M->SetReceivesDecals(false); });
		};
		for (const UAshCombatComponent* C : UAshCombatComponent::All(GetWorld())) Dry(C->GetOwner());
		if (const APlayerController* Who = GetWorld()->GetFirstPlayerController()) Dry(Who->GetPawn());
	}

	// What lies on the ground and the roofs.
	const FVector At(FMath::GridSnap(Eye.X, 500.0), FMath::GridSnap(Eye.Y, 500.0), Eye.Z);
	const float Lies = FMath::Max(White, Dusty);
	FLinearColor Cover(0.f, 0.f, 0.f);
	if (White > Dusty) Cover = FLinearColor(0.80f, 0.84f, 0.90f);
	else if (Dusty > 0.f) Cover = FMath::Lerp(FLinearColor(0.20f, 0.165f, 0.135f), FLinearColor(0.20f, 0.10f, 0.075f), Dust > 0.f ? Air.Blight / Dust : 0.f);
	for (int32 I = 0; I < Layers.Num(); ++I)
	{
		const bool bShown = I == 0 ? FMath::Max(Lies, Wet) > 0.01f : Wet > 0.01f;
		if (Layers[I]->IsVisible() != bShown) Layers[I]->SetVisibility(bShown);
		if (!bShown) continue;
		Layers[I]->SetWorldLocation(At);
		LayerLooks[I]->SetVectorParameterValue(TEXT("Mid"), Mid);
		LayerLooks[I]->SetVectorParameterValue(TEXT("Eye"), FLinearColor(Eye));
		LayerLooks[I]->SetScalarParameterValue(TEXT("Wet"), Wet);
		LayerLooks[I]->SetScalarParameterValue(TEXT("Sea"), Me && Me->HasWater() ? Me->GetWaterLevel() : -1.0e6f);
		LayerLooks[I]->SetScalarParameterValue(TEXT("More"), Spread());
		if (I == 2) LayerLooks[I]->SetScalarParameterValue(TEXT("Rain"), Air.Rain);
		LayerLooks[I]->SetScalarParameterValue(TEXT("Lies"), Lies);
		LayerLooks[I]->SetScalarParameterValue(TEXT("Most"), White > Dusty ? 0.94f : 0.62f);
		LayerLooks[I]->SetVectorParameterValue(TEXT("Colour"), Cover);
	}
}

float UAshStormComponent::Strike(float Hold)
{
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC || !Meshes.Num()) return 0.f;
	// Two times in three where one is looking.
	const float Looking = float(PC->GetControlRotation().Yaw);
	const float Yaw = FMath::FRand() < 0.67f ? Looking + FMath::FRandRange(-42.f, 42.f) : FMath::FRandRange(0.f, 360.f);
	const float Away = FMath::FRandRange(60000.f, 200000.f);
	BoltAt = FRotator(0.f, Yaw, 0.f).Vector() * Away + FVector(0, 0, 45000.f);
	UE_LOG(LogAshStorm, Display, TEXT("Lightning %.0f m away, %.0f degrees from where one looks"), Away * 0.01f, FMath::FindDeltaAngleDegrees(Looking, Yaw));
	BoltFor = Hold > 0.f ? Hold : 0.32f;
	Looks[Bolt]->SetScalarParameterValue(TEXT("Swirl"), FMath::FRandRange(0.f, 100.f));  // each its own way down
	return Away * 0.01f;
}

static FAutoConsoleCommandWithWorldAndArgs GAshToPuddleCmd(TEXT("Ash.ToPuddle"), TEXT("Ash.ToPuddle [dry]: to the nearest place where the rain stands deep; dry: to one where none does"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		const UAshStormComponent* S = UAshStormComponent::Of(W);
		APawn* P = W && W->GetFirstPlayerController() ? W->GetFirstPlayerController()->GetPawn() : nullptr;
		if (!S || !P) return;
		const bool bDry = Args.Num() > 0;
		const float Tall = P->GetDefaultHalfHeight();
		for (float Far = 0.f; Far < 2500.f; Far += 40.f)
			for (int32 Turn = 0; Turn < 24; ++Turn)
			{
				const FVector At = P->GetActorLocation() + FRotator(0.f, Turn * 15.f, 0.f).Vector() * Far;
				FHitResult Hit;
				if (!W->LineTraceSingleByChannel(Hit, At + FVector(0, 0, 150), At - FVector(0, 0, 500), ECC_Visibility, FCollisionQueryParams(NAME_None, false, P)) || Hit.bStartPenetrating) continue;
				const float Deep = S->PuddleAt(Hit.ImpactPoint, float(Hit.ImpactNormal.Z));
				if (Hit.ImpactNormal.Z < 0.9f || S->IsUnderRoof(Hit.ImpactPoint) || (bDry ? Deep > 0.f : Deep < 0.9f)) continue;
				P->SetActorLocation(Hit.ImpactPoint + FVector(0, 0, Tall + 5.f), false, nullptr, ETeleportType::TeleportPhysics);
				return;
			}
		UE_LOG(LogAshStorm, Display, TEXT("None within 25 m"));
	}));
