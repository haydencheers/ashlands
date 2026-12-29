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
#include "ash/combat/Combat.h"

namespace
{
// GMST iGreetDistanceMultiplier (6): the AI record's "hello" times it is the greeting distance in original units.
// GMST fGreetDistanceReset (512): how far the player must go before being greeted again.
constexpr float kUnit = 1.32f;  // and to centimetres
// Remaster spacing so a full street is not a chorus (I): seconds between one person's unprompted lines, and between
// anybody's.
constexpr float kGreetAgain = 60.f, kGreetApart = 8.f, kIdleAgain = 60.f, kIdleApart = 20.f, kIdleRoll = 10.f;
constexpr float kHearing = 2000.f;

struct FMind
{
	bool bGreeted = false, bFighting = false, bFleeing = false;
	float Health = -1.f, Quiet = 0.f;
	float Greeting = 0.f, Muttering = 0.f;  // until the next of each may come
};
TMap<FString, FMind> GMinds;
float GLookIn = 0.f, GGreetIn = 0.f, GMutterIn = 0.f;
}  // namespace

void AshChatter::Reset()
{
	GMinds.Reset();
	GGreetIn = GMutterIn = 0.f;
}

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
	GGreetIn -= Step;
	GMutterIn -= Step;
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
		FMind* Known = GMinds.Find(R->Key());
		FMind& Mind = Known ? *Known : GMinds.Add(R->Key());
		if (!Known) Mind.Muttering = FMath::FRandRange(0.f, kIdleRoll);
		Mind.Quiet -= Step;
		Mind.Greeting -= Step;
		Mind.Muttering -= Step;
		const float Health = C->GetStats().health;
		const bool bFighting = C->IsFighting();
		const UAshVoiceSubsystem* Voice = GI->GetSubsystem<UAshVoiceSubsystem>();
		if (!C->IsFleeing()) Mind.bFleeing = false;
		if (C->IsFleeing())
		{
			// Once for each flight, as soon as they have finished what they were saying.
			if (!Mind.bFleeing && Mind.Quiet <= 0.f && Voice && Voice->SayDone(R)) { Mind.bFleeing = true; Say(A, "Flee"); }
		}
		else if (bFighting && !Mind.bFighting) Say(A, "Attack");
		else if (Mind.Health >= 0.f && Health < Mind.Health && FMath::FRand() < 0.4f) Say(A, "Hit");
		Mind.bFighting = bFighting;
		Mind.Health = Health;
		UAshWanderComponent* Walk = A->FindComponentByClass<UAshWanderComponent>();
		const float Greet = C->GetStats().ai.hello * 6.f * kUnit;
		const bool bNear = !bFighting && Dist < FMath::Max(Greet, 150.f) && Cb->Notices(A);
		if (Walk) Walk->Watch = bNear ? Player : nullptr;
		// Reached while somebody else has just spoken, or while at the end of a line of their own, they wait their turn: taken for greeted,
		// they stayed silent however long one stood there.
		if (bNear && !Mind.bGreeted && Greet > 0.f && (Mind.Greeting > 0.f || (GGreetIn <= 0.f && Mind.Quiet <= 0.f && Voice && Voice->SayDone(R))))
		{
			Mind.bGreeted = true;
			if (Mind.Greeting <= 0.f)
			{
				Say(A, "Hello");
				Mind.Greeting = kGreetAgain;
				GGreetIn = kGreetApart;
			}
		}
		else if (Dist > FMath::Max(512.f * kUnit, Greet + 200.f))
			Mind.bGreeted = false;
		// Now and then someone within earshot says something to nobody in particular (GMST fVoiceIdleOdds: per cent,
		// each time one has a mind to).
		if (!bFighting && !bNear && Mind.Muttering <= 0.f)
		{
			Mind.Muttering = kIdleRoll;
			if (GMutterIn <= 0.f && FMath::FRand() < 0.1f)
			{
				Say(A, "Idle");
				Mind.Muttering = kIdleAgain;
				GMutterIn = kIdleApart;
			}
		}
	}
}
