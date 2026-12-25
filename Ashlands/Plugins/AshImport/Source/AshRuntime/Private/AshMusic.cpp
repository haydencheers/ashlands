#include "AshMusic.h"
#include "AshOptions.h"

#include "AshCombatComponent.h"
#include "AshData.h"
#include "AshSound.h"

#include "Async/Async.h"
#include "Components/AudioComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshMusic, Log, All);

static TAutoConsoleVariable<float> CVarAshMusicVolume(TEXT("Ash.MusicVolume"), 0.4f, TEXT("Music volume (0: off)"));

void UAshMusicSubsystem::Deinitialize()
{
	Stop();
	if (Decoding.IsValid()) Decoding.Wait();
	Super::Deinitialize();
}

FString UAshMusicSubsystem::Pick(bool bInBattle) const
{
	const FString Dir = UAshDataSubsystem::DataDir() / TEXT("Music") / (bInBattle ? TEXT("Battle") : TEXT("Explore"));
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Dir / TEXT("*.mp3")), true, false);
	if (Files.Num() > 1) Files.RemoveAll([this](const FString& F) { return Current.EndsWith(F); });  // not the same again
	return Files.Num() ? Dir / Files[FMath::RandRange(0, Files.Num() - 1)] : FString();
}

void UAshMusicSubsystem::Stop()
{
	if (Player && Player->IsValidLowLevel()) Player->FadeOut(1.f, 0.f);
	Player = nullptr;
	Remaining = 0.f;
}

void UAshMusicSubsystem::Request(const FString& File)
{
	if (File.IsEmpty()) return;
	// One decode at a time: an unfinished one is waited for and thrown away (a fraction of a second, and rare).
	if (Decoding.IsValid()) Decoding.Wait();
	Stop();
	Current = File;
	Decoding = Async(EAsyncExecution::ThreadPool, [File]() { return AshDecodeMusic(File); });
}

void UAshMusicSubsystem::Play(const TSharedPtr<FAshPcm, ESPMode::ThreadSafe>& Pcm)
{
	UWorld* World = GetGameInstance()->GetWorld();
	if (!Pcm || !World)
	{
		Remaining = 30.f;  // an unreadable file: something else in a while
		return;
	}
	Wave = NewObject<UAshSoundWave>(this, NAME_None, RF_Transient);
	Wave->SetPcm(Pcm, false);
	Player = UGameplayStatics::SpawnSound2D(World, Wave, CVarAshMusicVolume.GetValueOnGameThread() * AshOptions::MusicVolume(), 1.f, 0.f, nullptr,
		/*bPersistAcrossLevelTransition*/ true, /*bAutoDestroy*/ false);
	Remaining = Pcm->Seconds() + 1.f;
	UE_LOG(LogAshMusic, Display, TEXT("Playing %s (%.0f s)"), *FPaths::GetCleanFilename(Current), Pcm->Seconds());
}

void UAshMusicSubsystem::Stream(const FString& RelativePath)
{
	const FString File = UAshDataSubsystem::DataDir() / TEXT("Music") / RelativePath.Replace(TEXT("\\"), TEXT("/"));
	if (!IFileManager::Get().FileExists(*File))
	{
		UE_LOG(LogAshMusic, Warning, TEXT("StreamMusic: no %s"), *RelativePath);
		return;
	}
	bScripted = true;
	Request(File);
}

void UAshMusicSubsystem::Tick(float DeltaTime)
{
	UWorld* World = GetGameInstance()->GetWorld();
	if (!World || !World->IsGameWorld() || !World->HasBegunPlay()) return;
	const float Volume = CVarAshMusicVolume.GetValueOnGameThread() * AshOptions::MusicVolume();
	if (Volume <= 0.f)
	{
		Stop();
		return;
	}
	if (Decoding.IsValid())
	{
		if (!Decoding.IsReady()) return;
		const TSharedPtr<FAshPcm, ESPMode::ThreadSafe> Pcm = Decoding.Get();
		Decoding = {};
		Play(Pcm);
		return;
	}
	bool bFight = bBattle;
	if ((CheckIn -= DeltaTime) <= 0.f)
	{
		CheckIn = 1.f;
		const APlayerController* PC = World->GetFirstPlayerController();
		const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		bFight = false;
		for (const UAshCombatComponent* C : UAshCombatComponent::All(World))
			bFight |= C->IsFighting() && C->GetTarget() == Pawn;
	}
	Remaining -= DeltaTime;
	const bool bSwitch = bFight != bBattle && !bScripted;
	bBattle = bFight;
	if (bSwitch || Remaining <= 0.f)
	{
		bScripted = false;
		Request(Pick(bBattle));
		if (!Decoding.IsValid()) Remaining = 30.f;  // no music installed
	}
}
