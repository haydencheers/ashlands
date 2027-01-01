#include "AshAmbience.h"

#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "AshAssets.h"
#include "AshCells.h"
#include "AshPlayer.h"
#include "AshScripts.h"
#include "AshSound.h"
#include "AshUnits.h"
#include "Engine/GameInstance.h"
#include "Kismet/GameplayStatics.h"

#include "ash/audio/Reach.h"
#include "ash/esm/Ground.h"
#include "ash/esm/WorldDatabase.h"
#include "UObject/UObjectIterator.h"

namespace
{
const FName GAmbienceWanted(TEXT("AshWanted"));
}

UAudioComponent* AshAddLoopSound(AActor* Owner, USoundBase* Wave, float Volume, float Pitch, uint8 MinRange, uint8 MaxRange)
{
	if (!Owner || !Owner->GetRootComponent() || !Wave) return nullptr;
	UAudioComponent* C = NewObject<UAudioComponent>(Owner, MakeUniqueObjectName(Owner, UAudioComponent::StaticClass(), TEXT("LoopSound")));
	C->SetupAttachment(Owner->GetRootComponent());
	C->SetSound(Wave);
	C->VolumeMultiplier = Volume;
	C->PitchMultiplier = Pitch;
	C->bAutoActivate = false;
	C->bAutoDestroy = false;
	C->bOverrideAttenuation = true;
	if (const ash::esm::WorldDatabase* Db = FAshCellBuilder::Records())
	{
		const ash::audio::Reach R = ash::audio::reach(*Db, MinRange, MaxRange);
		AshShapeFalloff(C->AttenuationOverrides, R.full, R.silent);
	}
	// Plays again when it ends, for as long as it is in range.
	TWeakObjectPtr<UAudioComponent> Weak(C);
	C->OnAudioFinishedNative.AddLambda([Weak](UAudioComponent*) { if (Weak.IsValid() && Weak->ComponentHasTag(GAmbienceWanted)) Weak->Play(); });
	Owner->AddInstanceComponent(C);
	C->RegisterComponent();
	return C;
}

// The creaks of Dwemer halls: the data puts up to five in a hall and lets all of them go round for ever, which is a rattle.
// One at a time, the nearest or another in earshot, then 8 to 20 seconds of quiet (remaster rule, I).
void UAshAmbienceSubsystem::HearCreaks(const UWorld* W, const FVector& Ear)
{
	const double Now = W->GetTimeSeconds();
	if (Now < NextCreak && NextCreak - Now < 60.0) return;
	TArray<UAudioComponent*> Near;
	for (TObjectIterator<UAudioComponent> It; It; ++It)
	{
		if (It->GetWorld() != W || !It->IsRegistered() || !It->ComponentHasTag(TEXT("AshNowAndThen"))) continue;
		const FSoundAttenuationSettings& A = It->AttenuationOverrides;
		if (FVector::Dist(It->GetComponentLocation(), Ear) < A.AttenuationShapeExtents.X + A.FalloffDistance) Near.Add(*It);
	}
	if (Near.IsEmpty()) return;
	UAudioComponent* C = Near[FMath::RandHelper(Near.Num())];
	const UAshSoundWave* Wave = Cast<UAshSoundWave>(C->Sound);
	C->SetPitchMultiplier(FMath::FRandRange(0.93f, 1.07f));
	C->Play();
	++Creaks;
	NextCreak = Now + (Wave ? Wave->Seconds() : 2.f) + FMath::FRandRange(8.f, 20.f);
}

// Twenty-five torches in one tower, each at full strength and heard through the floors, were a roaring fire (the owner, Fort Moonmoth's prison).
void UAshAmbienceSubsystem::ShareOut(const UWorld* W, const FVector& Ear)
{
	struct FHeard { UAudioComponent* C; float Loud; };
	TMap<const USoundBase*, TArray<FHeard>> Same;
	for (auto It = Shares.CreateIterator(); It; ++It) if (!It.Key().IsValid()) It.RemoveCurrent();
	for (TObjectIterator<UAudioComponent> It; It; ++It)
	{
		UAudioComponent* C = *It;
		if (C->GetWorld() != W || !C->IsRegistered() || !C->Sound || !C->GetName().StartsWith(TEXT("LoopSound")) || C->ComponentHasTag(TEXT("AshNowAndThen"))) continue;
		FShare& S = Shares.FindOrAdd(C);
		if (!FMath::IsNearlyEqual(C->VolumeMultiplier, S.Set, 0.0005f)) { S.Own = C->VolumeMultiplier; S.Share = 1.f; }  // new, or a script has turned it
		const float Loud = S.Own * C->AttenuationOverrides.Evaluate(C->GetComponentTransform(), Ear);
		if (Loud > 0.001f) Same.FindOrAdd(C->Sound).Add({C, Loud});
		else S.Set = C->VolumeMultiplier;
	}
	Together.Reset();
	for (auto& [Sound, All] : Same)
	{
		All.Sort([](const FHeard& X, const FHeard& Y) { return X.Loud > Y.Loud; });
		int32 Rank = 0, Left = 0;
		float Most = 0.f, Sum = 0.f, After = 0.f;
		for (const FHeard& H : All) { Most = FMath::Max(Most, H.Loud); Sum += H.Loud * H.Loud; }
		for (const FHeard& H : All)
		{
			FShare& S = Shares.FindChecked(H.C);
			const float Share = ash::audio::shareOfMany(Rank++);
			Left += Share > 0.f ? 1 : 0;
			// Not at once where one hears it, but at once before it has begun.
			S.Share = H.C->IsPlaying() ? FMath::Lerp(S.Share, Share, 0.4f) : Share;
			S.Set = S.Own * S.Share;
			if (!FMath::IsNearlyEqual(H.C->VolumeMultiplier, S.Set, 0.0005f)) H.C->SetVolumeMultiplier(S.Set);
			S.Set = H.C->VolumeMultiplier;
			After += FMath::Square(H.Loud * S.Share);
		}
		Together.Add({Sound->GetName(), All.Num(), Left, FMath::Sqrt(Sum) / Most, FMath::Sqrt(After) / Most});
		if (All.Num() > 4) UE_LOG(LogTemp, Verbose, TEXT("%s: %d heard, %.2f together, now %.2f"), *Sound->GetName(), All.Num(), FMath::Sqrt(Sum) / Most, FMath::Sqrt(After) / Most);
	}
}

void UAshAmbienceSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if ((Timer -= DeltaTime) > 0.f) return;
	Timer = 0.25f;
	UWorld* W = GetWorld();
	const APlayerController* PC = W && W->IsGameWorld() ? W->GetFirstPlayerController() : nullptr;
	if (!PC) return;
	FVector Ear, Front, Right;
	PC->GetAudioListenerPosition(Ear, Front, Right);
	HearWater(PC, Ear);
	HearCreaks(W, Ear);
	ShareOut(W, Ear);
	for (TObjectIterator<UAudioComponent> It; It; ++It)
	{
		UAudioComponent* C = *It;
		if (C->GetWorld() != W || !C->IsRegistered() || !C->GetName().StartsWith(TEXT("LoopSound")) || C->ComponentHasTag(TEXT("AshNowAndThen"))) continue;
		if (C->bAutoActivate)  // take it over from the engine
		{
			C->bAutoActivate = false;
			C->Stop();
		}
		const FSoundAttenuationSettings& A = C->AttenuationOverrides;
		const float Range = float(A.AttenuationShapeExtents.X) + A.FalloffDistance;
		const float Distance = float(FVector::Dist(C->GetComponentLocation(), Ear));
		if (!C->IsPlaying() && Distance < Range)
		{
			C->ComponentTags.AddUnique(GAmbienceWanted);
			// From a random point, so copies of one sound do not creak in unison.
			const UAshSoundWave* Wave = Cast<UAshSoundWave>(C->Sound);
			C->FadeIn(0.5f, 1.f, Wave ? FMath::FRandRange(0.f, FMath::Max(Wave->Seconds() - 0.1f, 0.f)) : 0.f);
		}
		else if (C->IsPlaying() && Distance > Range + 200.f)
		{
			C->ComponentTags.Remove(GAmbienceWanted);
			C->Stop();
		}
	}
}

// One loop about the player, faded to a volume; made when first wanted.
void UAshAmbienceSubsystem::Around(TObjectPtr<UAudioComponent>& C, const char* SoundId, float Volume, float Pitch)
{
	if (!C)
	{
		if (Volume <= 0.f) return;
		const ash::esm::WorldDatabase* Db = FAshCellBuilder::Records();
		const ash::esm::SoundData* S = Db ? Db->findSound(SoundId) : nullptr;
		UAshSoundWave* Wave = S ? AshSoundAsset(this, FString(UTF8_TO_TCHAR(S->file.c_str())), true, S->volume / 255.f) : nullptr;
		C = Wave ? UGameplayStatics::CreateSound2D(this, Wave, 1.f, 1.f, 0.f, nullptr, false, false) : nullptr;
		if (!C) return;
	}
	C->SetPitchMultiplier(Pitch);
	if (Volume > 0.f && !C->IsPlaying()) C->FadeIn(0.5f, Volume);
	else if (Volume > 0.f) C->AdjustVolume(0.5f, Volume);
	else if (C->IsPlaying()) C->FadeOut(0.5f, 0.f);
}

// Water laps where it is near, and under it everything is water (spec/world.md §2; Morrowind.ini, [Water]).
void UAshAmbienceSubsystem::HearWater(const APlayerController* PC, const FVector& Ear)
{
	const AAshPlayerCharacter* Me = Cast<AAshPlayerCharacter>(PC->GetPawn());
	const ash::esm::WorldDatabase* Db = FAshCellBuilder::Records();
	if (!Me || !Db) return;
	const bool bOutdoors = FAshCellBuilder::IsExteriorUrl(GetWorld());
	bUnder = Me->IsCameraUnder();
	Water = 0.f;
	if (Me->HasWater())
	{
		const float Above = float(Ear.Z - Me->GetWaterLevel()) / AshConvert::DefaultUnitScale, Level = Me->GetWaterLevel() / AshConvert::DefaultUnitScale;
		if (!Ground) Ground = MakeShared<ash::esm::GroundQuery>();
		// Outdoors where the land lies lower than the water; a room with water has it everywhere below.
		const auto Wet = [&](float X, float Y)
		{
			if (!bOutdoors) return true;
			const FIntPoint Cell(FMath::FloorToInt(X / ash::esm::kCellSize), FMath::FloorToInt(Y / ash::esm::kCellSize));
			if (!Read.Contains(Cell))
			{
				if (Read.Num() > 16) { Read.Reset(); *Ground = ash::esm::GroundQuery(); }
				Read.Add(Cell);
				if (const ash::esm::MergedLand* L = Db->findLand(Cell.X, Cell.Y)) Ground->addLand(L->land);
			}
			const std::optional<float> Height = Ground->terrainHeight(X, Y);
			return !Height || *Height < Level;  // no land at all is the open sea
		};
		Water = ash::audio::nearWater(float(Ear.X) / AshConvert::DefaultUnitScale, -float(Ear.Y) / AshConvert::DefaultUnitScale, Above,
			FAshCellBuilder::IsUnderSky(GetWorld()) ? ash::audio::kNearWaterOutdoors : ash::audio::kNearWaterIndoors, Wet);
	}
	constexpr float kUnderVolume = 0.9f, kUnderPitch = 0.4f;  // NearWaterUnderwaterVolume; its frequency is 0.3, the least the engine plays is 0.4
	Around(NearWater, "Water Layer", bUnder ? kUnderVolume : Water, bUnder ? kUnderPitch : 1.f);
	Around(UnderWater, "Underwater", bUnder ? 1.f : 0.f, 1.f);
}
