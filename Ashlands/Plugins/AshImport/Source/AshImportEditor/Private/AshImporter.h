// Imports original game data into Unreal assets and levels. See docs/importer.md.
#pragma once

#include "CoreMinimal.h"

#include "ash/bsa/BsaArchive.h"
#include "ash/vfs/FileSystem.h"
#include "ash/vfs/Ownership.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/nif/NifScene.h"
#include "ash/nif/NifSkeleton.h"
#include "ash/nif/NifAnimation.h"
#include "ash/esm/Ground.h"

#include <memory>

#include <map>
#include <string>

class UMaterial;
class UMaterialInterface;
class UPackage;
class UStaticMesh;
class USkeletalMesh;
class USkeleton;
class UAnimSequence;
class UTextureCube;
class USoundWave;
class USoundAttenuation;
class AActor;
class UTexture2D;
class UTexture2DArray;
class UWorld;

struct FAshImportSettings
{
	FString DataDir;                         // the game's "Data Files" folder
	FString ContentRoot = TEXT("/Game/Morrowind");
	float UnitScale = 1.32f;                 // cm per original unit (spec/units.md)
	// Interior lighting (docs/importer.md "Lights and environment"); tuned visually, remaster values.
	float InteriorAmbientScale = 2.0f;       // sky light intensity for the AMBI ambient colour
	float InteriorMinAmbient = 0.06f;        // floor on ambient luminance after scaling, so caves stay readable
	float InteriorSunlightLux = 0.5f;        // unshadowed directional light in the AMBI sunlight colour
	float InteriorExposureBias = 0.5f;       // manual exposure compensation (EV)
	float LightBrightness = 1.5f;            // point light intensity (unitless, non-inverse-square falloff)
	float LightFalloffExponent = 2.f;        // falloff across the light radius
	TArray<FString> Masters = {TEXT("Morrowind.esm"), TEXT("Tribunal.esm"), TEXT("Bloodmoon.esm")};
	TArray<FString> Archives = {TEXT("Morrowind.bsa"), TEXT("Tribunal.bsa"), TEXT("Bloodmoon.bsa")};

	// Fills DataDir from -Data=, then ASH_MW_DATA, then the default Steam location.
	static FAshImportSettings FromCommandLine(const TCHAR* Params);
};

struct FAshImportStats
{
	int32 Textures = 0, MissingTextures = 0, Materials = 0, Meshes = 0, EmptyMeshes = 0, FailedMeshes = 0;
	int32 Actors = 0, SkippedRefs = 0, Lights = 0, TerrainCells = 0;
	int32 SkeletalMeshes = 0, Npcs = 0, Creatures = 0, ActorWarnings = 0;
	int32 Animations = 0, Wanderers = 0, Fighters = 0, SoundNotifies = 0, Sounds = 0, MissingSounds = 0, Doors = 0, SwingDoors = 0, LockedDoors = 0, LoopSounds = 0, References = 0, ScriptedReferences = 0, NoCollisionMeshes = 0;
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
	// Skinned actors (docs/importer.md "Actors"): one skeletal mesh per creature model and per NPC.
	USkeletalMesh* ImportCreature(const ash::esm::BaseObject& Creature);
	USkeletalMesh* ImportNpc(const ash::esm::BaseObject& Npc);

	// Builds a level for an interior cell or a rectangle of exterior cells (inclusive).
	UWorld* ImportInterior(const FString& CellName);
	UWorld* ImportExterior(int32 MinX, int32 MinY, int32 MaxX, int32 MaxY);
	// Streamed world: one level per cell plus Maps/World/World (docs/importer.md "Streamed world").
	void ImportWorld(int32 MinX, int32 MinY, int32 MaxX, int32 MaxY, bool bCells = true);

	// Saves every package created or modified by this importer.
	bool SaveAll();

	// Interior cells reachable through load doors from the exterior range, following interior doors up to
	// MaxDepth steps (docs/importer.md "Doors"). Names as stored, in discovery order.
	TArray<FString> DoorDestinations(int32 MinX, int32 MinY, int32 MaxX, int32 MaxY, int32 MaxDepth) const;
	const FAshImportStats& GetStats() const { return Stats; }
	const ash::esm::WorldDatabase& GetDatabase() const { return Db; }

private:
	UPackage* MakePackage(const FString& LongName);
	void PlaceCellRefs(UWorld* World, const ash::esm::MergedCell& Cell, const FString& Folder);
	UStaticMesh* BuildStaticMesh(const FString& PackageName, const std::vector<const ash::nif::MeshPart*>& Parts, bool bForCollision, bool bNoCollision = false);
	UStaticMesh* BuildTerrainCell(int32 X, int32 Y);
	USkeletalMesh* BuildSkeletalMesh(const FString& PackageName, const ash::nif::SkinnedModel& Model, const FString& SkeletonName);
	bool LoadNif(const std::string& ModelPath, ash::nif::NifFile& Out);
	void SnapActorsToGround(UWorld* World);
	USoundWave* ImportSound(const std::string& SoundId);
	USoundAttenuation* ActorAttenuation();
	void ImportPlayerSounds();

public:
	// Every voice file named by a dialogue line (INFO SNAM) or a script's Say, to /Game/Morrowind/Sound/vo/... (AshVoice.h).
	int32 ImportVoices();
	// -Items: every weapon model as a static mesh (Meshes/...), for weapons in hand.
	int32 ImportItemMeshes();

private:
	void AddLoopSound(AActor* A, const std::string& SoundId);
	bool bPlayerSoundsDone = false;
	void AddSoundGen(AActor* A, const ash::esm::BaseObject& Actor);
	void AddActorCapsule(AActor* A, USkeletalMesh* Mesh);
	AActor* AddWaterPlane(UWorld* World, const FString& PackageName, float X0, float Y0, float X1, float Y1, float Level);
	void PlaceExteriorCell(UWorld* World, int32 X, int32 Y);
	TArray<AActor*> BuildDistantLand(UWorld* World);
	void BuildDistantStatics(UWorld* World, class AAshWorldStreamer* Streamer);
	float DistantStaticRadius = 400.f;  // cm: smaller statics are not drawn beyond the loaded cells
	class AAshSky* AddSky(UWorld* World);
	struct FAshRegionWeather RegionWeather(const ash::esm::Region& Rg);
	FTransform DoorArrival(const ash::esm::DoorDestination& D) const;
	void AddDoor(AActor* A, const ash::esm::CellRef& Ref, const ash::esm::BaseObject& Base);
	// UAshReferenceComponent for the script host: every non-static reference, and statics with a script or the persistent flag.
	void AddReference(AActor* A, const ash::esm::CellRef& Ref, const ash::esm::BaseObject& Base, const FString& CellName);
	void BuildInteriorEnvironment(UWorld* World, const ash::esm::Cell& Header, const FString& CellName);
	UTextureCube* MakeAmbientCube(const FString& PackageName, FLinearColor Colour);
	// A named clip for a skeleton (docs/importer.md "Animation", "Walking"): sampled from x<skeleton>.kf at
	// 30 fps. Root motion is taken out of the sequence and returned as Speed (cm/s at actor scale 1).
	struct FClip { UAnimSequence* Seq = nullptr; float Speed = 0.f; float HitTime = -1.f; };
	// bWhole: the full Start..Stop range (one-shot clips) instead of the loop range.
	// Sub-clips (attacks inside a weapon group): ClipName is the group ("WeaponOneHand"), Sub the attack ("Slash"):
	// from "<Sub> Start" to "<Sub> Small Follow Stop" (or "<Sub> Stop"); the asset is "<Group>_<Sub>". HitTime is the
	// "Hit" key (seconds from the clip start), -1 without one.
	FClip ImportClip(const std::string& SkeletonModel, const FString& SkeletonName, const char* ClipName, bool bWhole = false, const char* Sub = nullptr);
	struct FActorAnims
	{
		UAnimSequence* Idle = nullptr;
		UAnimSequence* Walk = nullptr;
		float WalkSpeed = 0.f;
		UAnimSequence* TurnLeft = nullptr;
		UAnimSequence* TurnRight = nullptr;
		UAnimSequence* IdleVariants[8] = {};  // Idle2..Idle9, whole clips
		// Combat (M5): run, hits, deaths, knockdown, and attacks: creatures Attack1..3; NPCs hand-to-hand and one-handed
		// Chop, Slash, Thrust (index 0..2), two-handed (WeaponTwoHand) likewise.
		FClip Run;
		UAnimSequence* Hit = nullptr;
		UAnimSequence* Death = nullptr;
		UAnimSequence* Knockdown = nullptr;
		FClip Attacks[3];
		FClip HandToHand[3];
		FClip TwoHand[3];
		UAnimSequence* Idle1h = nullptr;
		UAnimSequence* IdleHh = nullptr;
		UAnimSequence* Idle2c = nullptr;
	};
	FActorAnims ImportActorAnims(const std::string& SkeletonModel, const FString& SkeletonName);
	void EnsureMasterMaterials();
	void EnsureLandTextureArray();
	UTexture2D* MakeLandIndexTexture(int32 X, int32 Y);
	int32 LandSlot(uint16 SourceFile, uint16 VtexValue) const;

	FAshImportSettings Settings;
	ash::esm::WorldDatabase Db;
	ash::vfs::FileSystem Archives;  // the original data: BSAs in load order, then loose files (spec/vfs.md)
	FAshImportStats Stats;

	TMap<FString, UTexture2D*> Textures;          // by resolved archive path ("" -> missing)
	TMap<FString, UMaterialInterface*> Materials;  // by material key
	TMap<FString, UStaticMesh*> Meshes;            // by normalized model path (null = nothing to import)
	TSet<UStaticMesh*> EditorOnlyMeshes;           // EditorMarker geometry: hidden in game, collides
	TMap<FString, USkeletalMesh*> SkeletalMeshes;  // by creature model path or NPC id (null = failed)
	TMap<FString, USkeleton*> Skeletons;           // by skeleton asset name
	TMap<FString, FClip> Anims;                      // by skeleton name + "/" + clip (null Seq = none)
	TMap<USkeletalMesh*, FActorAnims> MeshAnims;     // clips for each actor mesh
	TMap<FString, USoundWave*> Sounds;               // by lower-case SOUN ID (null = failed)
	USoundAttenuation* Attenuation = nullptr;
	// Ground for resting actors (spec-free geometry query, docs/importer.md "Actors"); reset per level.
	ash::esm::GroundQuery Ground;
	TMap<FString, std::shared_ptr<ash::esm::GroundMesh>> GroundMeshes;  // by mesh key
	TArray<TPair<class ASkeletalMeshActor*, std::array<float, 3>>> PendingSnap;  // actor, stored position
	TArray<UPackage*> Packages;                    // to save
	TSet<FString> CutoutTextures;                  // resolved texture paths whose alpha is nearly all clear or solid
	static constexpr double CutoutMidFraction = 0.1;  // at most this share of partly transparent pixels
	TArray<UWorld*> Worlds;

	UMaterial* MasterOpaque = nullptr;
	UMaterial* MasterMasked = nullptr;
	UMaterial* MasterTranslucent = nullptr;
	UMaterial* MasterTerrain = nullptr;
	UMaterial* MasterPrecipitation = nullptr;
	UMaterial* MasterDistantLand = nullptr;
	UMaterial* MasterWater = nullptr;
	class UMaterialInterface* WaterMaterial = nullptr;
	TArray<FLinearColor> LandAverage;  // per land texture slot: average colour (linear), for distant land
	UTexture2DArray* LandArray = nullptr;
	std::map<const ash::esm::LandTexture*, int32> LandSlots;  // slot 0 = default land texture
};
