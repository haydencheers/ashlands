#include "AshWorld.h"

#include "AshAssets.h"
#include "AshCells.h"
#include "AshDoors.h"
#include "AshSky.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LevelStreamingDynamic.h"
#include "Engine/World.h"
#include "Engine/Level.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"
#include "Components/StaticMeshComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshWorld, Log, All);

namespace
{
constexpr float kCellUnits = 8192.f;  // ash::esm::kCellSize (spec/units.md)
TMap<FIntPoint, bool>& ExistsCache()
{
	static TMap<FIntPoint, bool> Cache;
	return Cache;
}
}

AAshWorldStreamer::AAshWorldStreamer()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

FString AAshWorldStreamer::CellPackage(FIntPoint Cell)
{
	return FString(CellRoot) / FString::Printf(TEXT("Cell_%d_%d"), Cell.X, Cell.Y).Replace(TEXT("-"), TEXT("m"));
}

bool AAshWorldStreamer::CellExists(FIntPoint Cell)
{
	if (FAshCellBuilder::Enabled()) return FAshCellBuilder::ExteriorExists(Cell.X, Cell.Y);
	if (const bool* B = ExistsCache().Find(Cell)) return *B;
	const bool B = FPackageName::DoesPackageExist(CellPackage(Cell));
	ExistsCache().Add(Cell, B);
	return B;
}

FString AAshWorldStreamer::WorldMapFor(FIntPoint Cell)
{
	if (FAshCellBuilder::Enabled()) return CellExists(Cell) ? FAshCellBuilder::ExteriorMap() : FString();
	return CellExists(Cell) && FPackageName::DoesPackageExist(WorldMap) ? FString(WorldMap) : FString();
}

FIntPoint AAshWorldStreamer::CellAt(const FVector& L) const
{
	// Inverse of the importer's Position(): (x, -y, z) x UnitScale.
	const double X = L.X / UnitScale, Y = -L.Y / UnitScale;
	return FIntPoint(FMath::FloorToInt(X / kCellUnits), FMath::FloorToInt(Y / kCellUnits));
}

FVector AAshWorldStreamer::PlayerLocation(bool& bOk) const
{
	bOk = false;
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
		if (APawn* P = PC->GetPawn()) { bOk = true; return P->GetActorLocation(); }
	return FVector::ZeroVector;
}

bool AAshWorldStreamer::IsCellVisible(FIntPoint Cell) const
{
	if (FAshCellBuilder::Enabled()) return Built.Contains(Cell);
	const TObjectPtr<ULevelStreamingDynamic>* L = Loaded.Find(Cell);
	return L && *L && (*L)->IsLevelVisible();
}

void AAshWorldStreamer::BeginPlay()
{
	Super::BeginPlay();
	ExistsCache().Reset();  // a re-import may have added cells
	// Load where the player will be: a pending door arrival, else the pawn, else the player start.
	FVector At;
	bool bHave = false;
	if (UGameInstance* GI = GetGameInstance())
		if (UAshTravelSubsystem* T = GI->GetSubsystem<UAshTravelSubsystem>()) bHave = T->GetPendingArrival(At);
	if (!bHave) At = PlayerLocation(bHave);
	if (!bHave)
		for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It) { At = It->GetActorLocation(); bHave = true; break; }
	LoadAround(At, true);
}

void AAshWorldStreamer::LoadAround(const FVector& Location, bool bBlock)
{
	UWorld* W = GetWorld();
	const FIntPoint C = CellAt(Location);
	// Unload far cells first.
	if (FAshCellBuilder::Enabled())
	{
		TArray<FIntPoint> Far;
		for (const auto& [Cell, Actors] : Built)
			if (FMath::Max(FMath::Abs(Cell.X - C.X), FMath::Abs(Cell.Y - C.Y)) > UnloadRadius) Far.Add(Cell);
		for (const FIntPoint& Cell : Far) UnloadCell(Cell);
		PendingBuild.Reset();
		const double T0 = FPlatformTime::Seconds();
		int32 Now = 0;
		for (int32 DY = -LoadRadius; DY <= LoadRadius; ++DY)
			for (int32 DX = -LoadRadius; DX <= LoadRadius; ++DX)
			{
				const FIntPoint Cell(C.X + DX, C.Y + DY);
				if (Built.Contains(Cell) || !CellExists(Cell)) continue;
				// The player's own cell and its neighbours are built at once when asked, so there is ground under the feet.
				if (bBlock && FMath::Max(FMath::Abs(DX), FMath::Abs(DY)) <= 1) { BuildCell(Cell); ++Now; }
				else PendingBuild.Add(Cell);
			}
		PendingBuild.Sort([C](const FIntPoint& A, const FIntPoint& B) { return (A - C).SizeSquared() < (B - C).SizeSquared(); });
		if (Now > 0)
			UE_LOG(LogAshWorld, Display, TEXT("Built around cell %d,%d: %d cells, %.2f s (%d to follow)"), C.X, C.Y, Now, FPlatformTime::Seconds() - T0, PendingBuild.Num());
		LastCell = C;
		if (Sky)
			if (const uint8* R = CellRegions.Find(C)) Sky->SetRegion(*R);
		return;
	}
	for (auto It = Loaded.CreateIterator(); It; ++It)
	{
		const FIntPoint D = It->Key - C;
		if (FMath::Max(FMath::Abs(D.X), FMath::Abs(D.Y)) > UnloadRadius)
		{
			if (It->Value) It->Value->SetIsRequestingUnloadAndRemoval(true);
			It.RemoveCurrent();
		}
	}
	int32 Requested = 0;
	for (int32 DY = -LoadRadius; DY <= LoadRadius; ++DY)
		for (int32 DX = -LoadRadius; DX <= LoadRadius; ++DX)
		{
			const FIntPoint Cell(C.X + DX, C.Y + DY);
			if (Loaded.Contains(Cell) || !CellExists(Cell)) continue;
			bool bOk = false;
			ULevelStreamingDynamic* L = ULevelStreamingDynamic::LoadLevelInstance(W, CellPackage(Cell), FVector::ZeroVector,
				FRotator::ZeroRotator, bOk, FString::Printf(TEXT("AshCell_%d_%d"), Cell.X, Cell.Y).Replace(TEXT("-"), TEXT("m")));
			if (!bOk || !L) { UE_LOG(LogAshWorld, Warning, TEXT("Could not stream %s"), *CellPackage(Cell)); continue; }
			// The player's own cell and its neighbours block when asked, so there is ground under the feet.
			L->bShouldBlockOnLoad = bBlock && FMath::Max(FMath::Abs(DX), FMath::Abs(DY)) <= 1;
			Loaded.Add(Cell, L);
			++Requested;
		}
	if (bBlock && Requested > 0)
	{
		const double T0 = FPlatformTime::Seconds();
		W->FlushLevelStreaming(EFlushLevelStreamingType::Full);
		UE_LOG(LogAshWorld, Display, TEXT("Loaded around cell %d,%d: %d requested, %.2f s"), C.X, C.Y, Requested, FPlatformTime::Seconds() - T0);
	}
	LastCell = C;
	// The region of the player's cell drives the weather.
	if (Sky)
		if (const uint8* R = CellRegions.Find(C)) Sky->SetRegion(*R);
}

void AAshWorldStreamer::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	bool bOk = false;
	const FVector P = PlayerLocation(bOk);
	if (!bOk) return;
	// A door arrival is about to move the pawn from the player start: do not stream around the start meanwhile.
	if (UGameInstance* GI = GetGameInstance())
		if (UAshTravelSubsystem* T = GI->GetSubsystem<UAshTravelSubsystem>())
		{
			FVector Pending;
			if (T->GetPendingArrival(Pending)) return;
		}
	const FIntPoint C = CellAt(P);
	if (C != LastCell)
	{
		// Walking into a cell that is not visible yet (a teleport, or outrunning the stream): wait for it.
		const bool bBlock = CellExists(C) && !IsCellVisible(C);
		LoadAround(P, bBlock);
	}
	// Runtime cells: one more cell a tick, nearest first.
	if (!PendingBuild.IsEmpty())
	{
		const FIntPoint Next = PendingBuild[0];
		PendingBuild.RemoveAt(0);
		if (!Built.Contains(Next)) BuildCell(Next);
	}
	UpdateDistantClip(C);
	UpdateDistantStatics();
	BeginPlayOfLoadedCells();
	// The sea is one plane that follows the player, snapped to its texture repeat (1024 units) so it does not swim.
	if (Water)
	{
		const double Step = 1024.0 * UnitScale;
		Water->SetActorLocation(FVector(FMath::RoundToDouble(P.X / Step) * Step, FMath::RoundToDouble(P.Y / Step) * Step, Water->GetActorLocation().Z));
	}
}

// The distant land is cut away over the largest square around the player's cell whose cells are all visible (or not
// imported), so a cell still loading shows distant land rather than a hole.
void AAshWorldStreamer::UpdateDistantClip(FIntPoint Centre)
{
	if (DistantLand.Num() == 0) return;
	if (!DistantMaterial)
	{
		UStaticMeshComponent* First = DistantLand[0] ? DistantLand[0]->FindComponentByClass<UStaticMeshComponent>() : nullptr;
		if (!First || !First->GetMaterial(0)) return;
		DistantMaterial = UMaterialInstanceDynamic::Create(First->GetMaterial(0), this);
		for (AActor* A : DistantLand)
			if (UStaticMeshComponent* C = A ? A->FindComponentByClass<UStaticMeshComponent>() : nullptr) C->SetMaterial(0, DistantMaterial);
	}
	int32 R = -1;
	for (int32 Ring = 0; Ring <= LoadRadius; ++Ring)
	{
		bool bAll = true;
		for (int32 DY = -Ring; DY <= Ring && bAll; ++DY)
			for (int32 DX = -Ring; DX <= Ring && bAll; ++DX)
			{
				if (FMath::Max(FMath::Abs(DX), FMath::Abs(DY)) != Ring) continue;
				const FIntPoint Cell(Centre.X + DX, Centre.Y + DY);
				if (CellExists(Cell) && !IsCellVisible(Cell)) bAll = false;
			}
		if (!bAll) break;
		R = Ring;
	}
	if (R == ClipRadius && Centre == ClipCentre) return;
	ClipRadius = R;
	ClipCentre = Centre;
	const double CellCm = kCellUnits * UnitScale;
	// Cell (x, y) spans x .. x+1 east and y .. y+1 north in original units; Unreal Y is the negated north.
	const FVector2D Mid((Centre.X + 0.5) * CellCm, -(Centre.Y + 0.5) * CellCm);
	const double Half = R < 0 ? 0.0 : (R + 0.5) * CellCm;
	DistantMaterial->SetVectorParameterValue(TEXT("ClipCenter"), FLinearColor(float(Mid.X), float(Mid.Y), 0.f));
	DistantMaterial->SetVectorParameterValue(TEXT("ClipHalf"), FLinearColor(float(Half), float(Half), 0.f));
}

void AAshWorldStreamer::SetCellInstancesHidden(const FAshCellInstances& C, bool bHide)
{
	for (int32 I = 0; I < C.Instances.Num(); ++I)
		if (UHierarchicalInstancedStaticMeshComponent* Comp = DistantComponents.IsValidIndex(C.Components[I]) ? DistantComponents[C.Components[I]].Get() : nullptr)
		{
			FTransform T = C.Transforms[I];
			if (bHide) T.SetScale3D(FVector::ZeroVector);
			Comp->UpdateInstanceTransform(C.Instances[I], T, /*bWorldSpace*/ true, /*bMarkRenderStateDirty*/ false, /*bTeleport*/ true);
		}
}

// Hide the distant statics of cells whose real level is visible; show them again when the cell is unloaded.
void AAshWorldStreamer::UpdateDistantStatics()
{
	if (DistantComponents.Num() == 0) return;
	bool bChanged = false;
	for (const FIntPoint& Cell : LoadedCells())
		if (!HiddenDistantCells.Contains(Cell) && IsCellVisible(Cell))
		{
			if (const FAshCellInstances* C = DistantCells.Find(Cell)) { SetCellInstancesHidden(*C, true); bChanged = true; }
			HiddenDistantCells.Add(Cell);
		}
	for (auto It = HiddenDistantCells.CreateIterator(); It; ++It)
		if (!IsCellVisible(*It))
		{
			if (const FAshCellInstances* C = DistantCells.Find(*It)) { SetCellInstancesHidden(*C, false); bChanged = true; }
			It.RemoveCurrent();
		}
	if (bChanged)
		for (UHierarchicalInstancedStaticMeshComponent* Comp : DistantComponents)
			if (Comp) Comp->MarkRenderStateDirty();
}

void AAshWorldStreamer::BeginPlayOfLoadedCells()
{
	if (!GetWorld()->HasBegunPlay()) return;
	if (FAshCellBuilder::Enabled())
	{
		// Cells built during the world's own BeginPlay: their actors were spawned before play began.
		for (auto& [Cell, Actors] : Built)
		{
			if (BegunCells.Contains(Cell)) continue;
			BegunCells.Add(Cell);
			for (const TWeakObjectPtr<AActor>& A : Actors)
				if (A.IsValid() && A->IsActorInitialized() && !A->HasActorBegunPlay()) A->DispatchBeginPlay();
		}
		for (auto It = BegunCells.CreateIterator(); It; ++It)
			if (!Built.Contains(*It)) It.RemoveCurrent();
		return;
	}
	for (const auto& [Cell, L] : Loaded)
	{
		if (BegunCells.Contains(Cell) || !L || !L->IsLevelVisible()) continue;
		BegunCells.Add(Cell);
		if (ULevel* Level = L->GetLoadedLevel())
			for (AActor* A : Level->Actors)
				if (A && A->IsActorInitialized() && !A->HasActorBegunPlay()) A->DispatchBeginPlay();
	}
	for (auto It = BegunCells.CreateIterator(); It; ++It)
		if (!Loaded.Contains(*It)) It.RemoveCurrent();
}

void AAshWorldStreamer::LogCells() const
{
	TArray<FString> Names;
	for (const FIntPoint& Cell : LoadedCells())
		Names.Add(FString::Printf(TEXT("%d,%d%s"), Cell.X, Cell.Y, IsCellVisible(Cell) ? TEXT("") : TEXT("(loading)")));
	UE_LOG(LogAshWorld, Display, TEXT("Player cell %d,%d; %d cells: %s"), LastCell.X, LastCell.Y, Names.Num(), *FString::Join(Names, TEXT(" ")));
}

static FAutoConsoleCommand GAshCellsCommand(
	TEXT("Ash.Cells"), TEXT("Ash.Cells: list the streamed exterior cells"),
	FConsoleCommandDelegate::CreateLambda([]() {
		for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
			if (UWorld* W = Ctx.World(); W && W->IsGameWorld())
				for (TActorIterator<AAshWorldStreamer> It(W); It; ++It) It->LogCells();
	}));

TArray<FIntPoint> AAshWorldStreamer::LoadedCells() const
{
	TArray<FIntPoint> Out;
	if (FAshCellBuilder::Enabled()) Built.GetKeys(Out);
	else Loaded.GetKeys(Out);
	return Out;
}

void AAshWorldStreamer::BuildCell(FIntPoint Cell)
{
	TArray<TWeakObjectPtr<AActor>>& Actors = Built.Add(Cell);
	FAshCellBuilder::BuildExterior(GetWorld(), Cell.X, Cell.Y, Actors);
}

void AAshWorldStreamer::UnloadCell(FIntPoint Cell)
{
	if (TArray<TWeakObjectPtr<AActor>>* Actors = Built.Find(Cell))
		for (const TWeakObjectPtr<AActor>& A : *Actors)
			if (A.IsValid()) A->Destroy();
	Built.Remove(Cell);
	if (UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(this)) Assets->ForgetTerrainCell(Cell.X, Cell.Y);
	BegunCells.Remove(Cell);
}

// The cells the game has built, and the time spent (runtime cells only).
static FAutoConsoleCommandWithWorld GAshCellStatsCmd(TEXT("Ash.CellStats"), TEXT("Log what the cell builder has built so far"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld*) {
		const FAshCellBuilder::FStats& S = FAshCellBuilder::GetStats();
		UE_LOG(LogAshWorld, Display, TEXT("Cells built: %d (%d statics, %d lights, %d doors, %d actors, %d skipped), %.2f s"), S.Cells, S.Statics, S.Lights,
			S.Doors, S.Actors, S.Skipped, S.Seconds);
	}));
