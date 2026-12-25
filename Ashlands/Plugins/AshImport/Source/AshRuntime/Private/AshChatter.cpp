#include "AshChatter.h"

#include "AshCombat.h"
#include "AshCombatComponent.h"
#include "AshDialogue.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "AshVoice.h"
#include "AshWanderComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

namespace
{
// GMST fGreetDistanceMultiplier: the AI record's "hello" times this is the greeting distance in original units.
constexpr float kGreetScale = 6.f * 1.4222f;  // and to centimetres
constexpr float kHearing = 2000.f;

struct FMind
{
	bool bGreeted = false, bFighting = false;
	float Health = -1.f, Quiet = 0.f;
};
TMap<FString, FMind> GMinds;
float GLookIn = 0.f;
}  // namespace

void AshChatter::Reset() { GMinds.Reset(); }

void AshChatter::Say(AActor* Who, const char* Topic)
{
	UAshReferenceComponent* R = Who ? Who->FindComponentByClass<UAshReferenceComponent>() : nullptr;
	UGameInstance* GI = Who && Who->GetWorld() ? Who->GetWorld()->GetGameInstance() : nullptr;
	if (!R || !GI || R->IsDisabled()) return;
	UAshDialogueSubsystem* Talk = GI->GetSubsystem<UAshDialogueSubsystem>();
	const UAshVoiceSubsystem* Voice = GI->GetSubsystem<UAshVoiceSubsystem>();
	FMind& Mind = GMinds.FindOrAdd(R->Key());
	if (!Talk || !Voice || Mind.Quiet > 0.f || !Voice->SayDone(R)) return;
	if (Talk->Bark(R, Topic)) Mind.Quiet = 4.f;
}

void AshChatter::Tick(UGameInstance* GI, float DeltaTime)
{
	if ((GLookIn -= DeltaTime) > 0.f) return;
	constexpr float Step = 0.25f;
	GLookIn = Step;
	UWorld* W = GI->GetWorld();
	APawn* Player = W ? UGameplayStatics::GetPlayerPawn(W, 0) : nullptr;
	const UAshScriptSubsystem* Sc = GI->GetSubsystem<UAshScriptSubsystem>();
	UAshCombatSubsystem* Cb = GI->GetSubsystem<UAshCombatSubsystem>();
	const UAshDialogueSubsystem* Talk = GI->GetSubsystem<UAshDialogueSubsystem>();
	if (!Player || !Sc || !Cb || !Talk || Sc->IsMenuMode() || Talk->IsOpen()) return;
	for (UAshCombatComponent* C : UAshCombatComponent::All(W))
	{
		AActor* A = C->GetOwner();
		UAshReferenceComponent* R = A ? A->FindComponentByClass<UAshReferenceComponent>() : nullptr;
		if (!R || C->IsDead() || R->IsDisabled() || !Sc->IsNpc(R)) continue;
		const float Dist = float(FVector::Dist(A->GetActorLocation(), Player->GetActorLocation()));
		if (Dist > kHearing) continue;
		FMind& Mind = GMinds.FindOrAdd(R->Key());
		Mind.Quiet -= Step;
		const float Health = C->GetStats().health;
		const bool bFighting = C->IsFighting();
		if (bFighting && !Mind.bFighting) Say(A, "Attack");
		else if (Mind.Health >= 0.f && Health < Mind.Health && FMath::FRand() < 0.4f) Say(A, "Hit");
		Mind.bFighting = bFighting;
		Mind.Health = Health;
		UAshWanderComponent* Walk = A->FindComponentByClass<UAshWanderComponent>();
		const float Greet = C->GetStats().ai.hello * kGreetScale;
		const bool bNear = !bFighting && Dist < FMath::Max(Greet, 150.f) && Cb->Notices(A);
		if (Walk) Walk->Watch = bNear ? Player : nullptr;
		if (bNear && !Mind.bGreeted && Greet > 0.f)
		{
			Say(A, "Hello");
			Mind.bGreeted = true;
		}
		else if (Dist > Greet * 2.f + 200.f)
			Mind.bGreeted = false;
		// Now and then someone within earshot says something to nobody in particular.
		if (!bFighting && !bNear && FMath::FRand() < 0.004f) Say(A, "Idle");
	}
}
