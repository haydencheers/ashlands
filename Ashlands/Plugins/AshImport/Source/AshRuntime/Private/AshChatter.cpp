#include "AshChatter.h"

#include "AshCombat.h"
#include "AshCompanions.h"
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
#include "ash/esm/WorldDatabase.h"

#include <regex>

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
	bool bGreeted = false, bFighting = false, bFleeing = false, bCalled = false;
	float Behind = 0.f;  // s for which they have been left behind
	float Health = -1.f, Quiet = 0.f;
	float Greeting = 0.f, Muttering = 0.f;  // until the next of each may come
};
TMap<FString, FMind> GMinds;
float GLookIn = 0.f, GGreetIn = 0.f, GMutterIn = 0.f;
TSet<FString> GBroken;  // places the player has broken into, lower case

// Those who follow and fall behind call out (B-062). The data has recordings for it but no topic: only its own scripts use them, for the
// people of some quests. So file and words are taken from those scripts, by the letter of the race and the sex in the file's name.
// Beyond this the player has left them behind; within half of it they have caught up.
constexpr float kLeftBehind = 1200.f;
struct FCall { FString File, Words; };
const FCall* CallFor(const ash::esm::WorldDatabase& D, const std::string& Race, bool bFemale)
{
	static TMap<FString, FCall> Calls;  // the records are the same for every game played
	static bool bRead = false;
	if (!bRead)
	{
		bRead = true;
		static const std::regex Line("say[ ,\\t]+\"(vo\\\\([a-z])\\\\([mf])\\\\flw_[^\"]+)\"[ ,\\t]+\"([^\"]*(wait|going)[^\"]*)\"", std::regex::icase);
		for (const auto& [Id, Rec] : D.scripts())
			for (auto It = std::sregex_iterator(Rec.source.begin(), Rec.source.end(), Line); It != std::sregex_iterator(); ++It)
			{
				const FString Whose = (FString(UTF8_TO_TCHAR((*It)[2].str().c_str())) + UTF8_TO_TCHAR((*It)[3].str().c_str())).ToLower();
				if (!Calls.Contains(Whose)) Calls.Add(Whose, {UTF8_TO_TCHAR((*It)[1].str().c_str()), UTF8_TO_TCHAR((*It)[4].str().c_str())});
			}
	}
	return Race.empty() ? nullptr : Calls.Find(FString(UTF8_TO_TCHAR(Race.substr(0, 1).c_str())).ToLower() + (bFemale ? TEXT("f") : TEXT("m")));
}

void CallAfter(UGameInstance* GI, const UAshScriptSubsystem& Sc, UAshReferenceComponent* R)
{
	const ash::esm::WorldDatabase* D = Sc.World();
	UAshVoiceSubsystem* Voice = GI->GetSubsystem<UAshVoiceSubsystem>();
	const ash::esm::BaseObject* B = D ? D->findBase(TCHAR_TO_UTF8(*R->BaseId.ToString())) : nullptr;
	if (!Voice || !B || !B->actor) return;
	// Whose own script calls has no need of ours.
	if (!B->script.empty())
		for (const auto& [Id, Rec] : D->scripts())
			if (ash::esm::toLowerAscii(Id) == ash::esm::toLowerAscii(B->script) && ash::esm::toLowerAscii(Rec.source).find("flw_") != std::string::npos) return;
	if (const FCall* Call = CallFor(*D, B->actor->race, (B->actor->flags & ash::esm::kNpcFemale) != 0)) Voice->SayUnasked(R, Call->File, Call->Words);
}
}  // namespace

void AshChatter::BrokeInto(const FString& Cell) { if (!Cell.IsEmpty()) GBroken.Add(Cell.ToLower()); }

void AshChatter::Reset()
{
	GMinds.Reset();
	GBroken.Reset();
	GGreetIn = GMutterIn = 0.f;
}

bool AshChatter::Say(AActor* Who, const char* Topic)
{
	UAshReferenceComponent* R = Who ? Who->FindComponentByClass<UAshReferenceComponent>() : nullptr;
	UGameInstance* GI = Who && Who->GetWorld() ? Who->GetWorld()->GetGameInstance() : nullptr;
	if (!R || !GI || R->IsDisabled()) return false;
	UAshDialogueSubsystem* Talk = GI->GetSubsystem<UAshDialogueSubsystem>();
	const UAshVoiceSubsystem* Voice = GI->GetSubsystem<UAshVoiceSubsystem>();
	FMind& Mind = GMinds.FindOrAdd(R->Key());
	if (!Talk || !Voice || Mind.Quiet > 0.f || !Voice->SayDone(R)) return false;
	if (!Talk->Bark(R, Topic)) return false;
	Mind.Quiet = 4.f;
	return true;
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
				if (!GBroken.Contains(Sc->CurrentCellName().ToLower()) || AshCompanions::Follows(R) || !Say(A, "Intruder")) Say(A, "Hello");
				Mind.Greeting = kGreetAgain;
				GGreetIn = kGreetApart;
			}
		}
		else if (Dist > FMath::Max(512.f * kUnit, Greet + 200.f))
			Mind.bGreeted = false;
		// Left behind by the one they follow: once, until they have caught up.
		if (bFighting || Dist < kLeftBehind * 0.5f || !AshCompanions::Follows(R)) { Mind.Behind = 0.f; Mind.bCalled = false; }
		else if (Dist > kLeftBehind && !Mind.bCalled && (Mind.Behind += Step) >= 2.f && Mind.Quiet <= 0.f && Voice && Voice->SayDone(R))
		{
			Mind.bCalled = true;
			Mind.Quiet = 4.f;
			CallAfter(GI, *Sc, R);
		}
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
