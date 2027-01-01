#include "AshSound.h"
#include "Misc/FileHelper.h"

#include "AshAssets.h"
#include "AshData.h"
#include "AshOptions.h"
#include "AshUnits.h"

#include "Interfaces/IAudioFormat.h"
#include "Decoders/VorbisAudioInfo.h"
#include "Engine/GameInstance.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundGenerator.h"
#if WITH_DR_LIBS_MP3
#include "dr_libs_mp3decoder.h"
#endif

#include "ash/audio/Loudness.h"
#include "ash/audio/Reach.h"
#include "ash/audio/Wav.h"
#include "ash/vfs/FileSystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshSoundFile, Log, All);

namespace
{
class FAshPcmGenerator : public ISoundGenerator
{
public:
	FAshPcmGenerator(const TSharedPtr<const FAshPcm, ESPMode::ThreadSafe>& InPcm, bool bInLoop, float StartTime) : Pcm(InPcm), bLoop(bInLoop)
	{
		const int32 Frames = Pcm->Samples.Num() / Pcm->Channels;
		int64 Frame = int64(FMath::Max(StartTime, 0.f) * Pcm->Rate);
		if (bLoop && Frames > 0) Frame %= Frames;
		At = int32(FMath::Min<int64>(Frame, Frames)) * Pcm->Channels;
	}
	virtual int32 GetNumChannels() const override { return Pcm->Channels; }
	virtual bool IsFinished() const override { return bDone; }
	virtual int32 OnGenerateAudio(float* Out, int32 NumSamples) override
	{
		const int32 Total = Pcm->Samples.Num();
		int32 Written = 0;
		while (Written < NumSamples && Total > 0)
		{
			if (At >= Total)
			{
				if (!bLoop) break;
				At = 0;
			}
			const int32 Run = FMath::Min(NumSamples - Written, Total - At);
			for (int32 I = 0; I < Run; ++I) Out[Written + I] = Pcm->Samples[At + I] / 32768.f;
			At += Run;
			Written += Run;
		}
		if (!bLoop && At >= Total) bDone = true;
		return Written;
	}

private:
	TSharedPtr<const FAshPcm, ESPMode::ThreadSafe> Pcm;
	int32 At = 0;
	bool bLoop = false;
	bool bDone = false;
};

bool AshDecodeMp3(const std::vector<uint8_t>& Bytes, FAshPcm& Out)
{
#if WITH_DR_LIBS_MP3
	FMP3Decoder Decoder;
	float Frame[1152 * 2];
	int32 At = 0;
	const int32 Size = int32(Bytes.size());
	while (At < Size)
	{
		FMP3Decoder::FFrameInfo Info;
		const int32 Decoded = Decoder.Decode(&Info, Frame, sizeof(Frame), Bytes.data() + At, Size - At);
		if (Info.NumFrameBytes <= 0) break;
		At += Info.NumFrameBytes;
		if (Decoded <= 0 || Info.NumChannels < 1 || Info.NumChannels > 2) continue;  // a tag or a broken frame
		Out.Channels = Info.NumChannels;
		Out.Rate = Info.SampleRate;
		for (int32 I = 0; I < Decoded * Info.NumChannels; ++I) Out.Samples.Add(int16(FMath::Clamp(Frame[I] * 32767.f, -32768.f, 32767.f)));
	}
	return Out.Samples.Num() > 0;
#else
	return false;
#endif
}
}  // namespace

void UAshSoundWave::SetPcm(const TSharedPtr<const FAshPcm, ESPMode::ThreadSafe>& InPcm, bool bLoop)
{
	Pcm = InPcm;
	bLooping = bLoop;
	NumChannels = Pcm->Channels;
	SetSampleRate(Pcm->Rate);
	Duration = bLoop ? float(INDEFINITELY_LOOPING_DURATION) : Pcm->Seconds();
}

float UAshSoundWave::Loudness(float AtSeconds)
{
	if (!Pcm || AtSeconds < 0.f) return 0.f;
	if (Loud.empty()) Loud = ash::audio::loudness(Pcm->Samples.GetData(), size_t(Pcm->Samples.Num()), Pcm->Channels, Pcm->Rate);
	const float F = AtSeconds * ash::audio::kLoudnessPerSecond;
	const size_t I = size_t(F);
	if (I >= Loud.size()) return 0.f;
	return FMath::Lerp(Loud[I], I + 1 < Loud.size() ? Loud[I + 1] : 0.f, F - float(I));
}

ISoundGeneratorPtr UAshSoundWave::CreateSoundGenerator(const FSoundGeneratorInitParams& InParams)
{
	if (!Pcm) return nullptr;
	return ISoundGeneratorPtr(new FAshPcmGenerator(Pcm, bLooping != 0, InParams.StartTime));
}

UAshSoundWave* UAshAssetSubsystem::Sound(const FString& SoundPath, bool bLoop, float Volume)
{
	if (SoundPath.IsEmpty()) return nullptr;
	const FString Path = TEXT("sound/") + SoundPath.Replace(TEXT("\\"), TEXT("/")).ToLower();
	const FString Key = FString::Printf(TEXT("%s|%d|%.3f"), *Path, bLoop ? 1 : 0, Volume);
	LastSeen.Add(TEXT("w|") + Key, FPlatformTime::Seconds());
	if (const TObjectPtr<UAshSoundWave>* Found = SoundWaves.Find(Key)) return *Found;
	SoundWaves.Add(Key, nullptr);
	TSharedPtr<const FAshPcm, ESPMode::ThreadSafe>& Pcm = SoundData.FindOrAdd(Path);
	if (!Pcm)
	{
		const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
		if (!Data || !Data->IsOwned()) return nullptr;
		// Scripts and dialogue name .wav where the install has .mp3, so the other extension is tried too.
		for (const FString& Try : {Path, FPaths::ChangeExtension(Path, TEXT("mp3")), FPaths::ChangeExtension(Path, TEXT("wav"))})
		{
			std::vector<uint8_t> Bytes;
			std::string Err;
			if (!Data->Files().read(std::string(TCHAR_TO_UTF8(*Try)), Bytes, Err)) continue;
			TSharedPtr<FAshPcm, ESPMode::ThreadSafe> New = MakeShared<FAshPcm, ESPMode::ThreadSafe>();
			if (Try.EndsWith(TEXT(".mp3")))
			{
				if (!AshDecodeMp3(Bytes, *New)) continue;
			}
			else
			{
				ash::audio::Pcm Wav;
				if (!ash::audio::parseWav(Bytes.data(), Bytes.size(), Wav, Err))
				{
					UE_LOG(LogAshSoundFile, Warning, TEXT("%s: %s"), *Try, UTF8_TO_TCHAR(Err.c_str()));
					continue;
				}
				New->Channels = Wav.channels;
				New->Rate = Wav.sampleRate;
				New->Samples.Append(Wav.samples.data(), int32(Wav.samples.size()));
			}
			UE_LOG(LogAshSoundFile, Verbose, TEXT("Decoded %s: %.2f s, %d Hz"), *Try, New->Seconds(), New->Rate);
			Pcm = New;
			break;
		}
		if (!Pcm)
		{
			UE_LOG(LogAshSoundFile, Warning, TEXT("Sound not found: %s"), *Path);
			return nullptr;
		}
	}
	FString Called = FPaths::GetBaseFilename(SoundPath);  // by its file, so that one can tell which it is
	for (TCHAR& Ch : Called) if (!FChar::IsAlnum(Ch)) Ch = TEXT('_');
	UAshSoundWave* Wave = NewObject<UAshSoundWave>(this, MakeUniqueObjectName(this, UAshSoundWave::StaticClass(), FName(*Called)), RF_Transient);
	Wave->SetPcm(Pcm, bLoop);
	Wave->Volume = Volume;
	Wave->SoundClassObject = AshOptions::SoundClass(AshOptions::SoundKind(SoundPath));
	if (const ash::esm::WorldDatabase* Db = Records())
	{
		const ash::audio::Reach R = ash::audio::reachOfFile(*Db, std::string(TCHAR_TO_UTF8(*SoundPath)));
		Wave->AttenuationSettings = Falloff(R.full, R.silent);
	}
	SoundWaves.Add(Key, Wave);
	return Wave;
}

// Falls off quickly and then trails to silence, as sound does: a dock is heard at the dock, not across the village (remaster, I).
void AshShapeFalloff(FSoundAttenuationSettings& A, float Full, float Silent)
{
	A.bAttenuate = true;
	A.bSpatialize = true;
	A.AttenuationShape = EAttenuationShape::Sphere;
	A.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
	A.FalloffMode = ENaturalSoundFalloffMode::Silent;
	A.dBAttenuationAtMax = -36.f;
	A.AttenuationShapeExtents = FVector(Full, 0.f, 0.f) * AshConvert::DefaultUnitScale;
	A.FalloffDistance = (Silent - Full) * AshConvert::DefaultUnitScale;
}

USoundAttenuation* UAshAssetSubsystem::Falloff(float Full, float Silent)
{
	TObjectPtr<USoundAttenuation>& A = SoundFalloffs.FindOrAdd(FIntPoint(FMath::RoundToInt(Full), FMath::RoundToInt(Silent)));
	if (!A)
	{
		A = NewObject<USoundAttenuation>(this);
		AshShapeFalloff(A->Attenuation, Full, Silent);
	}
	return A;
}

TSharedPtr<FAshPcm, ESPMode::ThreadSafe> AshDecodeMusic(const FString& File)
{
	TArray<uint8> Data;
	if (!FFileHelper::LoadFileToArray(Data, *File)) return nullptr;
	const std::vector<uint8_t> Bytes(Data.GetData(), Data.GetData() + Data.Num());
	TSharedPtr<FAshPcm, ESPMode::ThreadSafe> Pcm = MakeShared<FAshPcm, ESPMode::ThreadSafe>();
	const FString Kind = FPaths::GetExtension(File).ToLower();
	if (Kind == TEXT("mp3")) return AshDecodeMp3(Bytes, *Pcm) ? Pcm : nullptr;
	if (Kind == TEXT("wav"))
	{
		ash::audio::Pcm Wav;
		std::string Err;
		if (!ash::audio::parseWav(Bytes.data(), Bytes.size(), Wav, Err)) return nullptr;
		Pcm->Channels = Wav.channels;
		Pcm->Rate = Wav.sampleRate;
		Pcm->Samples.Append(Wav.samples.data(), int32(Wav.samples.size()));
		return Pcm;
	}
#if WITH_OGGVORBIS
	if (Kind == TEXT("ogg"))
	{
		FVorbisAudioInfo Ogg;
		FSoundQualityInfo Info = {};
		if (!Ogg.ReadCompressedInfo(Data.GetData(), uint32(Data.Num()), &Info) || Info.NumChannels < 1 || Info.NumChannels > 2) return nullptr;
		Pcm->Channels = int32(Info.NumChannels);
		Pcm->Rate = int32(Info.SampleRate);
		Pcm->Samples.SetNumZeroed(int32(Info.SampleDataSize / sizeof(int16)));
		Ogg.ExpandFile(reinterpret_cast<uint8*>(Pcm->Samples.GetData()), &Info);
		return Pcm->Samples.Num() ? Pcm : nullptr;
	}
#endif
	return nullptr;
}

UAshSoundWave* AshSoundAsset(const UObject* Context, const FString& SoundPath, bool bLoop, float Volume)
{
	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(Context);
	return Assets ? Assets->Sound(SoundPath, bLoop, Volume) : nullptr;
}
