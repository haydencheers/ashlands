// Streamed exterior (docs/importer.md "Streamed world"). The importer writes one level per exterior cell
// (Maps/World/Cells/Cell_<x>_<y>, "m" for minus) holding its terrain and references, and a persistent level
// (Maps/World/World) holding the sky, the sea and this actor. At run time AAshWorldStreamer loads the cells
// around the player and unloads those further away, moves the sea with the player, and tells the sky which
// region the player is in.
#pragma once

#include "CoreMinimal.h"

#include <string>
#include <vector>

#include "AshCells.h"
#include "GameFramework/Actor.h"
#include "AshWorld.generated.h"

class UHierarchicalInstancedStaticMeshComponent;

// The distant-static instances of one cell: component index and instance index pairs, with their transforms.
USTRUCT()
struct FAshCellInstances
{
	GENERATED_BODY()
	UPROPERTY() TArray<int32> Components;
	UPROPERTY() TArray<int32> Instances;
	UPROPERTY() TArray<FTransform> Transforms;
	TArray<FString> Keys;  // of what quests may put up or take away, by reference; empty for the rest
	TArray<bool> Hides;    // such a thing is hidden until the player has been there
	TArray<bool> Gone;     // as drawn now
	bool bQuests = false;  // any of them has a key
};
class AAshSky;

UCLASS()
class ASHRUNTIME_API AAshWorldStreamer : public AActor
{
	GENERATED_BODY()
public:
	AAshWorldStreamer();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;

	static bool CellExists(FIntPoint Cell);
	// The exterior world's URL if there is such a cell, else empty.
	static FString WorldMapFor(FIntPoint Cell);

	// Cells within LoadRadius (Chebyshev distance, in cells) of the player's cell are loaded; cells beyond
	// UnloadRadius are unloaded. The gap stops a cell flickering in and out at a border.
	UPROPERTY(EditAnywhere, Category = "Ash|World") int32 LoadRadius = 2;
	UPROPERTY(EditAnywhere, Category = "Ash|World") int32 UnloadRadius = 3;
	UPROPERTY(EditAnywhere, Category = "Ash|World") float UnitScale = 1.32f;  // cm per original unit
	UPROPERTY(EditAnywhere, Category = "Ash|World") TObjectPtr<AActor> Water;
	UPROPERTY(EditAnywhere, Category = "Ash|World") TObjectPtr<AAshSky> Sky;
	// Region of each exterior cell (index into Sky->Regions).
	UPROPERTY(EditAnywhere, Category = "Ash|World") TMap<FIntPoint, uint8> CellRegions;
	// Low-detail terrain of every land cell (tag AshDistant); hidden inside the square of loaded cells.
	UPROPERTY(EditAnywhere, Category = "Ash|World") TArray<TObjectPtr<AActor>> DistantLand;
	// Large statics of every cell as instances (one component per mesh); a cell's instances are hidden while the
	// real cell is visible.
	UPROPERTY(EditAnywhere, Category = "Ash|World") TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> DistantComponents;
	UPROPERTY(EditAnywhere, Category = "Ash|World") TMap<FIntPoint, FAshCellInstances> DistantCells;

	// The name of the place walked into last, as shown on the screen; empty when none was.
	const FString& PlaceShown() const { return ShownPlace; }
	int32 SquaresBuilt() const { return LoadedCells().Num(); }  // (tests)
	int32 Outruns = 0;  // how often the player was faster than the land (tests)
	int32 FarThings(FIntPoint Cell) const;  // shown from afar for this square, were it far (tests)

	FIntPoint CellAt(const FVector& Location) const;
	TArray<FIntPoint> ReadyCells() const  // built to the last thing
	{
		TArray<FIntPoint> Out;
		for (const auto& [Cell, Actors] : Built) if (IsCellVisible(Cell) && CellExists(Cell)) Out.Add(Cell);  // not the empty sea
		return Out;
	}
	// Requests the cells around Location. bBlock: wait until they are loaded and visible (arrival, teleports).
	void LoadAround(const FVector& Location, bool bBlock);
	void LogCells() const;
	// Actors made later for a loaded cell, to go when it does.
	static void Crossed(AActor* A, bool bKnown = false);  // a script has moved it: it may stand in another cell now
	bool Adopt(FIntPoint Cell, const TArray<TWeakObjectPtr<AActor>>& Actors)
	{
		TArray<TWeakObjectPtr<AActor>>* Mine = Built.Find(Cell);
		if (Mine && Unfinished.Contains(Cell)) FinishCell(Cell);  // else what is still to come would bring it a second time
		Mine = Built.Find(Cell);
		if (Mine) Mine->Append(Actors);
		return Mine != nullptr;
	}
	// An actor that has left its cell (a follower): the cell no longer takes it down.
	void Release(AActor* Actor)
	{
		for (auto& [Cell, Actors] : Built) Actors.Remove(Actor);
	}

	// Cells whose far things are not there yet, in blocks of eight by eight (with plugins only: AshExterior.cpp).
	TMap<FIntPoint, TArray<FIntPoint>> FarBlocks;
	bool bFarMoves = false;  // far things come and go with the player: a world too large to have them all
	int32 FarToCome() const { return FarBlocks.Num() + (FarNow.IsEmpty() ? 0 : 1); }
private:
	friend class FAshFarThings;
	TMap<TPair<UStaticMesh*, FIntPoint>, int32> FarOf;  // of DistantComponents, by model and by country of 32 x 32 cells
	FIntPoint FarFrom = FIntPoint(MAX_int32, MAX_int32);
	TArray<FIntPoint> FarNow;             // the block being made ready
	std::vector<std::string> FarModels;   // and what it still wants loaded
	void FarStep(FIntPoint Around);
	void FarLeave(FIntPoint Around);  // takes down the countries left behind
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	// The player stands on land that is not there yet: held in place, with a sign on the screen, until it is.
	bool bCatchingUp = false;
	TWeakObjectPtr<APawn> HeldPawn;
	void Hold(APawn* Pawn);
	bool CatchUp(FIntPoint Around);  // true when there is ground
	void ShowPlace(FIntPoint Cell);
	FString InPlace, ShownPlace;     // where the player is, and what was last put on the screen
	TMap<FString, double> PlaceTold;  // when, by name: walking to and fro over a border does not repeat it
	bool GoneFar(const FAshCellInstances& C, int32 I) const;
	void LookAgainFar();  // quests may have put up or taken away what stands far off
	// Cells built from the records (AshCells.h): the actors of each, and the cells still to build, nearest first.
	// While playing, a cell is built over many frames, a few milliseconds each, and taken down the same way (D20).
	TMap<FIntPoint, TArray<TWeakObjectPtr<AActor>>> Built;
	TArray<FIntPoint> PendingBuild;
	TMap<FIntPoint, FAshCellBuilder::FProgress> Unfinished;  // begun, not all there: distant land still stands in for them
	TArray<TWeakObjectPtr<AActor>> Leaving;                  // of unloaded cells, hidden, to be destroyed
	void BuildCell(FIntPoint Cell);
	void FinishCell(FIntPoint Cell);
	void BuildSome(double Until = 0.0);  // 0: for as long as a frame can spare
	void UnloadCell(FIntPoint Cell);
	TArray<FIntPoint> LoadedCells() const;
	FIntPoint LastCell = FIntPoint(MAX_int32, MAX_int32);
	bool IsCellVisible(FIntPoint Cell) const;
	bool HasGround(FIntPoint Cell) const;  // its land is there, whatever else is still to come
	FVector PlayerLocation(bool& bOk) const;
	void UpdateDistantClip(FIntPoint Centre);
	void UpdateDistantStatics();
	// Cells made visible during the world's own BeginPlay (the blocking first load) get their actors initialised but
	// never begun: start them on the first tick.
	void BeginPlayOfLoadedCells();
	TSet<FIntPoint> BegunCells;
	void SetCellInstancesHidden(FAshCellInstances& C, bool bHide);
	TSet<FIntPoint> HiddenDistantCells;
	TSet<int32> FarTouched;  // of DistantComponents, since the card was last told
	void TellFar();
	UPROPERTY() TObjectPtr<class UMaterialInstanceDynamic> DistantMaterial;
	int32 ClipRadius = -2;
	FIntPoint ClipCentre = FIntPoint(MAX_int32, MAX_int32);
};
