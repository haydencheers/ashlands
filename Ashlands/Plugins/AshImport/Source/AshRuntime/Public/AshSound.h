// Original sounds at runtime (docs/architecture.md §6 step 6): WAV and MP3 files from the player's data, decoded when
// first asked for and kept for the session. Each playback reads the shared samples with its own cursor, so any number
// of copies can play at once.
#pragma once

#include "CoreMinimal.h"
#include "Sound/SoundWaveProcedural.h"

#include <vector>

#include "AshSound.generated.h"

struct FAshPcm
{
	TArray<int16> Samples;  // interleaved
	int32 Channels = 1;
	int32 Rate = 22050;
	float Seconds() const { return float(Samples.Num()) / float(Channels * Rate); }
};

UCLASS()
class ASHRUNTIME_API UAshSoundWave : public USoundWaveProcedural
{
	GENERATED_BODY()
public:
	// bLoop: every playback starts over at the end until it is stopped.
	void SetPcm(const TSharedPtr<const FAshPcm, ESPMode::ThreadSafe>& InPcm, bool bLoop);
	// Length of one pass (Duration is "endless", as for every procedural wave).
	float Seconds() const { return Pcm ? Pcm->Seconds() : 0.f; }
	const FAshPcm* GetPcm() const { return Pcm.Get(); }
	// How loud it is at a moment, 0 to 1 against its own loudest (ash/audio/Loudness.h). Worked out when first asked for.
	float Loudness(float AtSeconds);
	virtual ISoundGeneratorPtr CreateSoundGenerator(const FSoundGeneratorInitParams& InParams) override;

private:
	TSharedPtr<const FAshPcm, ESPMode::ThreadSafe> Pcm;
	std::vector<float> Loud;
};

// How a sound fades between two distances in the data's units (ash/audio/Reach.h).
void AshShapeFalloff(struct FSoundAttenuationSettings& A, float Full, float Silent);

// Decodes a whole music file from disk (mp3, wav or ogg). Safe on a worker thread; null if it cannot be read.
TSharedPtr<FAshPcm, ESPMode::ThreadSafe> AshDecodeMusic(const FString& File);

// A sound file as the records name it (SOUN FNAM or a voice line, relative to Sound\). Null if it is missing.
ASHRUNTIME_API UAshSoundWave* AshSoundAsset(const UObject* Context, const FString& SoundPath, bool bLoop = false, float Volume = 1.f);
