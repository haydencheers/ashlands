#include "AshMapLocal.h"
#include "AshCombatComponent.h"
#include "AshDoors.h"
#include "AshReference.h"
#include "AshUnits.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "TextureResource.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Misc/App.h"
#include "UObject/UObjectIterator.h"

namespace
{
constexpr float kPlanSight = 1536.f;  // how far a room is taken in at a look (I)
constexpr float kPlanCut = 205.f;     // above a storey's floor: what is higher is cut away, so rooms read as a plan (I)
constexpr int32 kPlanRays = 96;

FIntVector PlanTile(FIntPoint Square, int32 Storey) { return {Square.X >> 4, Square.Y >> 4, Storey}; }
}  // namespace

void FAshPlan::Add(FIntPoint Square, int32 Storey) { Tiles.FindOrAdd(PlanTile(Square, Storey)).Add(Square.X & 15, Square.Y & 15); }

bool FAshPlan::Has(FIntPoint Square, int32 Storey) const
{
	const FAshPlanTile* T = Tiles.Find(PlanTile(Square, Storey));
	return T && T->Has(Square.X & 15, Square.Y & 15);
}

bool FAshPlan::Nearest(FIntPoint Square, int32 To, int32& Storey) const
{
	bool bAny = false;
	for (const auto& [Key, T] : Tiles)
		if (Key.X == Square.X >> 4 && Key.Y == Square.Y >> 4 && T.Has(Square.X & 15, Square.Y & 15) && (!bAny || FMath::Abs(Key.Z - To) < FMath::Abs(Storey - To)))
		{
			Storey = Key.Z;
			bAny = true;
		}
	return bAny;
}

int32 FAshPlan::Next(int32 From, int32 Way) const
{
	int32 Best = From;
	for (const auto& [Key, T] : Tiles)
		if (const int32 Off = (Key.Z - From) * Way; Off >= 2 && (Best == From || Off < (Best - From) * Way)) Best = Key.Z;
	return Best;
}

void AshPlan::Look(const APawn* Pawn, FAshPlan& Plan)
{
	const float Unit = AshConvert::DefaultUnitScale;
	const FVector L = Pawn->GetActorLocation();
	const float Half = Pawn->GetDefaultHalfHeight();
	const int32 Storey = FAshPlan::StoreyOf((L.Z - Half) / Unit);
	const FVector Eye = L + FVector(0, 0, Half * 0.7f);
	const FIntPoint Here = FAshPlan::SquareOf({L.X / Unit, -L.Y / Unit});
	for (int32 Y = -1; Y <= 1; ++Y)
		for (int32 X = -1; X <= 1; ++X) Plan.Add(Here + FIntPoint(X, Y), Storey);
	FCollisionQueryParams Q(SCENE_QUERY_STAT(AshPlanLook), false, Pawn);
	for (TObjectIterator<UAshCombatComponent> It; It; ++It)  // people do not hide a room
		if (It->GetOwner() && It->GetWorld() == Pawn->GetWorld()) Q.AddIgnoredActor(It->GetOwner());
	for (int32 I = 0; I < kPlanRays; ++I)
	{
		const float A = I * 2.f * PI / kPlanRays;
		const FVector Dir(FMath::Cos(A), FMath::Sin(A), 0.f);
		FHitResult Hit;
		float Far = kPlanSight;
		// A little into the wall, so that it is drawn too.
		if (Pawn->GetWorld()->LineTraceSingleByChannel(Hit, Eye, Eye + Dir * kPlanSight * Unit, ECC_Visibility, Q)) Far = FMath::Min(Far, Hit.Distance / Unit + 24.f);
		for (float D = 0.f; D < Far + 40.f; D += 40.f)
		{
			const FVector P = Eye / Unit + Dir * FMath::Min(D, Far);
			Plan.Add(FAshPlan::SquareOf({P.X, -P.Y}), Storey);
		}
	}
}

double AshPlan::Reach(const FAshPlan& Plan, const FVector2D& From)
{
	double Far = 0.0;
	for (const auto& [Key, T] : Plan.Tiles)
		for (int32 Y = 0; Y < FAshPlan::kAcross; ++Y)
			for (int32 X = 0; X < FAshPlan::kAcross; ++X)
				if (T.Has(X, Y))
				{
					const FVector2D D = (FVector2D(Key.X * FAshPlan::kAcross + X + 0.5, Key.Y * FAshPlan::kAcross + Y + 0.5) * FAshPlan::kSquare - From).GetAbs();
					Far = FMath::Max3(Far, D.X, D.Y);
				}
	return Far;
}

TArray<FAshPlanDoor> AshPlan::Doors(const UWorld* W)
{
	TArray<FAshPlanDoor> Out;
	for (TObjectIterator<UAshDoorComponent> It; It; ++It)
	{
		const AActor* A = It->GetOwner();
		if (!A || It->GetWorld() != W || It->bSwing || It->DestCellName.IsEmpty()) continue;
		if (const UAshReferenceComponent* R = A->FindComponentByClass<UAshReferenceComponent>(); R && R->IsDisabled()) continue;
		FVector Mid, Extent;
		A->GetActorBounds(false, Mid, Extent);
		if (Extent.IsNearlyZero()) Mid = A->GetActorLocation();
		Out.Add({FVector(Mid.X, -Mid.Y, Mid.Z - Extent.Z) / AshConvert::DefaultUnitScale, It->DestCellName});
	}
	Out.Sort([](const FAshPlanDoor& A, const FAshPlanDoor& B) { return A.To != B.To ? A.To < B.To : A.At.X < B.At.X; });
	return Out;
}

bool AshPlan::DoorSeen(const FAshPlan& Plan, const FVector& At)
{
	const FIntPoint Mid = FAshPlan::SquareOf(FVector2D(At));
	for (int32 Y = -1; Y <= 1; ++Y)
		for (int32 X = -1; X <= 1; ++X)
			if (int32 Storey = 0; Plan.Nearest(Mid + FIntPoint(X, Y), FAshPlan::StoreyOf(At.Z), Storey) && FMath::Abs(Storey - FAshPlan::StoreyOf(At.Z)) <= 1) return true;
	return false;
}

FAshPlanPictures::FAshPlanPictures() = default;
FAshPlanPictures::~FAshPlanPictures() = default;

const FSlateBrush* FAshPlanPictures::Find(const FIntVector& Tile) const
{
	const FPicture* P = Taken.Find(Tile);
	return P ? P->Brush.Get() : nullptr;
}

void FAshPlanPictures::Tick(UWorld* W, const APawn* Pawn, const TArray<FIntVector>& Wanted, bool bOutside)
{
	if (!FApp::CanEverRender()) return;
	TArray<FIntVector> Missing;
	for (int32 I = 0; I < FMath::Min(Wanted.Num(), kMost); ++I)
		if (FPicture* P = Taken.Find(Wanted[I])) P->Used = GFrameCounter; else Missing.Add(Wanted[I]);
	if (Missing.IsEmpty()) return;
	if (!Target.IsValid())
	{
		Target.Reset(NewObject<UTextureRenderTarget2D>());
		Target->RenderTargetFormat = RTF_RGBA8;
		Target->InitAutoFormat(kSide, kSide);
	}
	const float Unit = AshConvert::DefaultUnitScale;
	ASceneCapture2D* Camera = W->SpawnActor<ASceneCapture2D>(ASceneCapture2D::StaticClass(), FTransform::Identity);
	if (!Camera) return;
	USceneCaptureComponent2D* C = Camera->GetCaptureComponent2D();
	C->ProjectionType = ECameraProjectionMode::Orthographic;
	C->OrthoWidth = FAshPlan::kTile * Unit;
	C->TextureTarget = Target.Get();
	C->CaptureSource = ESceneCaptureSource::SCS_BaseColor;  // plain colours, however dark the place
	C->bCaptureEveryFrame = false;
	C->bCaptureOnMovement = false;
	C->HiddenActors.Add(const_cast<APawn*>(Pawn));
	for (TObjectIterator<UAshCombatComponent> It; It; ++It)  // people come and go
		if (It->GetOwner() && It->GetWorld() == W) C->HiddenActors.Add(It->GetOwner());
	for (int32 I = 0; I < FMath::Min(Missing.Num(), 2); ++I)
	{
		const FIntVector& Tile = Missing[I];
		while (Taken.Num() >= kMost)
		{
			FIntVector Oldest = FIntVector::ZeroValue;
			uint64 Least = MAX_uint64;
			for (const auto& [Key, P] : Taken) if (P.Used < Least) { Least = P.Used; Oldest = Key; }
			Taken.Remove(Oldest);
		}
		FPicture& P = Taken.Add(Tile);
		P.Used = GFrameCounter;

		// Straight down, north up. Outdoors from above the roofs.
		const float Z = bOutside ? float(Pawn->GetActorLocation().Z) + 12000.f : (Tile.Z * FAshPlan::kStorey + kPlanCut) * Unit;
		Camera->SetActorLocationAndRotation(FVector((Tile.X + 0.5f) * FAshPlan::kTile * Unit, -(Tile.Y + 0.5f) * FAshPlan::kTile * Unit, Z), FRotator(-90.f, -90.f, 0.f));
		C->CaptureScene();
		// Lighter than the walls really are, or a cave would be a black page.
		constexpr float kGain = 2.f;
		TArray<FColor> Dots;
		UTexture2D* T = UTexture2D::CreateTransient(kSide, kSide, PF_B8G8R8A8);
		FTextureRenderTargetResource* From = Target->GameThread_GetRenderTargetResource();
		if (!T || !From || !From->ReadPixels(Dots) || Dots.Num() != kSide * kSide) continue;
		uint8 Lighter[256];
		for (int32 V = 0; V < 256; ++V) Lighter[V] = FLinearColor(FMath::Min(1.f, V / 255.f * kGain), 0.f, 0.f).ToFColor(true).R;
		for (FColor& D : Dots) D = FColor(Lighter[D.R], Lighter[D.G], Lighter[D.B]);
		FMemory::Memcpy(T->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE), Dots.GetData(), Dots.Num() * sizeof(FColor));
		T->GetPlatformData()->Mips[0].BulkData.Unlock();
		T->UpdateResource();
		P.Texture.Reset(T);
		P.Brush = MakeShared<FSlateBrush>();
		P.Brush->SetResourceObject(T);
		P.Brush->ImageSize = FVector2D(kSide, kSide);
	}
	Camera->Destroy();
}
