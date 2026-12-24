#include "AshAmbience.h"

#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "AshSound.h"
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
	FSoundAttenuationSettings& Att = C->AttenuationOverrides;
	Att.bAttenuate = true;
	Att.bSpatialize = true;
	Att.AttenuationShape = EAttenuationShape::Sphere;
	// Falls off quickly, then trails to silence: a dock is heard at the dock, not across the village (remaster, I).
	Att.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
	Att.dBAttenuationAtMax = -36.f;
	// The importer's guess (I): full volume within min x 50 cm, silent at max x 100 cm, clamped to 5-50 m.
	const float Inner = MaxRange > 0 ? MinRange * 50.f : 200.f;
	const float Outer = MaxRange > 0 ? FMath::Clamp(MaxRange * 100.f, 500.f, 5000.f) : 2500.f;
	Att.AttenuationShapeExtents = FVector(Inner, 0.f, 0.f);
	Att.FalloffDistance = FMath::Max(Outer - Inner, 100.f);
	// Plays again when it ends, for as long as it is in range.
	TWeakObjectPtr<UAudioComponent> Weak(C);
	C->OnAudioFinishedNative.AddLambda([Weak](UAudioComponent*) { if (Weak.IsValid() && Weak->ComponentHasTag(GAmbienceWanted)) Weak->Play(); });
	Owner->AddInstanceComponent(C);
	C->RegisterComponent();
	return C;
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
	for (TObjectIterator<UAudioComponent> It; It; ++It)
	{
		UAudioComponent* C = *It;
		if (C->GetWorld() != W || !C->IsRegistered() || !C->GetName().StartsWith(TEXT("LoopSound"))) continue;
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
