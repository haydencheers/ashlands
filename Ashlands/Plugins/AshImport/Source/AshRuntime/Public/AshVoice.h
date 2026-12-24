// Spoken lines: script Say/SayDone and voiced dialogue (INFO SNAM). Voice files are imported by the AshImport
// commandlet's -Voices pass to /Game/Morrowind/Sound/<path without extension, made safe> (AshVoiceAsset). A line
// whose file was not imported still "plays" silently for a time estimated from its text, so SayDone-driven
// scripts (the Census Office) keep moving.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include "AshVoice.generated.h"

class UAudioComponent;
class UAshReferenceComponent;
class USoundWave;

// "vo\Misc\CharGen Class1.wav" -> "/Game/Morrowind/Sound/vo/misc/chargen_class1.chargen_class1". Scripts name .wav
// where the install has .mp3 (O: every Say in the masters), so the extension is not part of the name.
ASHRUNTIME_API FString AshVoiceAsset(const FString& SoundPath);
// The package-relative part shared with the importer: "vo/misc/chargen_class1".
ASHRUNTIME_API FString AshVoiceRelative(const FString& SoundPath);
// A sound file as the records name it (SOUN FNAM, relative to Sound\), as converted by the importer: the voice pass's
// name, else ImportSound's ("<name>_wav"). Null if neither was converted. Sounds move to runtime in step 6.
class USoundBase;
ASHRUNTIME_API USoundBase* AshSoundAsset(const FString& SoundPath);

UCLASS()
class ASHRUNTIME_API UAshVoiceSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	// Speak at the speaker. Subtitle: shown as a message line when not empty (dialogue lines pass none: the window
	// already shows the text).
	void Say(UAshReferenceComponent* Speaker, const FString& SoundPath, const FString& Subtitle);
	// True once the speaker's last line has finished (or it never spoke).
	bool SayDone(const UAshReferenceComponent* Speaker) const;
	void StopAll();

	// Sound effects by SOUN id (script PlaySound, PlaySound3D[VP], PlayLoopSound3D[VP], StopSound, GetSoundPlaying).
	// Where null: 2D. The record's volume scales Volume. A loop restarts when it ends until stopped.
	void PlayEffect(UAshReferenceComponent* Where, const FString& SoundId, float Volume = 1.f, float Pitch = 1.f, bool bLoop = false);
	void StopEffect(const UAshReferenceComponent* Where, const FString& SoundId);
	bool IsEffectPlaying(const UAshReferenceComponent* Where, const FString& SoundId) const;

private:
	struct FSpeech
	{
		TWeakObjectPtr<UAudioComponent> Audio;
		double EndTime = 0;  // platform seconds; for silent lines
		bool bAudible = false;
	};
	TMap<FString, FSpeech> Speaking;  // reference key
	TMap<FString, TWeakObjectPtr<UAudioComponent>> Effects;  // reference key + "|" + lower-case sound id
};
