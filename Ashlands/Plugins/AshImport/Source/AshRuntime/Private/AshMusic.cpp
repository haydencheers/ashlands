#include "AshMusic.h"
#include "AshFilm.h"
#include "AshOptions.h"

#include "AshCombat.h"
#include "AshCombatComponent.h"
#include "AshSave.h"
#include "AshData.h"
#include "AshMods.h"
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

namespace
{
const TCHAR* const MusicKinds[] = {TEXT("mp3"), TEXT("ogg"), TEXT("wav")};
constexpr float MusicFade = 2.f;  // seconds for one piece to give way to the next (remaster, I)
}  // namespace

void UAshMusicSubsystem::Deinitialize()
{
	Stop();
	if (Decoding.IsValid()) Decoding.Wait();
	Super::Deinitialize();
}

FString UAshMusicSubsystem::Pick(bool bInBattle) const
{
	// The game's pieces and those of mods together; one of the same name takes the other's place.
	TMap<FString, FString> ByName;
	for (const FString& Layer : AshMods::Layers())
	{
		const FString Dir = AshMods::Within(Layer, FString(TEXT("Music/")) + (bInBattle ? TEXT("Battle") : TEXT("Explore")));
		if (Dir.IsEmpty()) continue;
		for (const TCHAR* Kind : MusicKinds)
		{
			TArray<FString> Some;
			IFileManager::Get().FindFiles(Some, *(Dir / TEXT("*.") + Kind), true, false);
			for (const FString& F : Some) ByName.Add(F.ToLower(), Dir / F);
		}
	}
	TArray<FString> Files;
	ByName.GenerateValueArray(Files);
	if (Files.Num() > 1) Files.Remove(Current);  // not the same again
	return Files.Num() ? Files[FMath::RandRange(0, Files.Num() - 1)] : FString();
}

// The piece for a moment, from Music/Special by the original's names; empty when the player has none.
FString UAshMusicSubsystem::PieceFor(EMoment Of) const
{
	const TCHAR* Name = Of == EMoment::Title ? TEXT("Morrowind Title") : Of == EMoment::Level ? TEXT("MW_Triumph") : Of == EMoment::Death ? TEXT("MW_Death") : nullptr;
	if (!Name) return FString();
	for (const TCHAR* Kind : MusicKinds)
	{
		const FString Piece = FString(TEXT("Music/Special/")) + Name + TEXT(".") + Kind;
		// The main menu stays as it is, whatever a mod brings.
		if (const FString File = Of == EMoment::Title ? AshMods::Within(UAshDataSubsystem::DataDir(), Piece) : AshMods::Topmost(Piece); !File.IsEmpty()) return File;
	}
	return FString();
}

void UAshMusicSubsystem::Enter(EMoment To)
{
	if (To == Moment) return;
	const bool bBack = To == EMoment::None && Moment != EMoment::None;
	Moment = To;
	if (To != EMoment::None)
	{
		bScripted = false;
		if (const FString File = PieceFor(To); !File.IsEmpty()) Request(File);
	}
	else if (bBack)  // on with the lists
	{
		Remaining = 0.f;
		Request(Pick(bBattle = false));
	}
}

void UAshMusicSubsystem::NewLevel()
{
	if (Moment == EMoment::None) Enter(EMoment::Level);
}

void UAshMusicSubsystem::Stop()
{
	if (Player && Player->IsValidLowLevel()) Player->FadeOut(MusicFade, 0.f);
	if (Player) Leaving = Player;
	Player = nullptr;
	Remaining = 0.f;
}

void UAshMusicSubsystem::Request(const FString& File)
{
	if (File.IsEmpty()) return;
	Current = File;  // what plays goes on until this one can take over
	// One decode at a time: what an unfinished one brings is thrown away when it is no longer wanted (Tick).
	if (Decoding.IsValid()) return;
	Reading = File;
	Decoding = Async(EAsyncExecution::ThreadPool, [File]() { return AshDecodeMusic(File); });
}

void UAshMusicSubsystem::Play(const TSharedPtr<FAshPcm, ESPMode::ThreadSafe>& Pcm)
{
	Stop();
	UWorld* World = GetGameInstance()->GetWorld();
	if (!Pcm || !World)
	{
		Remaining = 30.f;  // an unreadable file: something else in a while
		return;
	}
	Wave = NewObject<UAshSoundWave>(this, NAME_None, RF_Transient);
	Wave->SetPcm(Pcm, false);
	Wave->SoundClassObject = AshOptions::SoundClass(EAshSound::Music);
	Player = UGameplayStatics::CreateSound2D(World, Wave, CVarAshMusicVolume.GetValueOnGameThread(), 1.f, 0.f, nullptr,
		/*bPersistAcrossLevelTransition*/ true, /*bAutoDestroy*/ false);
	if (Player) Player->FadeIn(MusicFade, 1.f);  // over the end of the last one
	Remaining = Pcm->Seconds() + 1.f;
	UE_LOG(LogAshMusic, Display, TEXT("Playing %s (%.0f s)"), *FPaths::GetCleanFilename(Current), Pcm->Seconds());
}

void UAshMusicSubsystem::Stream(const FString& RelativePath)
{
	const FString File = AshMods::Topmost(TEXT("Music/") + RelativePath);
	if (File.IsEmpty())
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
	if (Player) Player->SetPaused(AshFilm::HasSound());
	if (AshFilm::HasSound()) return;  // it has music of its own
	if (Volume <= 0.f)
	{
		Stop();
		return;
	}
	// The title screen and death have pieces of their own, for as long as they last; a new level has one, played once.
	const UAshSaveSubsystem* Saves = GetGameInstance()->GetSubsystem<UAshSaveSubsystem>();
	const UAshCombatSubsystem* Fights = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
	if (AshFilm::Playing() || (Saves && Saves->IsAtTitle())) Enter(EMoment::Title);
	else if (Fights && Fights->IsPlayerDead()) Enter(EMoment::Death);
	else if (Moment != EMoment::Level) Enter(EMoment::None);
	if (Decoding.IsValid())
	{
		if (!Decoding.IsReady()) return;
		const TSharedPtr<FAshPcm, ESPMode::ThreadSafe> Pcm = Decoding.Get();
		Decoding = {};
		if (Reading != Current) { Request(Current); return; }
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
	if (Moment != EMoment::None)
	{
		bBattle = bFight;
		if (Remaining > 0.f && !(Moment == EMoment::Level && bFight)) return;
		if (Moment == EMoment::Title && !PieceFor(Moment).IsEmpty()) { Request(PieceFor(Moment)); return; }
		if (Moment == EMoment::Death) { Remaining = 1.f; return; }  // silence after it
		Moment = EMoment::None;
		Remaining = 0.f;
	}
	const bool bSwitch = bFight != bBattle && !bScripted;
	bBattle = bFight;
	if (bSwitch || Remaining <= 0.f)
	{
		bScripted = false;
		Request(Pick(bBattle));
		if (!Decoding.IsValid()) Remaining = 30.f;  // no music installed
	}
}
