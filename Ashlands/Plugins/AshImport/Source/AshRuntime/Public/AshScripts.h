// The game side of the script VM (spec/script-runtime.md): runs Morrowind scripts against the Unreal world.
// One per game: owns the script library, the VM, globals, the journal and the locals of every reference, so all
// of them carry on through cell loads and interior levels.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"

#include <map>
#include <memory>
#include <string>

#include "ash/esm/WorldDatabase.h"
#include "ash/script/Host.h"
#include "ash/script/Vm.h"
// Unreal's check() macro would rewrite DialogueDatabase::check.
#pragma push_macro("check")
#undef check
#include "ash/dialogue/Dialogue.h"
#include "ash/dialogue/Session.h"
#pragma pop_macro("check")

#include "AshScripts.generated.h"
class UAshReferenceComponent;
class FAshUnrealHost;

// A script's local variables as a save holds them.
struct FAshSavedLocals
{
	TArray<int16> Shorts;
	TArray<int32> Longs;
	TArray<float> Floats;
	FString Layout;  // the names they go by (ash::script::layoutOf); empty in saves from before version 35
	void GiveTo(ash::script::Locals& L) const;
};

UCLASS()
class ASHRUNTIME_API UAshScriptSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()
public:
	UAshScriptSubsystem();
	virtual ~UAshScriptSubsystem() override;
	static UAshScriptSubsystem* Get(const UObject* WorldContext);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAshScriptSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickable() const override { return bReady; }
	virtual ETickableTickType GetTickableTickType() const override { return IsTemplate() ? ETickableTickType::Never : ETickableTickType::Conditional; }

	// Activation (AshDoors.cpp): the nearest reference in reach whose script handles OnActivate.
	// Where a script first found it before moving it; null if none has.
	const FTransform* PlacedAt(const AActor* A) const { return StartTransforms.Find(A); }
	UAshReferenceComponent* FindActivationTarget(APlayerController* PC, float Reach, bool bSignsOnly = false) const;
	// True if the reference's script takes the activation: OnActivate returns 1 for it in the next run, and the
	// engine does nothing else unless the script calls Activate.
	bool HandleActivation(UAshReferenceComponent* R);
	bool HandlesActivation(const UAshReferenceComponent* R) const;
	static bool MentionsOnActivate(const std::string& LowerSource);
	bool IsTakeable(const UAshReferenceComponent* R) const;  // an item to pick up or a container to open
	bool IsMenuMode() const;  // MenuMode: any menu or message box is up
	// A killed NPC or creature: activation opens its inventory.
	static bool IsDeadActor(const UAshReferenceComponent* R);
	static bool FightsPlayer(const UAshReferenceComponent* R);  // attacking the player now
	bool IsSign(const UAshReferenceComponent* R) const;         // an activator with a name: named when looked at
	TMap<TWeakObjectPtr<AActor>, FTransform> StartTransforms;  // first transform of actors that Rotate or Move (SetAtStart)

	// Script-visible state.
	TMap<FString, int32> Journal;         // quest id (lower case) -> index
	bool bRunScripts = true;               // Ash.Scripts off stops every script (tests)
	// A game that begins after the opening: what the data's Main script would have started during it.
	void StartAfterOpening();
	void RunOnce(const char* Id);  // a script from top to bottom, now, with no reference of its own (lower case)

	// Shared with the dialogue (AshDialogue.h).
	const ash::esm::WorldDatabase* World() const { return Db.get(); }
	const ash::dialogue::Session* DialogueSession() const { return Session.get(); }
	const ash::dialogue::DialogueDatabase* DialogueData() const { return Dialogue.get(); }
	ash::script::Vm* GetVm() const { return Vm.get(); }
	uint64 HandleFor(UAshReferenceComponent* R) { return HandleOf(R); }
	ash::script::Locals* LocalsFor(UAshReferenceComponent* R) { return LocalsOf(R); }
	void ForgetLocals(const FString& Key) { RefLocals.erase(std::string(TCHAR_TO_UTF8(*Key))); PendingLocals.Remove(Key); }  // somebody new stands there (AshRefill)
	// Scripted items run from the player's inventory, however they got there: each has one stand-in reference.
	// The locals of that stand-in (null: the item has no script). From: the world reference it was picked up as.
	// Sets a variable of the script of something the player has, if it has one (OnPCRepair and the like). bAtOnce: the script runs now and
	// the variable goes back, for what will be gone by the next frame. False if it has no such variable.
	bool TellCarried(const FString& ItemId, const char* Variable, bool bAtOnce = false);
	bool IsBed(const UAshReferenceComponent* R) const;  // its script opens the rest menu
	ash::script::Locals* CarriedLocals(const FString& ItemId, UAshReferenceComponent* From = nullptr);
	void CarriedBecomes(const FString& From, const FString& To);  // one carried thing goes by an ID of its own now
	// The spells an actor has now: its record's, with what scripts and cures have added and taken away.
	TArray<FString> ActorSpells(const UAshReferenceComponent* Who) const;
	void DropActorSpells(const UAshReferenceComponent* Who, int32 Type);  // all of one kind (a cure)
	FString CurrentCellName() const { return PlayerCellName(); }
	bool IsNpc(const UAshReferenceComponent* R) const;
	// People, and the few creatures the dialogue names (Vivec, Creeper, Yagrum Bagarn ...).
	bool CanTalk(const UAshReferenceComponent* R) const;
	mutable TSet<FString> Speakers;  // every actor id a dialogue line asks for, lower case
	const std::map<std::string, double>& GlobalValues() const { return Globals; }
	// Globals the engine keeps up to date (M5: PCHasCrimeGold, PCHasTurnIn, CrimeGoldTurnIn, CrimeGoldDiscount). Lower case.
	void SetGlobal(const std::string& LowerName, double Value) { Globals[LowerName] = Value; }

private:
	friend class UAshSaveSubsystem;
	friend class UAshCharacterSubsystem;  // the spells of the start
	friend class UAshMagicSubsystem;
	void ResetVm();
	void StartStartScripts();
	// Script locals from a loaded save, applied when the reference's locals are first built.
	TMap<FString, FAshSavedLocals> PendingLocals;
	friend class FAshUnrealHost;
	uint64 HandleOf(UAshReferenceComponent* R);
	void SyncCarried(UWorld* World);
	UPROPERTY() TMap<FString, TObjectPtr<UAshReferenceComponent>> CarriedRefs;  // by item id
	UAshReferenceComponent* RefOf(uint64 Handle) const;
	void AdvanceCalendar();
	// A reference in a place that is not loaded: an actorless stand-in with the same key, so that what a script does to
	// it (enable, move, lock, give, set its variables) is waiting when the place is next built. Null if no such thing
	// is placed anywhere.
	UAshReferenceComponent* Offstage(const FString& BaseId);
	UAshReferenceComponent* StandIn(const FString& Cell, int32 RefNum, const FString& BaseId, int32 Lock);  // for one reference that is not loaded
	ash::script::Locals* LocalsOf(UAshReferenceComponent* R);
	FString PlayerCellName() const;
	void LogStats() const;

	bool bReady = false;
	std::unique_ptr<ash::esm::WorldDatabase> Db;
	std::unique_ptr<ash::script::ScriptLibrary> Library;
	FAshUnrealHost* Host = nullptr;  // owned; raw because the generated code cannot see its type
	std::unique_ptr<ash::script::Vm> Vm;
	std::unique_ptr<ash::dialogue::DialogueDatabase> Dialogue;
	std::unique_ptr<ash::dialogue::Session> Session;
	std::map<std::string, ash::script::Locals> RefLocals;    // by reference key (UAshReferenceComponent::Key)
	std::map<std::string, double> Globals;                    // lower case
	TSet<FName> ActivatingScripts;                            // scripts that mention OnActivate
	TMap<FString, uint64> HandleByKey;
	TMap<uint64, TWeakObjectPtr<UAshReferenceComponent>> RefByHandle;
	UPROPERTY() TMap<FString, TObjectPtr<UAshReferenceComponent>> OffstageRefs;  // by key
	// The first placement of every record, built on first use: base id -> cell, reference number, lock level.
	TMap<FString, TTuple<FString, int32, int32>> Placed;
	uint64 NextHandle = 2;                                    // 1 is the player
	TSet<uint64> PendingActivation, ActivationThisFrame, ActivationAsked;
	void DefaultActivate(UAshReferenceComponent* R);
	bool PickPockets(UAshReferenceComponent* R);
	FString LastPlayerCell;
	bool bCellChanged = false;
	// Spells (GetSpell / AddSpell / RemoveSpell): changes from the base record's NPCS list, by reference key; "player" for the player.
	TMap<FString, TSet<FString>> SpellsAdded, SpellsRemoved;
	TMap<FString, int32> Unimplemented;                       // function -> calls
	int32 Frames = 0, ObjectRuns = 0;
	friend struct FAshScriptCommands;
};
