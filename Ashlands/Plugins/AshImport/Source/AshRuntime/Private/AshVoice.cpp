#include "AshVoice.h"

#include "AshAmbience.h"
#include "AshMessages.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/esm/WorldRecords.h"
#include "Components/AudioComponent.h"
#include "Engine/GameInstance.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundWave.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshVoice, Log, All);

FString AshVoiceRelative(const FString& SoundPath)
{
	FString P = FPaths::SetExtension(SoundPath.Replace(TEXT("\\"), TEXT("/")), TEXT(""));
	if (P.EndsWith(TEXT("."))) P.LeftChopInline(1);
	FString Out;
	for (TCHAR C : P.ToLower())
	{
		if (C == TEXT('/')) Out.AppendChar(C);
		else if ((C >= TEXT('a') && C <= TEXT('z')) || (C >= TEXT('0') && C <= TEXT('9')) || C == TEXT('_')) Out.AppendChar(C);
		else Out.AppendChar(TEXT('_'));
	}
	while (Out.StartsWith(TEXT("/"))) Out.RightChopInline(1);
	return Out;
}

FString AshVoiceAsset(const FString& SoundPath)
{
	const FString Rel = AshVoiceRelative(SoundPath);
	return FString::Printf(TEXT("/Game/Morrowind/Sound/%s.%s"), *Rel, *FPaths::GetCleanFilename(Rel));
}

USoundBase* AshSoundAsset(const FString& SoundPath)
{
	if (SoundPath.IsEmpty()) return nullptr;
	if (USoundWave* W = LoadObject<USoundWave>(nullptr, *AshVoiceAsset(SoundPath), nullptr, LOAD_Quiet | LOAD_NoWarn)) return W;
	// ImportSound kept the extension in the name: "fx/foot/walkl_br_wav".
	FString P = SoundPath.Replace(TEXT("\\"), TEXT("/"));
	FString Safe;
	for (TCHAR C : P.ToLower())
		Safe.AppendChar(C == TEXT('/') || (C >= TEXT('a') && C <= TEXT('z')) || (C >= TEXT('0') && C <= TEXT('9')) || C == TEXT('_') ? C : TEXT('_'));
	const FString Name = FPaths::GetCleanFilename(Safe);
	return LoadObject<USoundWave>(nullptr, *FString::Printf(TEXT("/Game/Morrowind/Sound/%s.%s"), *Safe, *Name), nullptr, LOAD_Quiet | LOAD_NoWarn);
}

void UAshVoiceSubsystem::Say(UAshReferenceComponent* Speaker, const FString& SoundPath, const FString& Subtitle)
{
	const FString Key = Speaker ? Speaker->Key() : FString(TEXT("player"));
	FSpeech& S = Speaking.FindOrAdd(Key);
	if (S.Audio.IsValid()) S.Audio->Stop();
	S = FSpeech();
	USoundWave* Wave = SoundPath.IsEmpty() ? nullptr : LoadObject<USoundWave>(nullptr, *AshVoiceAsset(SoundPath), nullptr, LOAD_Quiet | LOAD_NoWarn);
	if (Wave && Speaker && Speaker->GetOwner())
		S.Audio = UGameplayStatics::SpawnSoundAttached(Wave, Speaker->GetOwner()->GetRootComponent(), NAME_None, FVector(0, 0, 120),
			EAttachLocation::KeepRelativeOffset, /*bStopWhenAttachedToDestroyed*/ true);
	else if (Wave)
		S.Audio = UGameplayStatics::SpawnSound2D(GetGameInstance(), Wave);
	// Silent fallback: about 15 characters a second, at least 1.5 s.
	S.bAudible = S.Audio.IsValid();
	S.EndTime = FPlatformTime::Seconds() + FMath::Max(1.5, Subtitle.Len() / 15.0);
	UE_LOG(LogAshVoice, Display, TEXT("Say %s: %s%s"), *Key, *SoundPath, Wave ? TEXT("") : TEXT(" (not imported: silent)"));
	if (!Subtitle.IsEmpty())
		if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>()) M->Show(Subtitle);
}

bool UAshVoiceSubsystem::SayDone(const UAshReferenceComponent* Speaker) const
{
	const FSpeech* S = Speaking.Find(Speaker ? Speaker->Key() : FString(TEXT("player")));
	if (!S) return true;
	if (S->bAudible) return !S->Audio.IsValid() || !S->Audio->IsPlaying();  // finished, or its component is gone
	return FPlatformTime::Seconds() >= S->EndTime;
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
	USoundWave* Wave = LoadObject<USoundWave>(nullptr, *AshVoiceAsset(FString(UTF8_TO_TCHAR(S->file.c_str()))), nullptr, LOAD_Quiet | LOAD_NoWarn);
	if (!Wave) return;
	const FString Key = EffectKey(Where, SoundId);
	const float Vol = Volume * float(S->volume) / 255.f;
	// A loop on an object (dock creaks, bubbling mud: their scripts ask every frame "is it playing, else start it") is
	// kept as long as it is wanted, and counts as playing whether or not it is near enough to be heard.
	if (bLoop && Where && Where->GetOwner())
	{
		if (const TWeakObjectPtr<UAudioComponent>* Old = Effects.Find(Key); Old && Old->IsValid()) return;
		if (UAudioComponent* Loop = AshAddLoopSound(Where->GetOwner(), Wave, Vol, Pitch, S->minRange, S->maxRange)) Effects.Add(Key, Loop);
		return;
	}
	if (const TWeakObjectPtr<UAudioComponent>* Old = Effects.Find(Key); Old && Old->IsValid() && (*Old)->IsPlaying())
		(*Old)->Stop();
	UAudioComponent* A = nullptr;
	if (Where && Where->GetOwner())
		A = UGameplayStatics::SpawnSoundAttached(Wave, Where->GetOwner()->GetRootComponent(), NAME_None, FVector::ZeroVector,
			EAttachLocation::KeepRelativeOffset, true, Vol, Pitch);
	else if (UWorld* W = GetGameInstance()->GetWorld())
		A = UGameplayStatics::SpawnSound2D(W, Wave, Vol, Pitch);
	if (!A) return;
	if (bLoop)
	{
		// Restart on finish: the wave asset is shared, so its own loop flag stays untouched.
		TWeakObjectPtr<UAudioComponent> Weak(A);
		A->OnAudioFinishedNative.AddLambda([Weak](UAudioComponent*) { if (Weak.IsValid()) Weak->Play(); });
	}
	Effects.Add(Key, A);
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
