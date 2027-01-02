// Saved games (docs/features.md §17, A4). A save holds what has changed since a new game, never original data: the
// clock and weather, script variables and running scripts, journal and dialogue state, inventories, the character,
// crime, the state of changed references and where the player stands. Loading replaces all of that and then opens the
// saved place, which is built from the records as usual. Files are in Saved/SaveGames.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"

#include "AshSave.generated.h"

struct FAshSaveData;

// What a save file says about itself, for the menus.
struct FAshSaveInfo
{
	FString Slot, Who, Name, About;  // Who: the character's identity; About: "level 5 Dark Elf Warrior"
	FDateTime When, Stamp;           // UTC: when it was made, and the file's own time
	bool bAuto = false, bQuick = false;
	int32 Number = 0;                // of a save of one's own making: which of this character's it is, from 1
	FString Place;                   // and where
};

UCLASS()
class ASHRUNTIME_API UAshSaveSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()
public:
	static UAshSaveSubsystem* Get(const UObject* WorldContext);
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAshSaveSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickable() const override { return !IsTemplate(); }

	// Writes Saved/SaveGames/<Name>.ashsave. False (with the reason) in a menu or conversation, dead, or between places.
	bool Save(const FString& Name, FString* Why = nullptr);
	bool Load(const FString& Name, FString* Why = nullptr);
	// Back to the last checkpoint (on dying). False if there is none.
	bool Respawn();
	// The newest save of any kind, or empty.
	FString Latest() const;
	void QuickSave();
	void QuickLoad();
	void Autosave(const TCHAR* Reason);
	// The Escape menu: continue, save, load, new game, quit.
	void OpenMenu();
	// The title screen (shown once at a plain start) and the options window.
	void OpenTitle();
	// The world behind the title: Vivec in the morning, from the water, with the rock that hangs over it (AshExterior starts it there).
	bool WantsScenery() const;
	static const FVector SceneryAt;
	void OpenOptions(bool bFromTitle);
	void OpenPlugins(bool bFromTitle);
	void OpenEnhancements(bool bFromTitle);
	class SAshListWindow* OptionsWindow() const { return Options.Get(); }  // tests
	bool IsTitleOpen() const { return Title.IsValid() || Options.IsValid(); }
	bool IsAtTitle() const { return Title.IsValid() || (Options.IsValid() && bOptionsFromTitle); }  // not the options of a running game
	bool InCombat() const;
	void OpenLoadMenu();
	void OpenLoadPeople(int32 From = 0);  // the characters who have saves, by name; then the saves of the one chosen
	// One character's saves, newest first, from the given one on.
	void OpenLoadMenuOf(const FString& Who, int32 From, bool bDelete = false);  // bDelete: to throw one away
	// Every save, newest first; the same, of whoever is being played.
	TArray<FAshSaveInfo> Saves() const;
	TArray<FAshSaveInfo> MySaves() const;
	int32 People() const;  // how many characters have saves
	void OpenSaveMenu();
	void StartAnew(const FString& Map);  // NewGame, once its film is over
	void NewGame(const FString& Map = FString());  // Map: start there with the opening behind (test cases); empty: the prison ship

	// Called as a world is initialised, before its actors exist or begin play: puts a loaded game's state in place.
	void ApplyPending(UWorld* World);
	// True from Load until the loaded place is running: beginning play there must not start anything afresh.
	bool IsAwaited() const { return Pending.IsValid(); }  // chosen, its place not open yet
	bool IsLoading() const { return Pending.IsValid() || SettleFrames > 0; }

private:
	bool Capture(FAshSaveData& Out, FString* Why);
	void CaptureState(FAshSaveData& Out);
	bool Snapshot(TArray<uint8>& Bytes, FAshSaveData& Data, FString* Why);
	bool LoadBytes(const TArray<uint8>& Bytes, const FString& Name, FString* Why = nullptr);
	// Loads what the player chose; if it cannot be, says why and then does Else.
	void LoadOr(const FString& Slot, TFunction<void(UAshSaveSubsystem&)> Else);
	// Before the game under way is left: Go straight away when it has only just been saved, else once the player has said so.
	void AskBeforeLeaving(const FString& Heading, const FString& SaveFirst, const FString& Without, TFunction<void(UAshSaveSubsystem&)> Go);
	void Quit();
	void LeaveLoadMenu();  // back to where it was opened from: the title, or the box after a death
	FString NextSlot() const;  // for a new save here
	FString Folder() const;    // this character's
	FString FolderOf(const FString& Whose, const FString& Named) const;
	static bool IsTests(const FString& Named);
	void Tidy();
	mutable bool bTidied = false;
	bool Discard(const FString& Slot);
	void CloseEverything();
	bool CanSave(FString* Why) const;
	void Say(const FString& Text) const;
	static FString SaveDir();
	// The first of "<Base>", "<Base>2"... (or from "<Base>1") that no file has yet.
	static FString FreeName(const FString& Base, bool bFromOne);
	void Choose(const FString& Title, const TArray<FString>& Buttons, TFunction<void(UAshSaveSubsystem&, int32)> Then);

	FString Who;  // the identity of the character being played
	mutable TMap<FString, FAshSaveInfo> Read;  // files looked into, by slot; looked into again when their time changes
	static FString Path(const FString& Name);

	TSharedPtr<FAshSaveData> Pending;
	TSharedPtr<FAshSaveData> Pristine;  // the state before anything happened
	int32 SettleFrames = 0;
	TSharedPtr<class SAshTitleWindow> Title;
	TArray<int32> TitleActions;
public:
	void PickTitle(int32 Index);
	int32 TitleRowOf(int32 Action) const { return TitleActions.Find(Action); }  // 1: a new game
private:
	TSharedPtr<class SAshListWindow> Options;
	void PoseScenery();
	bool bTitleConsidered = false, bOptionsFromTitle = false;
	void CloseTitle();
	void CloseOptions();
	void FillOptions();
	void FillBindings();
	bool bBindingKeys = false, bBindingPad = false;
	bool bResetOptions = false;  // asked once whether to
	void FocusMenu(TSharedPtr<SWidget> Widget);  // none: back to the game
	float PlaySinceSave = 0.f;       // seconds of play since a file was written, for the timed autosave and the question before leaving
	int32 AutosavesFailed = 0;       // since the last that did not
	bool bFromCheckpoint = false;    // what is coming is from memory: the files are no nearer than before
	TArray<uint8> Checkpoint;       // the last save, load or arrival, as a save file's bytes
	bool bCheckpointDue = false;
	bool bArrived = false;          // a door arrival still owed its autosave
	float DoorSaveIn = -1.f;         // counting down after a door
	FDelegateHandle ArrivedHandle;
};
