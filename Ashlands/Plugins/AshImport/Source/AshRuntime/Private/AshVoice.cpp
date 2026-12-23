#include "AshVoice.h"

#include "AshMessages.h"
#include "AshReference.h"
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
