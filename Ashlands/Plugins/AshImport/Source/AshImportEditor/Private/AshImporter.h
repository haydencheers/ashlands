// Imports original game data into Unreal assets and levels. See docs/importer.md.
#pragma once

#include "CoreMinimal.h"

#include "ash/bsa/BsaArchive.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/nif/NifScene.h"

#include <map>
#include <string>

class UMaterial;
class UMaterialInterface;
class UPackage;
class UStaticMesh;
class UTexture2D;
class UTexture2DArray;
class UWorld;

struct FAshImportSettings
{
	FString DataDir;                         // the game's "Data Files" folder
	FString ContentRoot = TEXT("/Game/Morrowind");
	float UnitScale = 1.32f;                 // cm per original unit (spec/units.md)
	TArray<FString> Masters = {TEXT("Morrowind.esm"), TEXT("Tribunal.esm"), TEXT("Bloodmoon.esm")};
	TArray<FString> Archives = {TEXT("Morrowind.bsa"), TEXT("Tribunal.bsa"), TEXT("Bloodmoon.bsa")};

	// Fills DataDir from -Data=, then ASH_MW_DATA, then the default Steam location.
	static FAshImportSettings FromCommandLine(const TCHAR* Params);
};

struct FAshImportStats
{
	int32 Textures = 0, MissingTextures = 0, Materials = 0, Meshes = 0, EmptyMeshes = 0, FailedMeshes = 0;
	int32 Actors = 0, SkippedRefs = 0, Lights = 0, TerrainCells = 0;
	FString ToString() const;
};

class FAshImporter
{
public:
	bool Initialize(const FAshImportSettings& InSettings, FString& OutError);

	// Each returns a cached asset; null when the source is missing or has nothing to import.
	UTexture2D* ImportTexture(const std::string& NameAsReferenced);
	UMaterialInterface* GetMeshMaterial(const ash::nif::MeshMaterial& Material);
	UStaticMesh* ImportStaticMesh(const std::string& ModelPath);  // relative to meshes\

	// Builds a level for an interior cell or a rectangle of exterior cells (inclusive).
	UWorld* ImportInterior(const FString& CellName);
	UWorld* ImportExterior(int32 MinX, int32 MinY, int32 MaxX, int32 MaxY);

	// Saves every package created or modified by this importer.
	bool SaveAll();

	const FAshImportStats& GetStats() const { return Stats; }
	const ash::esm::WorldDatabase& GetDatabase() const { return Db; }

private:
	UPackage* MakePackage(const FString& LongName);
	void PlaceCellRefs(UWorld* World, const ash::esm::MergedCell& Cell, const FString& Folder);
	UStaticMesh* BuildStaticMesh(const FString& PackageName, const std::vector<const ash::nif::MeshPart*>& Parts, bool bForCollision);
	UStaticMesh* BuildTerrainCell(int32 X, int32 Y);
	void EnsureMasterMaterials();
	void EnsureLandTextureArray();
	UTexture2D* MakeLandIndexTexture(int32 X, int32 Y);
	int32 LandSlot(uint16 SourceFile, uint16 VtexValue) const;

	FAshImportSettings Settings;
	ash::esm::WorldDatabase Db;
	ash::bsa::ArchiveSet Archives;
	FAshImportStats Stats;

	TMap<FString, UTexture2D*> Textures;          // by resolved archive path ("" -> missing)
	TMap<FString, UMaterialInterface*> Materials;  // by material key
	TMap<FString, UStaticMesh*> Meshes;            // by normalized model path (null = nothing to import)
	TSet<UStaticMesh*> EditorOnlyMeshes;           // EditorMarker geometry: hidden in game, collides
	TArray<UPackage*> Packages;                    // to save
	TArray<UWorld*> Worlds;

	UMaterial* MasterOpaque = nullptr;
	UMaterial* MasterMasked = nullptr;
	UMaterial* MasterTranslucent = nullptr;
	UMaterial* MasterTerrain = nullptr;
	UTexture2DArray* LandArray = nullptr;
	std::map<const ash::esm::LandTexture*, int32> LandSlots;  // slot 0 = default land texture
};
