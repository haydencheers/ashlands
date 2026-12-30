// Placed pieces (docs/packs-and-mods.md, "Places"): models of our own that an art pack puts at fixed places outdoors. Looks only: nothing of it is
// solid, aimed at, saved or on the map. They come and go with their cell, and with the packs.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"

#include "ash/pack/Pack.h"
#include "ash/scatter/Scatter.h"

#include <vector>

#include "AshPlaces.generated.h"

class UAshAssetSubsystem;
class UStaticMesh;

UCLASS()
class ASHRUNTIME_API UAshPlacesSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()
public:
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAshPlacesSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickable() const override { return !IsTemplate(); }
	virtual bool IsTickableWhenPaused() const override { return true; }

	int32 Here() const;   // pieces now in the world
	int32 Solid() const;  // and those that could be hit

private:
	struct FPiece { int32 Pack = 0; ash::scatter::Piece Of; };
	struct FSpot { int32 Piece = 0, Spot = 0; };
	void Open(const UAshAssetSubsystem& Assets);
	void Clear();
	void Put(UWorld* W, FIntPoint Cell, UAshAssetSubsystem& Assets);

	int32 OpenedFor = -1;  // UAshAssetSubsystem::PackRound
	TWeakObjectPtr<UWorld> For;
	std::vector<ash::pack::Pack> From;
	TArray<FPiece> Pieces;
	TMap<FIntPoint, TArray<FSpot>> ByCell;
	TMap<FIntPoint, TWeakObjectPtr<AActor>> Shown;
	UPROPERTY() TMap<int32, TObjectPtr<UStaticMesh>> Meshes;
};
