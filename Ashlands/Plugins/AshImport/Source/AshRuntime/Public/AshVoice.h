// Spoken lines: script Say/SayDone and voiced dialogue (INFO SNAM), read from the player's files (AshSound.h). A line
// whose file is missing still "plays" silently for a time estimated from its text, so SayDone-driven scripts (the
// Census Office) keep moving.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"

#include "AshVoice.generated.h"

class UAudioComponent;
class UAshReferenceComponent;
class UAshSoundWave;
class USoundWave;
class SWidget;
class SVerticalBox;

UCLASS()
class ASHRUNTIME_API UAshVoiceSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()
public:
	// Speak at the speaker. Subtitle: shown under the view with the speaker's name until the voice ends, when not empty
	// (dialogue lines pass none: the window already shows the text).
	void Say(UAshReferenceComponent* Speaker, const FString& SoundPath, const FString& Subtitle);
	// The same for what people say unasked: the words are shown only near the player, and only if subtitles are on.
	void SayUnasked(UAshReferenceComponent* Speaker, const FString& SoundPath, const FString& Words);
	// "Name: words" for each line to be read now, the newest last.
	TArray<FString> Subtitles() const;
	// True once the speaker's last line has finished (or it never spoke).
	bool SayDone(const UAshReferenceComponent* Speaker) const;
	// How loud the speaker's voice is this moment, 0 to 1 against the loudest of the line; 0 when they are silent.
	float Loudness(const UAshReferenceComponent* Speaker) const;
	void StopAll();

	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAshVoiceSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickable() const override { return !IsTemplate(); }
	virtual ETickableTickType GetTickableTickType() const override { return IsTemplate() ? ETickableTickType::Never : ETickableTickType::Conditional; }

	// Sound effects by SOUN id (script PlaySound, PlaySound3D[VP], PlayLoopSound3D[VP], StopSound, GetSoundPlaying).
	// Where null: 2D. The record's volume scales Volume. A loop restarts when it ends until stopped.
	void PlayEffect(UAshReferenceComponent* Where, const FString& SoundId, float Volume = 1.f, float Pitch = 1.f, bool bLoop = false);
	// Weapons, blows and falls: a little higher or lower each time (ours; the original's data has one pitch for each).
	void PlayVaried(UAshReferenceComponent* Where, const FString& SoundId, float Volume = 1.f);
	// Animals: each has a voice of its own, and no two cries of it are quite alike (ours as well).
	static float CryPitch(const AActor* Of);
	float LastPitch() const { return VariedPitch; }  // (tests)
	void StopEffect(const UAshReferenceComponent* Where, const FString& SoundId);
	bool IsEffectPlaying(const UAshReferenceComponent* Where, const FString& SoundId) const;

private:
	struct FSpeech
	{
		TWeakObjectPtr<UAudioComponent> Audio;
		double EndTime = 0;  // platform seconds; for silent lines
		bool bAudible = false;
		TWeakObjectPtr<UAshSoundWave> Wave;
		double Began = 0;  // the world's real seconds
		TWeakObjectPtr<UAshReferenceComponent> Who;
		FString Name, Words;     // the subtitle; no words: none
		double ReadUntil = 0;    // platform seconds; for silent lines
		bool bUnasked = false;
		bool bAlive = false;     // the speaker lived when the line began
	};
	void ShowSubtitles();
	TArray<FString> Shown;       // what the overlay holds
	TSharedPtr<SWidget> Overlay;
	TSharedPtr<SVerticalBox> Lines;
	TMap<FString, FSpeech> Speaking;  // reference key
	TMap<FString, TWeakObjectPtr<UAudioComponent>> Effects;  // reference key + "|" + lower-case sound id
	float VariedPitch = 1.f;
};
