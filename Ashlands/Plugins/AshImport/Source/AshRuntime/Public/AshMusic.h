// Music (docs/features.md §16): the tracks in the player's own Music folder, played as they are. Explore tracks in
// random order, battle tracks while someone is fighting the player, whatever a script asks for with StreamMusic, and the
// pieces in Special for the title, a new level and death. mp3, ogg or wav; one fades into the next.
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
	virtual bool IsTickableWhenPaused() const override { return true; }  // it plays on in menus

	// A script's StreamMusic: a path below the Music folder, played once before the lists carry on.
	void Stream(const FString& RelativePath);
	void NewLevel();  // the piece for gaining a level, once
	const FString& Now() const { return Current; }  // the file playing, or about to

private:
	enum class EMoment : uint8 { None, Title, Level, Death };
	FString PieceFor(EMoment Of) const;
	void Enter(EMoment To);
	EMoment Moment = EMoment::None;
	void Request(const FString& File);
	void Play(const TSharedPtr<FAshPcm, ESPMode::ThreadSafe>& Pcm);
	void Stop();
	FString Pick(bool bBattle) const;

	UPROPERTY() TObjectPtr<UAudioComponent> Player;
	UPROPERTY() TObjectPtr<UAudioComponent> Leaving;  // still fading
	UPROPERTY() TObjectPtr<UAshSoundWave> Wave;
	TFuture<TSharedPtr<FAshPcm, ESPMode::ThreadSafe>> Decoding;
	FString Current;          // the file playing or wanted next
	FString Reading;          // the one being decoded
	float Remaining = 2.f;    // seconds of it left (at first: until the title screen has had time to come up)
	float CheckIn = 0.f;      // until the next look at whether a fight is on
	bool bBattle = false;
	bool bScripted = false;   // a StreamMusic track: a fight does not cut it off
};
