#include "AshWorld.h"
#include "AshLoadingScreen.h"
#include "AshOptions.h"
#include "AshStray.h"

#include "AshAssets.h"
#include "AshCells.h"
#include "AshDoors.h"
#include "AshLoadingSign.h"
#include "AshMessages.h"
#include "AshScripts.h"
#include "ash/esm/WorldDatabase.h"
#include "AshReference.h"
#include "AshSky.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Engine/Level.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PawnMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/IConsoleManager.h"
#include "Components/StaticMeshComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshWorld, Log, All);

namespace
{
constexpr double kCatchUp = 0.025;    // seconds of a frame for land that is needed now
constexpr float kCellUnits = 8192.f;  // ash::esm::kCellSize (spec/units.md)
// Says which part of a tick took long ("log LogAshWorld Verbose").
struct FAshLong
{
	const TCHAR* What;
	double From = FPlatformTime::Seconds();
	explicit FAshLong(const TCHAR* In) : What(In) {}
	~FAshLong() { if (const double Ms = (FPlatformTime::Seconds() - From) * 1000.0; Ms > 6.0) UE_LOG(LogAshWorld, Verbose, TEXT("%s took %.1f ms"), What, Ms); }
};
TAutoConsoleVariable<float> CVarBuildTime(TEXT("ash.BuildTime"), 2.5f, TEXT("Milliseconds a frame for building the cells ahead; 0 builds a whole cell at once"));
}

AAshWorldStreamer::AAshWorldStreamer()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

bool AAshWorldStreamer::CellExists(FIntPoint Cell)
{
	return FAshCellBuilder::ExteriorExists(Cell.X, Cell.Y);
}

FString AAshWorldStreamer::WorldMapFor(FIntPoint Cell)
{
	return CellExists(Cell) ? FAshCellBuilder::ExteriorMap() : FString();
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
	return Built.Contains(Cell) && !Unfinished.Contains(Cell);
}

bool AAshWorldStreamer::HasGround(FIntPoint Cell) const
{
	const FAshCellBuilder::FProgress* At = Unfinished.Find(Cell);
	return At ? At->bLand : Built.Contains(Cell);
}

void AAshWorldStreamer::BeginPlay()
{
	Super::BeginPlay();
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
	TArray<FIntPoint> Far;
	for (const auto& [Cell, Actors] : Built)
		if (FMath::Max(FMath::Abs(Cell.X - C.X), FMath::Abs(Cell.Y - C.Y)) > UnloadRadius) Far.Add(Cell);
	for (const FIntPoint& Cell : Far) UnloadCell(Cell);
	PendingBuild.Reset();
	const double T0 = FPlatformTime::Seconds();
	int32 Now = 0;
	UAshAssetSubsystem* Own = UAshAssetSubsystem::Get(this);
	const bool bPacks = bBlock && Own && Own->HasPacks();
	if (bBlock) SAshLoadingScreen::Begin(bPacks ? 10 : 9);
	for (int32 DY = -LoadRadius; DY <= LoadRadius; ++DY)
		for (int32 DX = -LoadRadius; DX <= LoadRadius; ++DX)
		{
			const FIntPoint Cell(C.X + DX, C.Y + DY);
			if (IsCellVisible(Cell)) continue;  // where the data has nothing there is still a sea floor (UAshAssetSubsystem::TerrainCell)
			// The player's own cell and its neighbours are built at once when asked, so there is ground under the feet.
			if (bBlock && FMath::Max(FMath::Abs(DX), FMath::Abs(DY)) <= 1) { BuildCell(Cell); ++Now; SAshLoadingScreen::NextPart(); }
			else PendingBuild.Add(Cell);
		}
	if (bPacks && Now > 0) { Own->FinishPackTextures(&Location, 10.0); SAshLoadingScreen::NextPart(); }  // an art pack's pictures are there when one looks
	PendingBuild.Sort([C](const FIntPoint& A, const FIntPoint& B) { return (A - C).SizeSquared() < (B - C).SizeSquared(); });
	if (CVarBuildTime.GetValueOnGameThread() > 0.f)
		if (UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(this))
			for (const FIntPoint& Cell : PendingBuild) Assets->LandAhead(Cell.X, Cell.Y);
	if (Now > 0)
		UE_LOG(LogAshWorld, Display, TEXT("Built around cell %d,%d: %d cells, %.2f s (%d to follow)"), C.X, C.Y, Now, FPlatformTime::Seconds() - T0, PendingBuild.Num());
	LastCell = C;
	LookAgainFar();
	ShowPlace(C);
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
	if (const int32 Wide = AshOptions::ViewDistance(); Wide != LoadRadius)
	{
		LoadRadius = UnloadRadius = Wide;  // no more than asked for at once; from then on one square of leeway
		LoadAround(P, false);
		UnloadRadius = Wide + 1;
	}
	if (C != LastCell)
	{
		// Walking into a cell that is not visible yet (a teleport, or outrunning the stream): wait for it.
		const bool bMissing = CellExists(C) && !IsCellVisible(C);
		FAshLong Long(TEXT("Leaving and asking for cells"));
		LoadAround(P, false);
		if (bMissing)
		{
			++Outruns;
			bCatchingUp = true;
			Hold(GetWorld()->GetFirstPlayerController()->GetPawn());
		}
	}
	if (bCatchingUp)
	{
		const bool bThere = CatchUp(C);
		UpdateDistantClip(C);
		if (!bThere) return;
		bCatchingUp = false;
		Hold(nullptr);
	}
	{ FAshLong Long(TEXT("Building")); BuildSome(); }
	UpdateDistantClip(C);
	{ FAshLong Long(TEXT("Far blocks")); FarStep(C); }
	{ FAshLong Long(TEXT("Distant things")); UpdateDistantStatics(); }
	BeginPlayOfLoadedCells();
	// The sea is one plane that follows the player, snapped to its texture repeat (1024 units) so it does not swim.
	// It jumps only now and then: every move smears a frame (the renderer reads it as motion).
	if (Water && FVector::Dist2D(Water->GetActorLocation(), P) > 16.0 * 1024.0 * UnitScale)
	{
		const double Step = 1024.0 * UnitScale;
		Water->SetActorLocation(FVector(FMath::RoundToDouble(P.X / Step) * Step, FMath::RoundToDouble(P.Y / Step) * Step, Water->GetActorLocation().Z));
	}
}

void AAshWorldStreamer::EndPlay(const EEndPlayReason::Type Reason)
{
	if (bCatchingUp) Hold(nullptr);
	Super::EndPlay(Reason);
}

// Holds the player where they are, or lets them go on (null).
void AAshWorldStreamer::Hold(APawn* Pawn)
{
	if (APawn* Was = HeldPawn.Get())
	{
		Was->SetActorTickEnabled(true);
		if (UPawnMovementComponent* M = Was->GetMovementComponent()) M->SetComponentTickEnabled(true);
	}
	HeldPawn = Pawn;
	if (!Pawn) { AshLoadingSign::Hide(); return; }
	Pawn->SetActorTickEnabled(false);
	if (UPawnMovementComponent* M = Pawn->GetMovementComponent()) M->SetComponentTickEnabled(false);
	const ash::esm::WorldDatabase* Db = FAshCellBuilder::Records();
	const ash::esm::MergedCell* Here = Db ? Db->findExterior(LastCell.X, LastCell.Y) : nullptr;
	const ash::esm::Region* Region = Here && Here->header.name.empty() ? Db->findRegion(Here->header.region) : nullptr;
	AshLoadingSign::Show(FString(UTF8_TO_TCHAR(Region ? Region->name.c_str() : Here ? Here->header.name.c_str() : "")));
	UE_LOG(LogAshWorld, Display, TEXT("Faster than the land: waiting for it at %d,%d"), LastCell.X, LastCell.Y);
}

// The cell underfoot and those around it, a good share of each frame, so that the sign can turn and the game answers.
bool AAshWorldStreamer::CatchUp(FIntPoint Around)
{
	const double Until = FPlatformTime::Seconds() + kCatchUp;
	const auto Near = [Around](FIntPoint Cell) { return FMath::Max(FMath::Abs(Cell.X - Around.X), FMath::Abs(Cell.Y - Around.Y)) <= 1; };
	while (PendingBuild.Num() && Near(PendingBuild[0]))
	{
		if (FPlatformTime::Seconds() >= Until) return false;
		const int32 Before = PendingBuild.Num();
		BuildSome(Until);
		// The land's shape is still being worked out on other threads: they need the time more than the picture does.
		if (PendingBuild.Num() == Before) FPlatformProcess::Sleep(0.001f);
	}
	UE_LOG(LogAshWorld, Display, TEXT("There is ground at %d,%d"), Around.X, Around.Y);
	return true;
}

// The distant land is cut away over the largest square around the player's cell whose cells all have their ground (or are not
// imported), so where there is none yet distant land is seen rather than a hole. The ground comes before all else: waiting for the
// last house and person left the rough land lying through the real one, for long with an art pack (1 January 2027).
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
				if (CellExists(Cell) && !HasGround(Cell)) bAll = false;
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

// The name of a place as one walks into it: the town's or landmark's, else the region's. Coming out of a door the loading screen has said it.
void AAshWorldStreamer::ShowPlace(FIntPoint Cell)
{
	const ash::esm::WorldDatabase* Db = FAshCellBuilder::Records();
	const ash::esm::MergedCell* Here = Db ? Db->findExterior(Cell.X, Cell.Y) : nullptr;
	if (!Here) return;
	const ash::esm::Region* Region = Here->header.name.empty() ? Db->findRegion(Here->header.region) : nullptr;
	const FString Name(UTF8_TO_TCHAR((Region ? Region->name : Here->header.name).c_str()));
	if (Name.IsEmpty() || Name == InPlace) return;
	const bool bWalkedIn = !InPlace.IsEmpty();
	InPlace = Name;
	const double Now = GetWorld()->GetTimeSeconds();
	const double* Told = PlaceTold.Find(Name);
	const bool bLately = Told && Now - *Told < 60.0;
	PlaceTold.Add(Name, Now);
	if (!bWalkedIn || bLately) return;
	ShownPlace = Name;
	if (UAshMessageSubsystem* M = UAshMessageSubsystem::Get(this)) M->Show(Name);
}

bool AAshWorldStreamer::GoneFar(const FAshCellInstances& C, int32 I) const
{
	if (C.Keys[I].IsEmpty()) return false;
	const UAshReferenceState* State = UAshReferenceState::Get(this);
	const bool* Off = State ? State->Disabled.Find(C.Keys[I]) : nullptr;
	return (Off ? *Off : C.Hides[I]) || (State && State->Deleted.Contains(C.Keys[I]));
}

int32 AAshWorldStreamer::FarThings(FIntPoint Cell) const
{
	int32 Out = 0;
	if (const FAshCellInstances* C = DistantCells.Find(Cell))
		for (int32 I = 0; I < C->Instances.Num(); ++I) Out += !GoneFar(*C, I);
	return Out;
}

void AAshWorldStreamer::LookAgainFar()
{
	bool bChanged = false;
	for (auto& [Cell, C] : DistantCells)
	{
		if (!C.bQuests || HiddenDistantCells.Contains(Cell)) continue;
		for (int32 I = 0; I < C.Instances.Num(); ++I)
			if (GoneFar(C, I) != C.Gone[I]) { SetCellInstancesHidden(C, false); bChanged = true; break; }
	}
	if (bChanged) TellFar();
}

void AAshWorldStreamer::TellFar()
{
	for (const int32 I : FarTouched)
		if (DistantComponents.IsValidIndex(I) && DistantComponents[I]) DistantComponents[I]->MarkRenderStateDirty();
	FarTouched.Reset();
}

void AAshWorldStreamer::SetCellInstancesHidden(FAshCellInstances& C, bool bHide)
{
	for (int32 I = 0; I < C.Instances.Num(); ++I)
		if (UHierarchicalInstancedStaticMeshComponent* Comp = DistantComponents.IsValidIndex(C.Components[I]) ? DistantComponents[C.Components[I]].Get() : nullptr)
		{
			FTransform T = C.Transforms[I];
			C.Gone[I] = GoneFar(C, I);
			if (bHide || C.Gone[I]) T.SetScale3D(FVector(0.001));  // too small to be drawn, but no step on the card divides by nothing
			Comp->UpdateInstanceTransform(C.Instances[I], T, /*bWorldSpace*/ true, /*bMarkRenderStateDirty*/ false, /*bTeleport*/ true);
			FarTouched.Add(C.Components[I]);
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
			if (FAshCellInstances* C = DistantCells.Find(Cell)) { SetCellInstancesHidden(*C, true); bChanged = true; }
			HiddenDistantCells.Add(Cell);
		}
	for (auto It = HiddenDistantCells.CreateIterator(); It; ++It)
		if (!IsCellVisible(*It))
		{
			if (FAshCellInstances* C = DistantCells.Find(*It)) { SetCellInstancesHidden(*C, false); bChanged = true; }
			It.RemoveCurrent();
		}
	if (bChanged) TellFar();
}

void AAshWorldStreamer::BeginPlayOfLoadedCells()
{
	if (!GetWorld()->HasBegunPlay()) return;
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
	Built.GetKeys(Out);
	return Out;
}

// Nearest first, for as long as a frame can spare; what is gone from the far side goes when there is nothing to build.
void AAshWorldStreamer::BuildSome(double Until)
{
	const float Spare = CVarBuildTime.GetValueOnGameThread();
	if (Spare <= 0.f) Until = DBL_MAX;
	else if (Until <= 0.0) Until = FPlatformTime::Seconds() + Spare / 1000.0;
	if (PendingBuild.IsEmpty())
	{
		while (!Leaving.IsEmpty() && FPlatformTime::Seconds() < Until)
			if (AActor* A = Leaving.Pop(EAllowShrinking::No).Get()) A->Destroy();
		return;
	}
	const FIntPoint Next = PendingBuild[0];
	if (!IsCellVisible(Next))
	{
		// Its actors may come and go while it is built (a script): the list is found again after.
		FAshCellBuilder::FProgress At = Unfinished.FindRef(Next);
		TArray<TWeakObjectPtr<AActor>> New;
		Built.FindOrAdd(Next);
		Unfinished.Add(Next, At);
		const bool bAll = FAshCellBuilder::ContinueExterior(GetWorld(), Next.X, Next.Y, At, Until, New);
		Built.FindOrAdd(Next).Append(New);
		if (!bAll) { Unfinished.Add(Next, At); return; }
		Unfinished.Remove(Next);
	}
	PendingBuild.RemoveAt(0);
}

void AAshWorldStreamer::FinishCell(FIntPoint Cell)
{
	if (FAshCellBuilder::FProgress* Had = Unfinished.Find(Cell))
	{
		FAshCellBuilder::FProgress At = *Had;
		Unfinished.Remove(Cell);
		TArray<TWeakObjectPtr<AActor>> New;
		FAshCellBuilder::ContinueExterior(GetWorld(), Cell.X, Cell.Y, At, DBL_MAX, New);
		Built.FindOrAdd(Cell).Append(New);
	}
}

void AAshWorldStreamer::BuildCell(FIntPoint Cell)
{
	if (Unfinished.Contains(Cell)) { FinishCell(Cell); return; }
	TArray<TWeakObjectPtr<AActor>>& Actors = Built.Add(Cell);
	FAshCellBuilder::BuildExterior(GetWorld(), Cell.X, Cell.Y, Actors);
}

// Something a script moves has come into another cell, as a ship under way: from now on it belongs there, here and in a save. It went with the
// cell it began in otherwise, once that was far enough behind.
void AAshWorldStreamer::Crossed(AActor* A, bool bKnown)
{
	UWorld* World = A ? A->GetWorld() : nullptr;
	UAshReferenceComponent* Ref = A ? A->FindComponentByClass<UAshReferenceComponent>() : nullptr;
	UAshReferenceState* State = Ref ? UAshReferenceState::Get(A) : nullptr;
	if (!State || !FAshCellBuilder::IsExteriorUrl(World)) return;
	const FVector At = FVector(A->GetActorLocation().X, -A->GetActorLocation().Y, A->GetActorLocation().Z) / AshConvert::DefaultUnitScale;
	const FString Label = FAshCellBuilder::CellLabel(World, At, true), Key = Ref->Key();
	const FAshPlacement* Before = State->Moved.Find(Key);
	if (!bKnown && (Before ? Before->Cell : Ref->Cell).Equals(Label, ESearchCase::IgnoreCase)) return;
	TActorIterator<AAshWorldStreamer> Streamer(World);
	if (!Streamer) return;
	TArray<TWeakObjectPtr<AActor>>* To = Streamer->Built.Find(Streamer->CellAt(A->GetActorLocation()));
	if (!To) return;  // no land there yet: asked again when it moves on
	for (auto& [Cell, Actors] : Streamer->Built) Actors.RemoveSingleSwap(A);
	To->AddUnique(A);
	FAshPlacement P;
	if (Before) P = *Before;
	else
	{
		P.BaseId = Ref->BaseId.ToString();
		P.Origin = Ref->Cell;
		P.RefNum = Ref->RefNum;
	}
	P.Cell = Label;
	P.Position = At;
	State->Moved.Add(Key, P);
	UE_LOG(LogAshWorld, Verbose, TEXT("%s has come to %s"), *P.BaseId, *Label);
}

void AAshWorldStreamer::UnloadCell(FIntPoint Cell)
{
	if (TArray<TWeakObjectPtr<AActor>>* Actors = Built.Find(Cell))
		for (const TWeakObjectPtr<AActor>& A : *Actors)
			if (A.IsValid())
			{
				// What is there at the same place when the player turns back must not be found twice: anything with a record goes now.
				if (CVarBuildTime.GetValueOnGameThread() <= 0.f || A->FindComponentByClass<UAshReferenceComponent>()) { AshStray::Keep(A.Get()); A->Destroy(); continue; }
				A->SetActorHiddenInGame(true);
				A->SetActorEnableCollision(false);
				Leaving.Add(A);
			}
	Built.Remove(Cell);
	Unfinished.Remove(Cell);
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
