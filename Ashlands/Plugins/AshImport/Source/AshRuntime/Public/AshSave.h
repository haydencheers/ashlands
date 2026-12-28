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
	bool Load(const FString& Name);
	// Back to the last checkpoint (on dying). False if there is none.
	bool Respawn();
	// The newest save of any kind, or empty.
	FString Latest() const;
	void QuickSave();
	void QuickLoad();
	// The Escape menu: continue, save, load, new game, quit.
	void OpenMenu();
	// The title screen (shown once at a plain start) and the options window.
	void OpenTitle();
	void OpenOptions(bool bFromTitle);
	class SAshListWindow* OptionsWindow() const { return Options.Get(); }  // tests
	bool IsTitleOpen() const { return Title.IsValid() || Options.IsValid(); }
	void OpenLoadMenu();
	void OpenSaveMenu();
	void NewGame(const FString& Map = FString());  // Map: start there with the opening behind (test cases); empty: the prison ship

	// Called as a world is initialised, before its actors exist or begin play: puts a loaded game's state in place.
	void ApplyPending(UWorld* World);
	// True from Load until the loaded place is running: beginning play there must not start anything afresh.
	bool IsLoading() const { return Pending.IsValid() || SettleFrames > 0; }

private:
	bool Capture(FAshSaveData& Out, FString* Why);
	void CaptureState(FAshSaveData& Out);
	bool Snapshot(TArray<uint8>& Bytes, FAshSaveData& Data, FString* Why);
	bool LoadBytes(const TArray<uint8>& Bytes, const FString& Name);
	void CloseEverything();
	bool CanSave(FString* Why) const;
	bool InCombat() const;
	void Autosave(const TCHAR* Reason);
	void Say(const FString& Text) const;
	static FString SaveDir();
	static FString Path(const FString& Name);

	TSharedPtr<FAshSaveData> Pending;
	TSharedPtr<FAshSaveData> Pristine;  // the state before anything happened
	int32 SettleFrames = 0;
	TSharedPtr<class SAshTitleWindow> Title;
	TArray<int32> TitleActions;
public:
	void PickTitle(int32 Index);
private:
	TSharedPtr<class SAshListWindow> Options;
	bool bTitleConsidered = false, bOptionsFromTitle = false;
	void CloseTitle();
	void CloseOptions();
	void FillOptions();
	void FillBindings();
	bool bBindingKeys = false;
	void FocusMenu(TSharedPtr<SWidget> Widget);  // none: back to the game
	float PlaySinceSave = 0.f;       // seconds of play, for the timed autosave
	TArray<uint8> Checkpoint;       // the last save, load or arrival, as a save file's bytes
	bool bCheckpointDue = false;
	bool bArrived = false;          // a door arrival still owed its autosave
	float DoorSaveIn = -1.f;         // counting down after a door
	FDelegateHandle ArrivedHandle;
};
