#include "AshSoundGen.h"

#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "UObject/UObjectIterator.h"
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
	UGameplayStatics::PlaySoundAtLocation(MeshComp, Sound, MeshComp->GetComponentLocation(), Volume, Pitch * FMath::FRandRange(0.93f, 1.07f));
	UE_LOG(LogAshSound, Verbose, TEXT("%s: %s"), *Owner->GetActorNameOrLabel(), *Sound->GetName());
}

FString UAshSoundGenNotify::GetNotifyName_Implementation() const
{
	return FString::Printf(TEXT("SoundGen %s"), *StaticEnum<EAshSoundGen>()->GetNameStringByValue(int64(Kind)));
}

// Ash.Sounds [radiusCm]: list audio components playing near the player (default 20 m).
static FAutoConsoleCommand GAshSoundsCommand(
	TEXT("Ash.Sounds"), TEXT("Ash.Sounds [radiusCm]: list playing sounds near the player"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
		const float Radius = A.Num() >= 1 ? FCString::Atof(*A[0]) : 2000.f;
		for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
		{
			UWorld* W = Ctx.World();
			if (!W || !W->IsGameWorld()) continue;
			const APlayerController* PC = W->GetFirstPlayerController();
			const APawn* P = PC ? PC->GetPawn() : nullptr;
			if (!P) continue;
			int32 N = 0, Playing = 0;
			for (TObjectIterator<UAudioComponent> It; It; ++It)
			{
				if (It->GetWorld() != W || !It->GetSound()) continue;
				++N;
				const float D = float(FVector::Dist(It->GetComponentLocation(), P->GetActorLocation()));
				if (D > Radius || !It->IsPlaying()) continue;
				++Playing;
				UE_LOG(LogAshSound, Display, TEXT("  %s on %s at %.0f cm, volume %.2f"), *It->GetSound()->GetName(), *GetNameSafe(It->GetOwner()), D, It->VolumeMultiplier);
			}
			UE_LOG(LogAshSound, Display, TEXT("%d of %d audio components playing within %.0f cm"), Playing, N, Radius);
			return;
		}
	}));
