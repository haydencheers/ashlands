#include "AshAid.h"

#include "AshChatter.h"
#include "AshCombat.h"
#include "AshCombatComponent.h"
#include "AshDialogue.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "AshWanderComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

#include "ash/combat/Combat.h"
#include "ash/esm/WorldDatabase.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshAid, Log, All);

namespace
{
constexpr double kAidReach = 1500.0;     // cm: how far off one hears of a fight
constexpr int32 kAidMost = 3;            // helpers against one attacker
float GAidIn = 0.f;

struct FHelper
{
	TWeakObjectPtr<UAshCombatComponent> Who;
	FVector From = FVector::ZeroVector;  // where they stood: they walk back
	TWeakObjectPtr<UAshCombatComponent> Foe;
};
TArray<FHelper> GHelpers;
TArray<TPair<TWeakObjectPtr<UAshCombatComponent>, TWeakObjectPtr<UAshCombatComponent>>> GGaveUp;  // who, on whom: once is enough

const ash::esm::BaseObject* AidRecord(const ash::esm::WorldDatabase& D, const AActor* A)
{
	const UAshReferenceComponent* R = A ? A->FindComponentByClass<UAshReferenceComponent>() : nullptr;
	return R ? D.findBase(TCHAR_TO_UTF8(*R->BaseId.ToString())) : nullptr;
}
std::string AidFaction(const ash::esm::WorldDatabase& D, const AActor* A)
{
	const ash::esm::BaseObject* B = AidRecord(D, A);
	return B && B->actor ? ash::esm::toLowerAscii(B->actor->faction) : std::string();
}
// Whoever goes with the player, by order, by spell or by being called.
bool AidPlayersOwn(const AActor* A, const AActor* Player)
{
	if (const UAshCombatSubsystem* Cb = A ? UAshCombatSubsystem::Get(A) : nullptr; Cb && Cb->IsArresting(A)) return false;  // he follows, but to arrest them
	const UAshReferenceComponent* R = A ? A->FindComponentByClass<UAshReferenceComponent>() : nullptr;
	const UAshWanderComponent* W = A ? A->FindComponentByClass<UAshWanderComponent>() : nullptr;
	return A == Player || (R && R->Cell == TEXT("summon")) || (W && W->Follows(Player));
}
}  // namespace

void AshAid::Tick(UGameInstance* GI, float DeltaTime)
{
	if ((GAidIn -= DeltaTime) > 0.f) return;
	GAidIn = 0.5f;
	UWorld* W = GI ? GI->GetWorld() : nullptr;
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	APawn* Player = PC ? PC->GetPawn() : nullptr;
	const UAshScriptSubsystem* Sc = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	const ash::esm::WorldDatabase* D = Sc ? Sc->World() : nullptr;
	UAshCombatSubsystem* Cb = GI ? GI->GetSubsystem<UAshCombatSubsystem>() : nullptr;
	UAshDialogueSubsystem* Talk = GI ? GI->GetSubsystem<UAshDialogueSubsystem>() : nullptr;
	if (!Player || !D || !Cb || !Talk || Sc->IsMenuMode()) return;

	// The fight is over: back to where they stood.
	for (int32 I = GHelpers.Num() - 1; I >= 0; --I)
	{
		UAshCombatComponent* H = GHelpers[I].Who.Get();
		if (H && H->GetWorld() == W && !H->IsDead() && H->IsFighting()) continue;
		if (H && H->GetWorld() == W && !H->IsDead() && FVector::Dist2D(H->GetOwner()->GetActorLocation(), GHelpers[I].From) > 300.f)
			if (UAshWanderComponent* Wc = H->GetOwner()->FindComponentByClass<UAshWanderComponent>()) Wc->WalkBack(GHelpers[I].From);
		if (H && GHelpers[I].Foe.IsValid() && !GHelpers[I].Foe->IsDead()) GGaveUp.AddUnique({GHelpers[I].Who, GHelpers[I].Foe});
		GHelpers.RemoveAt(I);
	}
	GGaveUp.RemoveAll([](const auto& P) { return !P.Key.IsValid() || !P.Value.IsValid(); });
	const UAshReferenceState* State = GI->GetSubsystem<UAshReferenceState>();

	const TArray<UAshCombatComponent*> All = UAshCombatComponent::All(W);
	// Somebody the player fell upon: their own people who come to see it only now.
	for (UAshCombatComponent* V : All)
	{
		if (V->bCreature || V->IsDead() || !V->IsFighting() || V->GetTarget() != Player || !V->StruckByPlayerFirst()) continue;
		const std::string Theirs = AidFaction(*D, V->GetOwner());
		if (Theirs.empty() || (Talk->Factions.member(Theirs) && !Talk->Factions.expelled(Theirs))) continue;
		for (UAshCombatComponent* H : All)
		{
			if (H == V || H->bCreature || H->IsDead() || H->IsFighting() || H->IsToldTo() || H->GetStats().ai.fight < 30 || H->GetStats().ai.flee >= 60) continue;
			const UAshReferenceComponent* R = H->GetOwner()->FindComponentByClass<UAshReferenceComponent>();
			if (!R || R->IsDisabled() || R->IsAdded() || Cb->IsGuard(*R) || AidPlayersOwn(H->GetOwner(), Player) || AidFaction(*D, H->GetOwner()) != Theirs) continue;
			if (FVector::Dist(H->GetOwner()->GetActorLocation(), V->GetOwner()->GetActorLocation()) > kAidReach || GGaveUp.Contains(TPair<TWeakObjectPtr<UAshCombatComponent>, TWeakObjectPtr<UAshCombatComponent>>(H, V))) continue;
			if (!H->CanSee(Player)) continue;
			UE_LOG(LogAshAid, Display, TEXT("%s stands by %s"), *R->BaseId.ToString(), *V->GetOwner()->GetActorNameOrLabel());
			H->StartCombat(Player);
			H->Defends();
		}
	}
	for (UAshCombatComponent* Foe : All)
	{
		// Only against whoever began it by themselves: a duel, an errand or a script's quarrel is nobody else's.
		if (Foe->IsDead() || !Foe->IsFighting() || !Foe->IsAggressor() || Foe->IsToldTo()) continue;
		AActor* Attacked = Foe->GetTarget();
		if (!Attacked || AidPlayersOwn(Foe->GetOwner(), Player)) continue;
		const bool bPlayers = AidPlayersOwn(Attacked, Player);
		if (bPlayers && Cb->Bounty > 0) continue;  // nobody lifts a hand for a wanted one
		if (!bPlayers && !Attacked->FindComponentByClass<UAshCombatComponent>()) continue;
		int32 Helping = 0;
		for (const UAshCombatComponent* C : All) Helping += C->IsFighting() && C->GetTarget() == Foe->GetOwner() && C->GetOwner() != Attacked;
		const std::string Theirs = bPlayers ? std::string() : AidFaction(*D, Attacked), Foes = AidFaction(*D, Foe->GetOwner());
		for (UAshCombatComponent* H : All)
		{
			if (Helping >= kAidMost) break;
			if (H == Foe || H->GetOwner() == Attacked || H->bCreature || H->IsDead() || H->IsFighting() || H->IsToldTo()) continue;
			const UAshReferenceComponent* R = H->GetOwner()->FindComponentByClass<UAshReferenceComponent>();
			if (!R || R->IsDisabled() || R->IsAdded() || FVector::Dist(H->GetOwner()->GetActorLocation(), Attacked->GetActorLocation()) > kAidReach) continue;
			// Whoever has an errand from a script stays at it.
			const UAshWanderComponent* Errand = H->GetOwner()->FindComponentByClass<UAshWanderComponent>();
			if ((State && State->Orders.Contains(R->Key())) || (Errand && Errand->PackageCode() != 0) || GGaveUp.Contains(TPair<TWeakObjectPtr<UAshCombatComponent>, TWeakObjectPtr<UAshCombatComponent>>(H, Foe))) continue;
			const std::string Mine = AidFaction(*D, H->GetOwner());
			if (!Mine.empty() && Mine == Foes) continue;  // not against their own
			const bool bGuard = Cb->IsGuard(*R);
			const bool bBrother = !Mine.empty() && (bPlayers ? Talk->Factions.member(Mine) && !Talk->Factions.expelled(Mine) && Talk->Disposition(R) >= 50 : Mine == Theirs) && H->GetStats().ai.fight >= 30;
			if ((!bGuard && !bBrother) || ash::combat::shouldFlee(H->GetStats().ai, H->GetStats().health, H->GetStats().maxHealth)) continue;
			if (!H->CanSee(Attacked) && !H->CanSee(Foe->GetOwner())) continue;
			GHelpers.Add({H, H->GetOwner()->GetActorLocation(), Foe});
			UE_LOG(LogAshAid, Display, TEXT("%s comes to help against %s"), *R->BaseId.ToString(), *Foe->GetOwner()->GetActorNameOrLabel());
			H->StartCombat(Foe->GetOwner());
			H->Defends();
			++Helping;
		}
	}
}

void AshAid::Witness(UGameInstance* GI, UAshCombatComponent& Who, AActor* Victim, bool bMurder)
{
	const UAshScriptSubsystem* Sc = GI->GetSubsystem<UAshScriptSubsystem>();
	const ash::esm::WorldDatabase* D = Sc ? Sc->World() : nullptr;
	UAshDialogueSubsystem* Talk = GI->GetSubsystem<UAshDialogueSubsystem>();
	const UAshCombatSubsystem* Cb = GI->GetSubsystem<UAshCombatSubsystem>();
	UAshReferenceComponent* R = Who.GetOwner()->FindComponentByClass<UAshReferenceComponent>();
	const APlayerController* PC = Who.GetWorld()->GetFirstPlayerController();
	APawn* Player = PC ? PC->GetPawn() : nullptr;
	if (!D || !Talk || !Cb || !R || !Player || Who.GetOwner() == Victim || Who.IsDead() || Who.IsFighting() || R->IsAdded()) return;
	Talk->DispositionChange.FindOrAdd(R->Key()) -= bMurder ? 25 : 10;
	if (Cb->IsGuard(*R) || AidPlayersOwn(Who.GetOwner(), Player)) return;  // guards arrest; friends look away
	const std::string Mine = AidFaction(*D, Who.GetOwner());
	const ash::combat::Stats& S = Who.GetStats();
	// One of their own: whoever has any fight in them (30, as most do). If the player is one of them too, it is a quarrel in the house.
	const bool bBrother = !Mine.empty() && Mine == AidFaction(*D, Victim);
	const bool bHouse = bBrother && Talk->Factions.member(Mine) && !Talk->Factions.expelled(Mine);
	if (int32(S.ai.fight) + (bBrother ? bHouse ? 20 : 30 : 0) >= 60 && S.ai.flee < 60) { Who.StartCombat(Player); Who.Defends(); }
	else if (S.ai.flee >= 30) Who.Demoralize(Player);  // they run for it
}
