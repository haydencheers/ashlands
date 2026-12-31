// The link from an Unreal actor to its record (spec/script-runtime.md §2): what scripts address by id.
// Every placed reference that is not a plain static gets one, and so do statics with a script or the persistent
// flag. Several actors can share a reference (a light's mesh and its light).
#pragma once

#include "CoreMinimal.h"

#include "AshLimp.h"
#include "Components/ActorComponent.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Subsystems/WorldSubsystem.h"
#include "AshMapLocal.h"
#include "AshReference.generated.h"

UCLASS(ClassGroup = Ash, meta = (BlueprintSpawnableComponent))
class ASHRUNTIME_API UAshReferenceComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UAshReferenceComponent();

	UPROPERTY(EditAnywhere, Category = "Ash") FName BaseId;      // NAME of the reference, lower case
	UPROPERTY(EditAnywhere, Category = "Ash") FName Script;      // base record SCRI, lower case; None if none
	UPROPERTY(EditAnywhere, Category = "Ash") FString Cell;      // interior name, or "x,y" for exteriors
	UPROPERTY(EditAnywhere, Category = "Ash") int32 RefNum = 0;  // FRMR
	UPROPERTY(EditAnywhere, Category = "Ash") int32 Count = 1;   // NAM9: how many a placed stack holds
	UPROPERTY(EditAnywhere, Category = "Ash") bool bPersistent = false;
	FVector Angles = FVector::ZeroVector, StartAngles = FVector::ZeroVector;  // degrees about the original x, y, z
	FTransform PutAt = FTransform::Identity;  // where the data or a script put it, before it is moved to where it was last
	FTransform PlacedAt = FTransform::Identity;  // where the data put it, whatever has moved it since
	UPROPERTY(EditAnywhere, Category = "Ash") FName Faction;     // CNAM: the faction that owns it, lower case
	UPROPERTY(EditAnywhere, Category = "Ash") int32 FactionRank = 0;  // INDX: the rank from which members may use it
	UPROPERTY(EditAnywhere, Category = "Ash") FName OwnerGlobal; // BNAM: free to use while this global is not 0
	UPROPERTY(EditAnywhere, Category = "Ash") FName Owner;       // ANAM: the NPC who owns it, lower case; None if nobody
	// A container's lock, key and trap as placed (doors keep theirs on the door).
	UPROPERTY(EditAnywhere, Category = "Ash") int32 LockLevel = 0;
	UPROPERTY(EditAnywhere, Category = "Ash") FString KeyId;
	UPROPERTY(EditAnywhere, Category = "Ash") FString TrapSpell;

	// The key that identifies this reference across cell loads and saves.
	// Added by a plugin (AshLively.h): never found, counted or addressed by scripts.
	bool IsAdded() const { return Cell.StartsWith(TEXT("lively:"), ESearchCase::CaseSensitive); }
	FString Key() const { return FString::Printf(TEXT("%s#%d#%s"), *Cell, RefNum, *BaseId.ToString()); }

	bool IsDisabled() const { return bDisabled; }
	// Enable / Disable: hidden, no collision, no tick of its behaviour components; remembered for the game.
	void SetDisabled(bool bInDisabled);
	// For a stand-in that never begins play: the disabled state the game remembers.
	void Recall(const class UAshReferenceState& State);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(EEndPlayReason::Type Reason) override;

private:
	void ApplyDisabled();
	bool bDisabled = false;
};

// All references of the loaded levels, by base id.
UCLASS()
class ASHRUNTIME_API UAshReferenceSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	static UAshReferenceSubsystem* Get(const UObject* WorldContext);
	void Register(UAshReferenceComponent* C);
	void Unregister(UAshReferenceComponent* C);
	// Every loaded reference with this base id (case-insensitive).
	TArray<UAshReferenceComponent*> Find(FName BaseId) const;
	int32 Num() const { return Count; }

private:
	TMultiMap<FName, TWeakObjectPtr<UAshReferenceComponent>> ById;
	int32 Count = 0;
};

// A reference a script moved, or one it made: where it is now (original units; yaw in radians, clockwise from north).
struct FAshPlacement
{
	FString Cell;    // interior name, or "x,y"
	FString BaseId;
	FString Origin;  // the cell that is part of the reference's key
	int32 RefNum = 0;
	FVector Position = FVector::ZeroVector;
	float Yaw = 0.f;
	friend FArchive& operator<<(FArchive& A, FAshPlacement& P) { return A << P.Cell << P.BaseId << P.Origin << P.RefNum << P.Position << P.Yaw; }
};

// An actor under orders to follow or escort the player.
struct FAshCompanion
{
	bool bEscort = false;
	FVector Dest = FVector::ZeroVector;  // escorts: where to (world units)
	friend FArchive& operator<<(FArchive& A, FAshCompanion& C) { return A << C.bEscort << C.Dest; }
};

// Reference state that outlives cell levels: for now the enabled/disabled flag (M8 adds the rest).
UCLASS()
class ASHRUNTIME_API UAshReferenceState : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	static UAshReferenceState* Get(const UObject* WorldContext);
	TMap<FString, bool> Disabled;
	// Combat (M5): actors killed (they stay dead) and the health of wounded ones, by reference key.
	TSet<FString> Dead;
	TMap<FString, float> Health;
	TSet<FString> Werewolves;       // reference keys, and "player"
	TArray<FString> WerewolfWorn;   // what the player takes up again
	int32 WerewolfKills = 0;
	// What each actor was last told to do: "T x y z", "F hours x y z who", "E x y z who", "W range".
	TMap<FString, FString> Orders;
	// Where scripts have turned or slid things to, and water they have raised or drained (by cell, Unreal height).
	TMap<FString, FTransform> Posed;
	TMap<FString, FTransform> Strayed;  // the living who walked, fought or fled well away from where they were put (AshStray)
	TMap<FString, FVector> PosedAngles;
	TMap<FString, FAshSlack> Slack;  // how the dead lie who were dragged
	TMap<FString, float> Water;
	TMap<FString, FString> Rolls;  // what a placed levelled list came up with, by cell#refnum (empty: nothing)
	// Stats scripts have changed on actors (fight, flee, an attribute ...), by reference key and then stat name.
	TMap<FString, TMap<FString, float>> StatChanges;
	TMap<FString, float> DiedAt;  // game hours since the first day, for those who come back
	// Doors locked, unlocked or picked since the cell was made: the lock level now.
	TMap<FString, int32> Locks;
	TMap<FString, float> OpenDoors;  // doors swung open: how far, in degrees
	TSet<FString> Disarmed;          // traps sprung or disarmed, by reference key
	TMap<FString, int32> ToolWear;   // uses taken from the lockpick or probe in use, by item id
	TSet<FString> ReadBooks;         // skill books already learnt from
	FString FollowedQuest;           // chosen in the journal for the quest markers
	int32 NextItem = 1;              // the number the next single thing gets (ash/items/Items.h)
	TMap<FString, FString> ItemSoul; // whose soul a gem lying about holds, by its ID
	TMap<FString, float> ItemWear;   // condition lost by weapons and armour, by item id
	TMap<int32, FString> QuickKeys;  // 1-9: an item id, or "spell:<id>" / "item:<id>" to ready for Q
	TMap<FString, FAshCompanion> Companions;  // by reference key
	// Moved or made by scripts, by reference key; removed for good (SetDelete); rescaled.
	TMap<FString, FAshPlacement> Moved;
	TSet<FString> Deleted;
	TMap<FString, float> Scale;
	int32 NextRefNum = 0x7000000;  // for references scripts make
	TSet<FString> Forbidden;       // "teleport", "levitate" (DisableTeleporting ...)
	TSet<FString> MapMarks;        // places ShowMap revealed
	TSet<FIntPoint> Explored;      // squares of the world seen from near by, four to a cell's side (the map shows only these)
	TMap<FString, FAshPlan> Plans;  // the rooms seen, by interior (lower case)
	TArray<FAshMapNote> Notes;     // the player's own, on the map
	TMap<FString, int32> Reactions;  // "faction|towards": what ModFactionReaction added
	TMap<FString, TArray<uint8>> RegionChances;
	TMap<FString, int32> WeatherToCome;  // set by a script for a region (lower case) the player was not in; taken on arrival  // weather chances ModRegion set, by region name (lower case)
	TSet<FString> Flags;           // switches scripts set and ask about; what was done for quests (AshQuests.h)
	TSet<FString> Unsaved;         // DontSaveObject: placement and script variables are left out of saves
	TArray<FString> ListEdits;     // levelled lists scripts have changed
	uint64 SleptFrame = 0;         // the frame the player last slept (GetPCSleep)
};
