// Original art built at runtime from the player's files (docs/architecture.md §3.1, move step 2): textures, the
// materials that use them, and static meshes with their collision. Nothing here is saved or converted into the
// project; everything lives in memory for the game session.
#pragma once

#include "CoreMinimal.h"
#include "Engine/World.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include <string>
#include <vector>

#include "AshAssets.generated.h"

class UMaterial;
class UMaterialInterface;
class UStaticMesh;
class UTexture2D;
class UTexture2DArray;
class ULevel;
class UWorld;
namespace ash::nif { struct MeshMaterial; struct MeshPart; }
namespace ash::esm { class WorldDatabase; struct LandTexture; }

// A static mesh built from a NIF, with what the original says about how it behaves.
USTRUCT()
struct FAshRuntimeMesh
{
	GENERATED_BODY()
	UPROPERTY() TObjectPtr<UStaticMesh> Mesh;
	bool bEditorOnly = false;   // only EditorMarker geometry: hidden in game, still collides (docs/importer.md "Markers")
	bool bNoCollision = false;  // NC marker, empty RootCollisionNode or swamp scum
};

UCLASS()
class ASHRUNTIME_API UAshAssetSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	static UAshAssetSubsystem* Get(const UObject* WorldContext);
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// A texture as the data names it (spec/vfs.md §4). Null if it does not exist or cannot be decoded.
	UTexture2D* Texture(const std::string& NameAsReferenced);
	// A material for a NIF shape: a dynamic instance of our own mesh masters (/Game/Ashlands/Materials).
	UMaterialInterface* Material(const ash::nif::MeshMaterial& M);
	// A model path as the records give it (relative to meshes\). Mesh is null if nothing visible was built.
	const FAshRuntimeMesh& StaticMesh(const std::string& ModelPath);
	// The terrain of one exterior cell, with its material (AshTerrain.cpp). Null where the cell has no heights. Kept until
	// ForgetTerrainCell, so a cell walked out of and back into is not rebuilt.
	UStaticMesh* TerrainCell(int32 X, int32 Y);
	// Where the actor for TerrainCell stands: the cell's south-west corner (the mesh is built relative to it).
	static FVector TerrainOrigin(int32 X, int32 Y);
	void ForgetTerrainCell(int32 X, int32 Y);
	// Average colour of each land texture slot (for distant land).
	const TArray<FLinearColor>& LandAverages() { LandTextures(); return LandAverage; }

	// Comparison and test aid: replaces every mesh in the level that the importer converted with the one built here
	// (-AshRuntimeMeshes, or Ash.RuntimeMeshes). Returns the number replaced.
	int32 ReplaceImportedMeshes(ULevel* Level);

	void ConvertAll();
	struct FStats { int32 Textures = 0, MissingTextures = 0, Materials = 0, Meshes = 0, EmptyMeshes = 0, FailedMeshes = 0, TerrainCells = 0; double Seconds = 0; };
	const FStats& GetStats() const { return Stats; }

private:
	bool IsHardAlpha(const FString& ResolvedPath);
	UStaticMesh* BuildMesh(const std::vector<const ash::nif::MeshPart*>& Parts, bool bForCollision, bool bNoCollision);
	FString OriginalMeshFor(const UStaticMesh* Imported);
	void OnLevelAdded(ULevel* Level, UWorld* World);
	// Gives every water plane (tag AshWater) our water material with the player's water texture.
	void ApplyWater(ULevel* Level);
	void OnWorldReady(const UWorld::FActorsInitializedParams& Params);
	UPROPERTY() TObjectPtr<class UMaterialInstanceDynamic> Water;
	FDelegateHandle WorldReadyHandle;
	const ash::esm::WorldDatabase* Records() const;
	UTexture2DArray* LandTextures();
	int32 LandSlot(uint16 SourceFile, uint16 VtexValue);
	UTexture2D* LandIndex(int32 X, int32 Y);

	UPROPERTY() TMap<FString, TObjectPtr<UTexture2D>> Textures;          // by resolved virtual path
	UPROPERTY() TMap<FString, TObjectPtr<UMaterialInterface>> Materials;  // by material key
	UPROPERTY() TMap<FString, FAshRuntimeMesh> Meshes;                    // by virtual path
	UPROPERTY() TObjectPtr<UMaterial> MasterOpaque;
	UPROPERTY() TObjectPtr<UMaterial> MasterMasked;
	UPROPERTY() TObjectPtr<UMaterial> MasterTranslucent;
	UPROPERTY() TObjectPtr<UMaterial> MasterTerrain;
	UPROPERTY() TObjectPtr<UTexture2DArray> LandArray;
	UPROPERTY() TMap<FIntPoint, TObjectPtr<UStaticMesh>> TerrainCells;
	TMap<const ash::esm::LandTexture*, int32> LandSlots;
	TArray<FLinearColor> LandAverage;
	TMap<FString, bool> HardAlpha;        // resolved texture path -> cut-out friendly alpha
	TMap<FString, FString> ImportedToOriginal;  // imported mesh package name -> original virtual path
	FDelegateHandle LevelAddedHandle;
	FStats Stats;
};
