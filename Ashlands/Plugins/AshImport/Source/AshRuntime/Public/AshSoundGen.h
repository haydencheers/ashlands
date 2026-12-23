// Sound events from animation text keys (docs/importer.md "Sounds and footsteps", spec/nif.md §12.1):
// "SoundGen: <kind>" keys become UAshSoundGenNotify on imported clips; the actor's UAshSoundGenComponent says
// which sound each kind plays for that actor (SNDG for creatures, boots weight class for NPCs).
#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Components/ActorComponent.h"
#include "Engine/DataAsset.h"
#include "AshSoundGen.generated.h"

class USoundBase;

// SNDG types (spec/esm.md §4.9).
UENUM()
enum class EAshSoundGen : uint8 { LeftFoot, RightFoot, SwimLeft, SwimRight, Moan, Roar, Scream, Land, Count UMETA(Hidden) };

UCLASS(ClassGroup = (Ashlands), meta = (BlueprintSpawnableComponent))
class ASHRUNTIME_API UAshSoundGenComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	// Indexed by EAshSoundGen; null entries are silent.
	UPROPERTY(EditAnywhere, Category = "Ash|Sound") TArray<TObjectPtr<USoundBase>> Sounds;
	USoundBase* SoundFor(EAshSoundGen Kind) const;
};

// The player's sounds (docs/importer.md "Player"), written by the importer to /Game/Morrowind/Sound/PlayerSounds.
UCLASS()
class ASHRUNTIME_API UAshSoundSet : public UDataAsset
{
	GENERATED_BODY()
public:
	// Indexed by EAshSoundGen, as on UAshSoundGenComponent.
	UPROPERTY(EditAnywhere, Category = "Ash|Sound") TArray<TObjectPtr<USoundBase>> Sounds;
	// Footsteps while wading, and the splash when falling into water.
	UPROPERTY(EditAnywhere, Category = "Ash|Sound") TObjectPtr<USoundBase> WadeLeft;
	UPROPERTY(EditAnywhere, Category = "Ash|Sound") TObjectPtr<USoundBase> WadeRight;
	UPROPERTY(EditAnywhere, Category = "Ash|Sound") TObjectPtr<USoundBase> Splash;
	USoundBase* SoundFor(EAshSoundGen Kind) const { return Sounds.IsValidIndex(int32(Kind)) ? Sounds[int32(Kind)].Get() : nullptr; }
};

UCLASS(meta = (DisplayName = "Ash SoundGen"))
class ASHRUNTIME_API UAshSoundGenNotify : public UAnimNotify
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category = "Ash|Sound") EAshSoundGen Kind = EAshSoundGen::LeftFoot;
	UPROPERTY(EditAnywhere, Category = "Ash|Sound") float Volume = 1.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Sound") float Pitch = 1.f;

	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;
};
