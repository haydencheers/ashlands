// Ashlands plugins that add living things (docs/plugin-lively-world.md): more enemies in the wilds. The rules are in
// ash/lively; this puts them into the world. What a cell came up with is kept with the rolls of the game's own
// levelled lists (UAshReferenceState::Rolls), and each being is remembered by its reference key like any other. All of
// those keys begin with "lively:<plugin>:", which is how scripts are kept from seeing them and how a save is rid of them.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"

#include "ash/lively/Lively.h"

#include <array>
#include <memory>
#include <vector>

#include "AshLively.generated.h"

class AAshWorldStreamer;
class UAshReferenceComponent;

namespace AshLively
{
	inline const TCHAR* const Mark = TEXT("lively:");
	inline bool IsKey(const FString& Key) { return Key.StartsWith(Mark, ESearchCase::CaseSensitive); }
	// Whether what a save holds under this key is to be left out on loading: its plugin is switched off or gone.
	ASHRUNTIME_API bool IsStale(const UGameInstance* GI, const FString& Key);
	template <class T> void DropStale(const UGameInstance* GI, TMap<FString, T>& From)
	{
		for (auto It = From.CreateIterator(); It; ++It) if (IsStale(GI, It.Key())) It.RemoveCurrent();
	}
	inline void DropStale(const UGameInstance* GI, TSet<FString>& From)
	{
		for (auto It = From.CreateIterator(); It; ++It) if (IsStale(GI, *It)) It.RemoveCurrent();
	}
	inline void DropStale(const UGameInstance* GI, TArray<FString>& From) { From.RemoveAll([GI](const FString& K) { return IsStale(GI, K); }); }
}

UCLASS()
class ASHRUNTIME_API UAshLivelySubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()
public:
	static UAshLivelySubsystem* Get(const UObject* WorldContext);
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAshLivelySubsystem, STATGROUP_Tickables); }
	virtual bool IsTickable() const override { return !IsTemplate(); }

	bool IsInstalled();
	bool Has(const FString& PluginId);
	// Another game has been put in place: what is remembered here belongs to the last one.
	void Reset();
	// Plugins from this folder alone, or with an empty name the usual ones again (tests).
	void ReadFrom(const FString& Folder);
	// Those in the world now, nearest first.
	TArray<UAshReferenceComponent*> Here() const;
	int32 Kept() const;  // how many keys of theirs the game remembers
	void LogState();

private:
	struct FWanted
	{
		FString Key, Home;  // reference key; the cell part of it
		FIntPoint Cell;
		FString Creature;
		FVector At;         // Unreal
		float Yaw = 0.f, Distance = 0.f;
		int32 RefNum = 0;
		bool bDead = false;
	};
	bool Load();
	void Look(UWorld* W, AAshWorldStreamer& Streamer, const FVector& Eye, int32 Amount);
	bool RollOne(UWorld* W, const FVector& Eye, int32 Amount);
	void Bring(UWorld* W, AAshWorldStreamer& Streamer, const FWanted& Who);
	void SendAway();
	void Forget(const FString& Key);
	bool Seen(UWorld* W, const FVector& Eye, const FVector& At) const;
	bool Stands(UWorld* W, const FVector& Eye, float Clear, std::array<float, 3>& At) const;
	ash::lively::Rolled& RolledFor(const FString& Home);
	void Keep(const FString& Home);
	float Now() const;
	static FString KeyOf(const FString& Home, const ash::lively::Group& G, int32 I);
	static int32 NumberOf(const ash::lively::Group& G, int32 I);

	bool bLoaded = false;
	FString Only;
	TArray<std::shared_ptr<ash::lively::Plugin>> Plugins;
	std::vector<ash::lively::Circle> Quests;
	bool bQuests = false;
	TMap<FString, std::shared_ptr<ash::lively::Rolled>> Cells;  // read from Rolls when first needed, by "lively:<plugin>:<x>,<y>"
	TMap<FIntPoint, double> ReadySince;
	TMap<FString, TWeakObjectPtr<AActor>> Shown;  // by reference key
	TArray<FWanted> Coming;                        // nearest last
	struct FToRoll { FIntPoint Cell; int32 Plugin = 0, Group = -1; };  // Group: one to replace; else what is missing
	TArray<FToRoll> ToRoll;
	float LookIn = 0.f;
};
