#include "AshSoundGen.h"

#include "Components/SkeletalMeshComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshSound, Log, All);

USoundBase* UAshSoundGenComponent::SoundFor(EAshSoundGen Kind) const
{
	const int32 I = int32(Kind);
	return Sounds.IsValidIndex(I) ? Sounds[I].Get() : nullptr;
}

void UAshSoundGenNotify::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);
	if (!MeshComp || !MeshComp->GetWorld() || !MeshComp->GetWorld()->IsGameWorld()) return;
	const AActor* Owner = MeshComp->GetOwner();
	const UAshSoundGenComponent* Gen = Owner ? Owner->FindComponentByClass<UAshSoundGenComponent>() : nullptr;
	USoundBase* Sound = Gen ? Gen->SoundFor(Kind) : nullptr;
	if (!Sound) return;
	UGameplayStatics::PlaySoundAtLocation(MeshComp, Sound, MeshComp->GetComponentLocation(), Volume, Pitch);
	UE_LOG(LogAshSound, Verbose, TEXT("%s: %s"), *Owner->GetActorNameOrLabel(), *Sound->GetName());
}

FString UAshSoundGenNotify::GetNotifyName_Implementation() const
{
	return FString::Printf(TEXT("SoundGen %s"), *StaticEnum<EAshSoundGen>()->GetNameStringByValue(int64(Kind)));
}
