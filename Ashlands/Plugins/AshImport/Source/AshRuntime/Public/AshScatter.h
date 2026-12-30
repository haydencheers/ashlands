// Grass and small clutter (docs/packs-and-mods.md "Scatter"): what packs let grow on ground pictures, around the player. The
// rules are in ash/scatter. Places are worked out on a worker thread, one cell after another; what is near is put into the
// world a little each frame, as instances. Nothing of it is solid, saved, aimed at or ever indoors.
#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"

#include "ash/pack/Pack.h"
#include "ash/scatter/Scatter.h"

#include <memory>
#include <vector>

#include "AshScatter.generated.h"

class UInstancedStaticMeshComponent;
class UMaterial;
class UMaterialInterface;
class UStaticMesh;
class UAshAssetSubsystem;

UCLASS()
class ASHRUNTIME_API UAshScatterSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()
public:
	static UAshScatterSubsystem* Get(const UObject* WorldContext);
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAshScatterSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickable() const override { return !IsTemplate(); }
	virtual bool IsTickableWhenPaused() const override { return true; }  // the option shows behind the menu

	bool IsInstalled();
	// Takes everything away and waits for the worker: the records and files it reads are about to go.
	void Finish();
	// Where everything now in the world stands (Unreal), for tests.
	TArray<FVector> Here() const;
	bool IsSettled() const { return bSettled; }  // nothing near is still to come
	int32 Solid() const;                         // components that could be hit
	void LogState() const;

	// Instances of one model in one square of a cell, as the worker leaves them.
	struct FPatch
	{
		int32 List = 0, Entry = 0, Model = 0;
		FVector Middle;
		TArray<FTransform> Places;  // about Middle
		TArray<float> Custom;       // four each: the ground's colour, and the rank among those shown
	};
	struct FGrown
	{
		TArray<FPatch> Patches;
		double Seconds = 0.0;
	};

private:
	struct FCell
	{
		TFuture<TSharedPtr<FGrown>> Coming;
		TSharedPtr<FGrown> Grown;
		TWeakObjectPtr<AActor> Holder;
		TArray<TWeakObjectPtr<UInstancedStaticMeshComponent>> Shown;  // by patch
	};
	void Open(const UAshAssetSubsystem& Assets);
	void Clear();
	void Begin(FIntPoint Cell, UAshAssetSubsystem& Assets);
	bool Put(UWorld* W, FIntPoint At, FCell& Cell, int32 Patch, UAshAssetSubsystem& Assets);
	UStaticMesh* MeshFor(const FPatch& P, UAshAssetSubsystem& Assets);

	// What the present state was made for; anything else starts over.
	int32 OpenedFor = -1;  // UAshAssetSubsystem::PackRound
	bool bOpened = false;
	bool bPacks = true;
	int32 Amount = 0;
	TWeakObjectPtr<UWorld> For;

	std::vector<ash::pack::Pack> From;  // as Lists
	std::shared_ptr<const std::vector<ash::scatter::List>> Lists;
	struct FShapes;                     // models already looked at, for the worker
	std::shared_ptr<FShapes> Shapes;
	TMap<FIntPoint, FCell> Cells;
	TArray<TFuture<TSharedPtr<FGrown>>> Dropped;  // no longer wanted, still being worked on
	bool bSettled = false;
	double Longest = 0.0;
	UPROPERTY() TMap<FString, TObjectPtr<UStaticMesh>> Meshes;
	UPROPERTY() TObjectPtr<UMaterial> Master;
	UPROPERTY() TObjectPtr<UMaterial> MasterCut;
};
