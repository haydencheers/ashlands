// Original art built at runtime from the player's files (docs/architecture.md §3.1, move step 2): textures, the
// materials that use them, and static meshes with their collision. Nothing here is saved or converted into the
// project; everything lives in memory for the game session.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include <string>
#include <vector>

#include "AshAssets.generated.h"

class UMaterial;
class UMaterialInterface;
class UStaticMesh;
class UTexture2D;
class ULevel;
class UWorld;
namespace ash::nif { struct MeshMaterial; struct MeshPart; }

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

	// Comparison and test aid: replaces every mesh in the level that the importer converted with the one built here
	// (-AshRuntimeMeshes, or Ash.RuntimeMeshes). Returns the number replaced.
	int32 ReplaceImportedMeshes(ULevel* Level);

	struct FStats { int32 Textures = 0, MissingTextures = 0, Materials = 0, Meshes = 0, EmptyMeshes = 0, FailedMeshes = 0; double Seconds = 0; };
	const FStats& GetStats() const { return Stats; }

private:
	bool IsHardAlpha(const FString& ResolvedPath);
	UStaticMesh* BuildMesh(const std::vector<const ash::nif::MeshPart*>& Parts, bool bForCollision, bool bNoCollision);
	FString OriginalMeshFor(const UStaticMesh* Imported);
	void OnLevelAdded(ULevel* Level, UWorld* World);

	UPROPERTY() TMap<FString, TObjectPtr<UTexture2D>> Textures;          // by resolved virtual path
	UPROPERTY() TMap<FString, TObjectPtr<UMaterialInterface>> Materials;  // by material key
	UPROPERTY() TMap<FString, FAshRuntimeMesh> Meshes;                    // by virtual path
	UPROPERTY() TObjectPtr<UMaterial> MasterOpaque;
	UPROPERTY() TObjectPtr<UMaterial> MasterMasked;
	UPROPERTY() TObjectPtr<UMaterial> MasterTranslucent;
	TMap<FString, bool> HardAlpha;        // resolved texture path -> cut-out friendly alpha
	TMap<FString, FString> ImportedToOriginal;  // imported mesh package name -> original virtual path
	FDelegateHandle LevelAddedHandle;
	FStats Stats;
};
