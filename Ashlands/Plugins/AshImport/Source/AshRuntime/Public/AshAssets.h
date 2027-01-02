// Original art built at runtime from the player's files (docs/architecture.md §3.1, move step 2): textures, the
// materials that use them, and static meshes with their collision. Nothing here is saved or converted into the
// project; everything lives in memory for the game session.
#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"
#include "Engine/World.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include <memory>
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
class USkeletalMesh;
class UAshClip;
namespace ash::nif { struct Bending; struct MeshMaterial; struct MeshPart; struct SkinnedModel;  struct ParticleSystem; }
namespace ash::pack { class PackSet; struct PackMaterial; struct Solid; }
namespace ash::esm { class WorldDatabase; struct LandTexture; struct BaseObject; struct NpcLook; }
struct FSkeletonAnim;
struct FAshPcm;
class UAshSoundWave;
class USoundAttenuation;

// An actor's mesh, the skeleton file its clips come from, and its record scale.
USTRUCT()
struct FAshActorAsset
{
	GENERATED_BODY()
	UPROPERTY() TObjectPtr<USkeletalMesh> Mesh;
	std::string Skeleton;
	std::shared_ptr<ash::esm::NpcLook> Look;  // what a person is put together from, to do it again when art packs change
	bool bPacked = false;                     // some of it comes from an art pack
	FVector Scale = FVector::OneVector;
};

// A static mesh built from a NIF, with what the original says about how it behaves.
// A texture of an art pack, and the materials that show it (AshPacks.cpp).
USTRUCT()
struct FAshPackTexture
{
	GENERATED_BODY()
	UPROPERTY() TObjectPtr<UTexture2D> Texture;
	FString File;
	bool bColour = false;
	int64 Bytes = 0;
	TArray<TPair<TWeakObjectPtr<class UMaterialInstanceDynamic>, FName>> Users;
};


USTRUCT()
struct FAshRuntimeMesh
{
	GENERATED_BODY()
	UPROPERTY() TObjectPtr<UStaticMesh> Mesh;
	bool bPackable = false;     // an art pack replaces it or one of its textures
	bool bEditorOnly = false;   // only EditorMarker geometry: hidden in game, still collides (docs/importer.md "Markers")
	bool bNoCollision = false;  // NC marker, empty RootCollisionNode or swamp scum
	bool bNight = false, bPicked = false;  // has a look for the night, or for a plant that was picked (AshTurning.h)
	FVector LightAt = FVector::ZeroVector;  // where a lamp's light comes from, in the mesh's own space
};

UCLASS()
class ASHRUNTIME_API UAshAssetSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
	friend class UAshEnhance;
public:
	static UAshAssetSubsystem* Get(const UObject* WorldContext);
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// A texture as the data names it (spec/vfs.md §4). Null if it does not exist or cannot be decoded.
	UTexture2D* Texture(const std::string& NameAsReferenced);
	UTexture2D* Icon(const std::string& NameAsReferenced);  // an item's picture
	UTexture2D* BookArt(const std::string& NameAsReferenced, int32 Width, int32 Height);  // a picture in a book
	// A material for a NIF shape: a dynamic instance of our own mesh masters (/Game/Ashlands/Materials).
	// bPack: an art pack's surface instead, where one replaces the texture (not for people and creatures yet).
	// bBumps: it may have the lie of its surface from a picture (its mesh then needs tangents: HasBumps).
	UMaterialInterface* Material(const ash::nif::MeshMaterial& M, bool bPack = false, bool bBumps = false);
	// A model path as the records give it (relative to meshes\). Mesh is null if nothing visible was built.
	/** As placed in the world; bAttached (held in a hand) also applies the model's own root transform. */
	const FAshRuntimeMesh& StaticMesh(const std::string& ModelPath, bool bAttached = false);
	// The same model in pieces, where its file moves some of them; null for the rest, and where an art pack has a model of its own.
	const struct FAshMovingModel* Moving(const std::string& ModelPath);
	// A bow or crossbow as it is held: it bends, and knows where the arrow lies (AshBow.h). Null for one that does not.
	const struct FAshMovingModel* HeldBow(const std::string& ModelPath);
	TMap<FString, TSharedPtr<struct FAshMovingModel>> HeldBows;  // a dozen in all: kept
	TSharedPtr<struct FAshMovingModel> BendingModel(const std::string& ModelPath, const FString& Key, const std::vector<ash::nif::MeshPart>& Parts, struct ash::nif::Bending&& Bends, bool bPacked);
	// The terrain of one exterior cell, with its material (AshTerrain.cpp); where the data has none, a piece of sea floor. Kept until
	// ForgetTerrainCell, so a cell walked out of and back into is not rebuilt.
	UStaticMesh* TerrainCell(int32 X, int32 Y);
	// Where the actor for TerrainCell stands: the cell's south-west corner (the mesh is built relative to it).
	static FVector TerrainOrigin(int32 X, int32 Y);
	void ForgetTerrainCell(int32 X, int32 Y);
	bool IsLand(const UStaticMesh* Mesh) const;  // the ground of a cell, as against anything standing on it
	// For a cell that will be wanted: LandAhead works out its shape on another thread; LandReady goes on with it and is
	// true once TerrainCell has nothing left to do, what is stood on included.
	void LandAhead(int32 X, int32 Y);
	bool LandReady(int32 X, int32 Y);
	// The sea: a square of the given half side (original units) centred on its actor, textured once per 1024 units.
	UStaticMesh* WaterPlane(float HalfSide);
	// So many squares for the graphics card to scatter (rain, splashes; AshStorm.cpp), made once: thousands of them take a tenth of a second.
	UStaticMesh* Squares(int32 Count, UMaterialInterface* Look);
	// Low-detail terrain of every land cell, one mesh per 8 x 8 cells, in world coordinates (actors stand at the origin).
	TArray<UStaticMesh*> DistantLandMeshes();
	// Average colour of each land texture slot (for distant land).
	const TArray<FLinearColor>& LandAverages() { LandTextures(); return LandAveragePack.Num() ? LandAveragePack : LandAverage; }

	// The same for one land texture; null is the default ground.
	FLinearColor LandColour(const ash::esm::LandTexture* T)
	{
		const TArray<FLinearColor>& All = LandAverages();
		const int32* Slot = T ? LandSlots.Find(T) : nullptr;
		return All.IsValidIndex(Slot ? *Slot : 0) ? All[Slot ? *Slot : 0] : FLinearColor(0.1f, 0.1f, 0.08f);
	}

	// An original sound (AshSound.h), decoded on first use. Volume and bLoop are part of the cached wave.
	UAshSoundWave* Sound(const FString& SoundPath, bool bLoop = false, float Volume = 1.f);
	USoundAttenuation* Falloff(float Full, float Silent);  // how a sound fades between these distances (the data's units)
	// Art packs (docs/packs-and-mods.md): whether any are installed, and showing them or the originals.
	bool HasPacks() const;
	// Before a place is shown: reads what an art pack has for the things near by (without a place to look from: for all that waits), for so long at most.
	void FinishPackTextures(const FVector* Eye, double Seconds);
	const ash::pack::PackSet* PackList() const { return Packs.Get(); }
	// A pack's surface on one of its kind's masters, or on the one given (AshScatter.cpp).
	class UMaterialInstanceDynamic* NewPackSurface(const ash::pack::PackMaterial& M, UMaterial* Master = nullptr);
	static bool HasHoles(const std::string& PictureFile);  // whether any of a pack's picture is see-through
	bool PacksOn() const { return bPacksOn; }
	void SetPacks(bool bOn);
	// More packs from another folder while playing, before those already there (Ash.Packs add).
	void AddPacks(const FString& Folder);
	// The solid shape a pack gave this mesh; null for all others.
	const ash::pack::Solid* SolidOf(const UStaticMesh* Mesh) const { const TSharedPtr<ash::pack::Solid>* S = Solids.Find(Mesh); return S ? S->Get() : nullptr; }
	bool HasSolids() const { return Solids.Num() > 0; }
	// Fire with depth, or the original's flat pictures of it.
	void SetRealFire(bool bOn);
	// While the camera is under water its surface is looked through, not into (D68).
	void LookFromUnderWater(bool bUnder);
	// The originals' models rounded when they are loaded (ash/nif/Smooth.h; docs/architecture.md), or as they are.
	bool Smooth() const { return bSmooth; }
	void SetSmooth(bool bOn);
	void ConvertAll();
	// Variant tells apart looks of one record (what has been taken off).
	const FAshActorAsset& Actor(const ash::esm::BaseObject& Base, const FString& Variant = FString());
	// The player's arms in first person (AshFirstPerson.h); Key names race, sex and what is worn.
	const FAshActorAsset& FirstPersonArms(const ash::esm::BaseObject& Who, const FString& Key);
	// What the person with this body is put together from; null for all else.
	const ash::esm::NpcLook* LookOf(const UObject* Body) const { for (const auto& [K, A] : Actors) if (Body && (const void*)A.Mesh.Get() == (const void*)Body) return A.Look.get(); return nullptr; }
	UAshClip* Clip(const std::string& SkeletonModel, const char* ClipName, bool bWhole = false, const char* Sub = nullptr, float* OutSpeed = nullptr, float* OutHitTime = nullptr);
	const ash::esm::WorldDatabase* Records() const;
	// A two-legged creature takes the movements its own animation file lacks from the people's.
	void SetBiped(const std::string& SkeletonModel);
	// Whether a skeleton's own file has this movement, and not only the people's in its place.
	bool HasOwnClip(const std::string& SkeletonModel, const std::string& ClipName);
	struct FStats { int32 Textures = 0, MissingTextures = 0, Materials = 0, Meshes = 0, Smoothed = 0, EmptyMeshes = 0, FailedMeshes = 0, TerrainCells = 0; double Seconds = 0; };
	const FStats& GetStats() const { return Stats; }
	// What is in memory of the player's files (AshKept.cpp).
	struct FKept { int32 Models = 0, Pictures = 0, PackPictures = 0, Materials = 0, Sounds = 0, People = 0, Clips = 0; int64 ModelBytes = 0, PictureBytes = 0, SoundBytes = 0, PeopleBytes = 0, ClipBytes = 0; };
	FKept Kept() const;
	// Lets go of what nothing has shown for ash.LetGo minutes; how many things.
	int32 LetGo();
	int32 LetGoSoFar = 0;  // (tests)
	// Half the size of a model, cm, without keeping it in memory for that; -1: nothing to be seen.
	float ModelRadius(const std::string& ModelPath);
	// A model the far view stands on: it is wanted again at every step outdoors, and stays.
	void KeepForFar(const UStaticMesh* Mesh) { FarModels.Add(Mesh); }
	void LetGoOfFar() { FarModels.Reset(); }  // to be told again of those still wanted

private:
	UPROPERTY() TMap<int32, TObjectPtr<UStaticMesh>> SquaresMade;
	void StartLettingGo();
	void StopLettingGo();
	FTSTicker::FDelegateHandle LetGoTick;
	FDelegateHandle LetGoLoad;
	TMap<FString, double> LastSeen;  // by kind and key
	TMap<FString, float> Radii;
	TSet<const UStaticMesh*> FarModels;
	UTexture2D* Picture(const std::string& Resolved, const std::string& NameAsReferenced);
	TMap<FString, TSharedPtr<const FAshPcm, ESPMode::ThreadSafe>> SoundData;  // decoded files, by virtual path
	UPROPERTY() TMap<FString, TObjectPtr<UAshSoundWave>> SoundWaves;
	UPROPERTY() TMap<FIntPoint, TObjectPtr<USoundAttenuation>> SoundFalloffs;
	bool IsHardAlpha(const FString& ResolvedPath);
	// Fire and smoke of the model being built (ash/nif/Particles.h), as squares the material moves.
	const std::vector<ash::nif::ParticleSystem>* Particles = nullptr;
	void AppendBlaze(struct FMeshDescription& Into, const ash::nif::ParticleSystem& P, FName Slot, FBox3f& Reach, const std::vector<const ash::nif::MeshPart*>& Holder);
	bool bRealFire = true;
	bool IsBlaze(const ash::nif::ParticleSystem& P) const;
	void AppendParticles(struct FMeshDescription& Into, const ash::nif::ParticleSystem& P, FName Slot, FBox3f& Reach);
	UMaterialInterface* ParticleMaterial(const ash::nif::ParticleSystem& P);
	// The fire and smoke of the model being built, for its own shape and for an art pack's. Into needs three sets of UVs. Holder: the original's parts.
	struct FFires { FBox3f Reach{ForceInit}; TSet<FName> Slots; };
	void AppendFires(struct FMeshDescription& Into, struct FAshMeshSlots& Slots, const std::vector<const ash::nif::MeshPart*>& Holder, FFires& Fires);
	static void MarkFires(UStaticMesh* Mesh, const FFires& Fires);  // no shadow, not for rays, and bounds as far as it reaches
	// What bends in the model being built (AshMoving.h): its table on the graphics card, and each part's first point in it.
	struct FBending { UTexture2D *Moves = nullptr, *Normals = nullptr; int32 Points = 0, Rows = 2; float Long = 1.f; TMap<const ash::nif::MeshPart*, int32> First; float Most = 0.f; FString Key; };
	const FBending* Bending = nullptr;
	UMaterial* MovingMaster(bool bPack, int32 Blend) const;  // 0 opaque, 1 cut out, 2 see-through
	UPROPERTY() TObjectPtr<UMaterial> MoveMasters[6];
	UPROPERTY() TObjectPtr<UMaterial> LayerMasters[3];  // the originals' further pictures: opaque, masked, see-through
public:
private:
	UStaticMesh* BuildMesh(const std::vector<const ash::nif::MeshPart*>& Parts, bool bForCollision, bool bNoCollision, bool bPack = false,
		const std::vector<const ash::nif::MeshPart*>* FromAfar = nullptr);  // the shapes to use when it is small on the screen
	void SwapMeshes(TFunctionRef<void()> Change, const TCHAR* What);  // after the change every object shows what StaticMesh now gives
	// One model for each distance, nearest first, all on the same bones.
	USkeletalMesh* BuildSkinnedMesh(const std::vector<ash::nif::SkinnedModel>& Levels);
	USkeletalMesh* BuildPerson(const ash::esm::NpcLook& Look, bool& bPacked);
	void DressAgain();  // people whose parts an art pack replaces, or did
	UPROPERTY() TMap<FString, FAshActorAsset> Actors;
	UPROPERTY() TMap<FString, TObjectPtr<UAshClip>> Clips;
	TMap<FString, FVector2f> ClipInfo;  // speed, hit time
	TMap<FString, std::shared_ptr<FSkeletonAnim>> SkeletonAnims;
	TSet<FString> BipedSkeletons;
	const FSkeletonAnim* LoadAnim(const std::string& SkeletonModel);
	// Gives every water plane (tag AshWater) our water material with the player's water texture.
	void ApplyWater(ULevel* Level);
	void OnWorldReady(const UWorld::FActorsInitializedParams& Params);
public:
	class UMaterialInstanceDynamic* WaterMaterial() const { return Water; }
private:
	UPROPERTY() TObjectPtr<class UMaterialInstanceDynamic> Water;
	FDelegateHandle WorldReadyHandle;
	UTexture2DArray* LandTextures();
	int32 LandSlot(uint16 SourceFile, uint16 VtexValue);
	int32 SeaFloorSlot = 0;  // of the land textures: sand
	int32 FloorCells = 0;    // pieces of sea floor made so far
public:
	int32 SeaFloorsMade() const { return FloorCells; }
private:
	UTexture2D* LandIndex(int32 X, int32 Y);

	// Art packs (AshPacks.cpp).
	void OpenPacks();
	const ash::pack::PackMaterial* PackFor(const FString& ResolvedTexture) const;
	void PackTexture(const std::string& File, bool bColour, class UMaterialInstanceDynamic* MI, FName Param);
	void NextPackTexture();
	void OpenPackGround(const TArray<FString>& Names);
	void RefreshGround();        // its pictures anew, from art packs or made on this computer
	TArray<FString> LandFiles;   // of the land textures, by slot
	int32 GroundRound = 0;       // what is still being read for an earlier one is thrown away
	int64 GroundBytes = 0;
	class UMaterialInstanceDynamic* NewTerrainMaterial(UTexture2D* Index);
	void ApplyTerrainMaterials();
	UStaticMesh* BuildPackMesh(const FString& ModelKey, const std::vector<const ash::nif::MeshPart*>& Original);
	// A body part's levels from an art pack, or none. Their packMaterial is a key of Materials.
	const std::vector<std::vector<ash::nif::MeshPart>>& PackBodyPart(const std::string& Model);
	TMap<FString, std::shared_ptr<std::vector<std::vector<ash::nif::MeshPart>>>> PackBodyParts;
	void ReadPacks(const TArray<FString>& Folders);
	TSharedPtr<ash::pack::PackSet> Packs;
	bool bSmooth = false;
	bool bPacksOn = true;
	int32 PackReading = 0;    // files being read
	int64 PackComing = 0;     // what they will take, at most
	int32 PackNearMany = 0;   // how many of them belong to what is near
	double PackRanked = -1e9;  // when the queue was last put in order
	UPROPERTY() TMap<FString, FAshPackTexture> PackTextures;
	TArray<FString> PackQueue;
	void RankPackTextures(const FVector& Eye);
	TMap<const UMaterialInterface*, float> NearSurfaces(const FVector& Eye) const;  // how large each looks from there
	bool HasBumps(const ash::nif::MeshMaterial& M, const FString& Picture);  // one of ours (AshEnhance.h)
	bool OpenPackMasters();
	void ForgetLarger();  // models made while there were fewer larger pictures
	void PlainMaps(class UMaterialInstanceDynamic* MI);
	int32 PackSideFor(const FString& Key) const;
	void TakePackTexture(const FString& Key, struct FPackDds& D);
	int64 PackBytes = 0;
	int32 PackReduced = 0;
	double PackStarted = 0.0, PackHitch = 0.0;
	UPROPERTY() TArray<TObjectPtr<UTexture2DArray>> PackGround;  // base colour, normal, occlusion/roughness/metallic
	TArray<FIntPoint> PackLandSlot;                              // by land slot: pack slot + 1 (0: none), halvings
	TArray<FLinearColor> LandAveragePack;
	UPROPERTY() TMap<FIntPoint, TObjectPtr<UTexture2D>> TerrainIndex;
	UPROPERTY() TObjectPtr<UTexture2D> PlainNormal;
	UPROPERTY() TObjectPtr<UTexture2D> PlainOrm;
	UPROPERTY() TObjectPtr<UMaterial> MasterPackOpaque;
	UPROPERTY() TObjectPtr<UMaterial> MasterPackMasked;
	UPROPERTY() TObjectPtr<UMaterial> MasterPackFoliage;
	UPROPERTY() TObjectPtr<UMaterial> MasterFlame;
	UPROPERTY() TObjectPtr<UMaterial> MasterSmoke;
	UPROPERTY() TObjectPtr<UMaterial> MasterBlaze;
	UPROPERTY() TObjectPtr<UMaterial> MasterPackTranslucent;
	UPROPERTY() TObjectPtr<UMaterial> MasterPackTerrain;
	TMap<const UStaticMesh*, TSharedPtr<ash::pack::Solid>> Solids;  // those in Meshes, which keeps them
	TSharedPtr<ash::pack::Solid> PackSolid(const FString& ModelKey) const;
	TMap<UStaticMesh*, TPair<std::string, bool>> MeshSource;  // the model each built mesh came from

	UPROPERTY() TMap<FString, TObjectPtr<UTexture2D>> Textures;          // by resolved virtual path
	UPROPERTY() TMap<FString, TObjectPtr<UMaterialInterface>> Materials;  // by material key
	TMap<FString, TSharedPtr<struct FAshMovingModel>> MovingModels;  // null: nothing in it moves
	UPROPERTY() TArray<TObjectPtr<UStaticMesh>> MovingMeshes;        // keeps their pieces
	UPROPERTY() TMap<FString, FAshRuntimeMesh> Meshes;                    // by virtual path
	UPROPERTY() TObjectPtr<UMaterial> MasterOpaque;
	UPROPERTY() TObjectPtr<UMaterial> MasterMasked;
	UPROPERTY() TObjectPtr<UMaterial> MasterFoliage;
	bool bPlant = false;  // the mesh being built is one of the plants (meshes/f)
	UPROPERTY() TObjectPtr<UMaterial> MasterTranslucent;
	UPROPERTY() TObjectPtr<UMaterial> MasterTerrain;
	UPROPERTY() TObjectPtr<UTexture2DArray> LandArray;
	UPROPERTY() TMap<FIntPoint, TObjectPtr<UStaticMesh>> TerrainCells;
	struct FLandShape { TSharedPtr<struct FMeshDescription> Shape; TFuture<void> Filled; };
	TMap<FIntPoint, FLandShape> LandShapes;
	UPROPERTY() TMap<FIntPoint, TObjectPtr<UStaticMesh>> LandCooking;
	UStaticMesh* BuildLand(int32 X, int32 Y, bool bLater);
	UPROPERTY() TArray<TObjectPtr<UStaticMesh>> DistantMeshes;  // kept: the exterior is rebuilt on every exit
	TMap<const ash::esm::LandTexture*, int32> LandSlots;
	TArray<FLinearColor> LandAverage;
	TMap<FString, bool> HardAlpha;        // resolved texture path -> cut-out friendly alpha
	FStats Stats;
};
