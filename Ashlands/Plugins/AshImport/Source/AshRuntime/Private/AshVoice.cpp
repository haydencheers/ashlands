#include "AshVoice.h"

#include "AshAmbience.h"
#include "AshAssets.h"
#include "AshCombatComponent.h"
#include "AshOptions.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "AshSound.h"
#include "ash/audio/Reach.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/esm/WorldRecords.h"
#include "Components/AudioComponent.h"
#include "Engine/GameInstance.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundWave.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshVoice, Log, All);

// The voice of somebody in the world is held while the game stands still, and the mouth with it: by the clock on the wall it was done before
// the voice was (the owner, 30 December). One that comes from nowhere goes on.
static double SpeechClock(const UWorld* World, const UAshReferenceComponent* Speaker) { return !World ? 0.0 : Speaker ? World->GetAudioTimeSeconds() : World->GetRealTimeSeconds(); }

void UAshVoiceSubsystem::Say(UAshReferenceComponent* Speaker, const FString& SoundPath, const FString& Subtitle)
{
	const FString Key = Speaker ? Speaker->Key() : FString(TEXT("player"));
	FSpeech& S = Speaking.FindOrAdd(Key);
	if (S.Audio.IsValid()) S.Audio->Stop();
	S = FSpeech();
	UAshSoundWave* Wave = AshSoundAsset(this, SoundPath);
	const UWorld* World = GetGameInstance()->GetWorld();
	S.Wave = Wave;
	S.Began = SpeechClock(World, Speaker);
	if (Wave && Speaker && Speaker->GetOwner())
		S.Audio = UGameplayStatics::SpawnSoundAttached(Wave, Speaker->GetOwner()->GetRootComponent(), NAME_None, FVector(0, 0, 120),
			EAttachLocation::KeepRelativeOffset, /*bStopWhenAttachedToDestroyed*/ true);
	else if (Wave)
		S.Audio = UGameplayStatics::SpawnSound2D(GetGameInstance(), Wave);
	// Silent fallback: about 15 characters a second, at least 1.5 s.
	S.bAudible = S.Audio.IsValid() && AshOptions::VoiceVolume() > 0.f;  // the volume itself is in the sound's class
	S.EndTime = S.ReadUntil = FPlatformTime::Seconds() + FMath::Max(1.5, Subtitle.Len() / 15.0);
	S.Who = Speaker;
	S.Words = Subtitle;
	const UAshCombatComponent* Body = Speaker && Speaker->GetOwner() ? Speaker->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
	S.bAlive = Body && !Body->IsDead();
	const UAshScriptSubsystem* Scripts = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (const ash::esm::BaseObject* B = Speaker && Scripts && Scripts->World() ? Scripts->World()->findBase(TCHAR_TO_UTF8(*Speaker->BaseId.ToString())) : nullptr)
		if (B->actor) S.Name = UTF8_TO_TCHAR(B->name.c_str());
	UE_LOG(LogAshVoice, Display, TEXT("Say %s: %s%s"), *Key, *SoundPath, Wave ? TEXT("") : TEXT(" (missing: silent)"));
}

bool UAshVoiceSubsystem::SayDone(const UAshReferenceComponent* Speaker) const
{
	const FSpeech* S = Speaking.Find(Speaker ? Speaker->Key() : FString(TEXT("player")));
	if (!S) return true;
	if (S->bAudible) return !S->Audio.IsValid() || !S->Audio->IsPlaying();  // finished, or its component is gone
	return FPlatformTime::Seconds() >= S->EndTime;
}

float UAshVoiceSubsystem::Loudness(const UAshReferenceComponent* Speaker) const
{
	const FSpeech* S = Speaking.Find(Speaker ? Speaker->Key() : FString(TEXT("player")));
	const UWorld* World = GetGameInstance()->GetWorld();
	if (!S || !World || !S->Wave.IsValid() || (S->bAudible && !(S->Audio.IsValid() && S->Audio->IsPlaying()))) return 0.f;
	return S->Wave->Loudness(float(SpeechClock(World, Speaker) - S->Began));
}

void UAshVoiceSubsystem::StopAll()
{
	for (auto& [Key, S] : Speaking)
		if (S.Audio.IsValid()) S.Audio->Stop();
	Speaking.Reset();
}

namespace
{
FString EffectKey(const UAshReferenceComponent* Where, const FString& SoundId)
{
	return (Where ? Where->Key() : FString(TEXT("2d"))) + TEXT("|") + SoundId.ToLower();
}
}

void UAshVoiceSubsystem::PlayEffect(UAshReferenceComponent* Where, const FString& SoundId, float Volume, float Pitch, bool bLoop)
{
	const UAshScriptSubsystem* Scripts = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	const ash::esm::WorldDatabase* Db = Scripts ? Scripts->World() : nullptr;
	const ash::esm::SoundData* S = Db ? Db->findSound(TCHAR_TO_UTF8(*SoundId)) : nullptr;
	if (!S) return;
	const bool bNowAndThen = bLoop && (SoundId.Equals(TEXT("Ambient Factory Ruins"), ESearchCase::IgnoreCase) || SoundId.Equals(TEXT("Boat Creak"), ESearchCase::IgnoreCase) || SoundId.Equals(TEXT("Haunted"), ESearchCase::IgnoreCase)
		|| SoundId.Equals(TEXT("Spirit Ambient Voices"), ESearchCase::IgnoreCase));
	USoundWave* Wave = AshSoundAsset(this, FString(UTF8_TO_TCHAR(S->file.c_str())), bLoop && !bNowAndThen);
	if (!Wave) return;
	const FString Key = EffectKey(Where, SoundId);
	const float Vol = Volume * float(S->volume) / 255.f;
	// A loop on an object (dock creaks, bubbling mud: their scripts ask every frame "is it playing, else start it") is
	// kept as long as it is wanted, and counts as playing whether or not it is near enough to be heard.
	if (bLoop && Where && Where->GetOwner())
	{
		if (const TWeakObjectPtr<UAudioComponent>* Old = Effects.Find(Key); Old && Old->IsValid()) return;
		if (UAudioComponent* Loop = AshAddLoopSound(Where->GetOwner(), Wave, Vol, Pitch, S->minRange, S->maxRange))
		{
			if (bNowAndThen) Loop->ComponentTags.Add(TEXT("AshNowAndThen"));
			Effects.Add(Key, Loop);
		}
		return;
	}
	if (const TWeakObjectPtr<UAudioComponent>* Old = Effects.Find(Key); Old && Old->IsValid() && (*Old)->IsPlaying())
		(*Old)->Stop();
	const ash::audio::Reach R = ash::audio::reach(*Db, S->minRange, S->maxRange);  // by the record: some files are in two
	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(this);
	USoundAttenuation* Fades = Assets ? Assets->Falloff(R.full, R.silent) : nullptr;
	UAudioComponent* A = nullptr;
	if (Where && Where->GetOwner())
		A = UGameplayStatics::SpawnSoundAttached(Wave, Where->GetOwner()->GetRootComponent(), NAME_None, FVector::ZeroVector,
			EAttachLocation::KeepRelativeOffset, true, Vol, Pitch, 0.f, Fades);
	else if (UWorld* W = GetGameInstance()->GetWorld())
		A = UGameplayStatics::SpawnSound2D(W, Wave, Vol, Pitch);
	if (!A) return;
	if (bLoop)
	{
		// The wave itself loops; only the handle is needed to stop it.
	}
	Effects.Add(Key, A);
}

void UAshVoiceSubsystem::PlayVaried(UAshReferenceComponent* Where, const FString& SoundId, float Volume)
{
	VariedPitch = FMath::FRandRange(0.92f, 1.08f);
	PlayEffect(Where, SoundId, Volume * FMath::FRandRange(0.85f, 1.f), VariedPitch);
}

float UAshVoiceSubsystem::CryPitch(const AActor* Of)
{
	const UAshReferenceComponent* R = Of ? Of->FindComponentByClass<UAshReferenceComponent>() : nullptr;
	const float Own = R ? float(FCrc::StrCrc32(*R->Key()) % 1000) / 999.f : 0.5f;  // the same whenever it is met
	return FMath::Lerp(0.92f, 1.08f, Own) * FMath::FRandRange(0.97f, 1.03f);
}

void UAshVoiceSubsystem::StopEffect(const UAshReferenceComponent* Where, const FString& SoundId)
{
	if (TWeakObjectPtr<UAudioComponent>* A = Effects.Find(EffectKey(Where, SoundId)))
	{
		if (A->IsValid())
		{
			(*A)->OnAudioFinishedNative.Clear();
			(*A)->Stop();
			if ((*A)->GetName().StartsWith(TEXT("LoopSound"))) (*A)->DestroyComponent();
		}
		Effects.Remove(EffectKey(Where, SoundId));
	}
}

bool UAshVoiceSubsystem::IsEffectPlaying(const UAshReferenceComponent* Where, const FString& SoundId) const
{
	const TWeakObjectPtr<UAudioComponent>* A = Effects.Find(EffectKey(Where, SoundId));
	return A && A->IsValid() && ((*A)->IsPlaying() || (*A)->GetName().StartsWith(TEXT("LoopSound")));
}
