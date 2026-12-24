// Music (docs/features.md §16): the tracks in the player's own Music folder, played as they are. Explore tracks in
// random order, battle tracks while someone is fighting the player, and whatever a script asks for with StreamMusic.
// Tracks are decoded on a worker thread and follow the player from place to place.
#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"

#include "AshMusic.generated.h"

struct FAshPcm;
class UAshSoundWave;
class UAudioComponent;

UCLASS()
class ASHRUNTIME_API UAshMusicSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()
public:
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAshMusicSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickable() const override { return !IsTemplate(); }

	// A script's StreamMusic: a path below the Music folder, played once before the lists carry on.
	void Stream(const FString& RelativePath);

private:
	void Request(const FString& File);
	void Play(const TSharedPtr<FAshPcm, ESPMode::ThreadSafe>& Pcm);
	void Stop();
	FString Pick(bool bBattle) const;

	UPROPERTY() TObjectPtr<UAudioComponent> Player;
	UPROPERTY() TObjectPtr<UAshSoundWave> Wave;
	TFuture<TSharedPtr<FAshPcm, ESPMode::ThreadSafe>> Decoding;
	FString Current;          // the file playing or being decoded
	float Remaining = 0.f;    // seconds of it left
	float CheckIn = 0.f;      // until the next look at whether a fight is on
	bool bBattle = false;
	bool bScripted = false;   // a StreamMusic track: a fight does not cut it off
};
