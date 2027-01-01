#include "AshRefill.h"

#include "AshCombat.h"
#include "AshInventory.h"
#include "AshLively.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "AshSky.h"
#include "AshStray.h"
#include "Engine/GameInstance.h"
#include "HAL/IConsoleManager.h"
#include "Engine/World.h"

#include "ash/quest/QuestItems.h"
#include "ash/world/Bodies.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshRefill, Log, All);

namespace
{
// Made in play, not by the data: such a one has a word in the place of its cell. The number says nothing: a plugin's seventh slot has the same ones.
bool RefillMade(const FString& Cell)
{
	return Cell == TEXT("made") || Cell == TEXT("shot") || Cell == TEXT("summon") || Cell == TEXT("foesummon");
}

struct FRefillKey
{
	FString Cell, Id;
	int32 RefNum = 0;
	explicit FRefillKey(const FString& Key)
	{
		FString Rest, Num;
		if (Key.Split(TEXT("#"), &Rest, &Id, ESearchCase::CaseSensitive, ESearchDir::FromEnd) && Rest.Split(TEXT("#"), &Cell, &Num, ESearchCase::CaseSensitive, ESearchDir::FromEnd))
			RefNum = FCString::Atoi(*Num);
	}
};
FString RefillListKey(const FString& Cell, int32 RefNum) { return FString::Printf(TEXT("%s#%d"), *Cell, RefNum); }

float RefillNow(const UGameInstance* GI)
{
	const UAshClockSubsystem* Clock = GI->GetSubsystem<UAshClockSubsystem>();
	return Clock ? Clock->GetDay() * 24.f + Clock->GetHour() : 0.f;  // as the times of death are kept
}

// What the records say about bodies: read once.
struct FRefillFacts
{
	const ash::esm::WorldDatabase* Of = nullptr;
	std::set<std::string> Named, Wanted;
};
const FRefillFacts& RefillFacts(const UAshScriptSubsystem& Sc)
{
	static FRefillFacts Facts;
	if (Facts.Of != Sc.World())
	{
		const double From = FPlatformTime::Seconds();
		Facts.Of = Sc.World();
		Facts.Named = ash::world::namedActors(*Sc.World(), Sc.DialogueData());
		Facts.Wanted = Sc.DialogueData() ? ash::quest::questItems(*Sc.World(), *Sc.DialogueData()) : std::set<std::string>();
		UE_LOG(LogAshRefill, Display, TEXT("%d people and creatures are named by scripts (%.0f ms)"), int32(Facts.Named.size()), (FPlatformTime::Seconds() - From) * 1000.0);
	}
	return Facts;
}

// Their script has yet to hear of the death.
bool RefillUnheard(UGameInstance* GI, const UAshScriptSubsystem& Sc, const ash::esm::BaseObject& Who, const FString& Key)
{
	const UAshCombatSubsystem* Cb = GI->GetSubsystem<UAshCombatSubsystem>();
	const ash::script::ScriptRecord* S = Who.script.empty() ? nullptr : Sc.World()->findScript(Who.script);
	if (!Cb || !S || !Cb->IsUnheard(Key)) return false;
	const std::string Source = ash::esm::toLowerAscii(S->source);
	return Source.find("ondeath") != std::string::npos || Source.find("onmurder") != std::string::npos;
}
}  // namespace

bool AshRefill::IsSummoned(const FString& Key)
{
	return Key.StartsWith(TEXT("summon#"), ESearchCase::CaseSensitive) || Key.StartsWith(TEXT("foesummon#"), ESearchCase::CaseSensitive);
}

FString AshRefill::Rolled(UGameInstance* GI, const FString& Cell, int32 RefNum)
{
	const FString* Had = GI->GetSubsystem<UAshReferenceState>()->Rolls.Find(RefillListKey(Cell, RefNum));
	return Had && !Had->IsEmpty() ? FString::Printf(TEXT("%s#%d#%s"), *Cell, RefNum, *FName(*Had->ToLower()).ToString()) : FString();  // as UAshReferenceComponent::Key
}

AshRefill::EDue AshRefill::Due(UGameInstance* GI, const FString& Key)
{
	const UAshReferenceState* State = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
	const UAshScriptSubsystem* Sc = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	const float* Died = State ? State->DiedAt.Find(Key) : nullptr;
	if (!Died || !Sc || !Sc->World() || !State->Dead.Contains(Key) || AshLively::IsKey(Key)) return EDue::Nothing;
	if (IsSummoned(Key)) return EDue::Goes;  // at once: they were never of this world
	const ash::esm::WorldDatabase& Db = *Sc->World();
	const float Lain = RefillNow(GI) - *Died;
	const float Back = Db.gameFloat("fCorpseRespawnDelay", 72.f), Cleared = Db.gameFloat("fCorpseClearDelay", 72.f);
	if (Lain < FMath::Min(Back, Cleared)) return EDue::Nothing;
	const FRefillKey K(Key);
	const ash::esm::BaseObject* Who = Db.findBase(TCHAR_TO_UTF8(*K.Id));
	if (!Who) return EDue::Nothing;
	const bool bMade = RefillMade(K.Cell);
	const bool bList = !bMade && Rolled(GI, K.Cell, K.RefNum).Equals(Key, ESearchCase::IgnoreCase);
	const FRefillFacts& Facts = RefillFacts(*Sc);
	const ash::world::Fate Fate = ash::world::fateOf(*Who, bList, Facts.Named);
	if (Fate == ash::world::Fate::Stays || Lain < (Fate == ash::world::Fate::Returns ? Back : Cleared)) return EDue::Nothing;
	if (RefillUnheard(GI, *Sc, *Who, Key)) return EDue::Nothing;
	// Nothing of the player's goes with a body, nor what a quest may want of one who does not come back.
	if (UAshInventorySubsystem* Inv = GI->GetSubsystem<UAshInventorySubsystem>())
	{
		const ash::items::Inventory& Held = Inv->HolderByKey(Key);
		if (ash::world::holdsForeign(Db, *Who, Held)) return EDue::Nothing;
		if (Fate == ash::world::Fate::Goes && ash::world::holdsWanted(Db, Held, Facts.Wanted)) return EDue::Nothing;
	}
	return Fate == ash::world::Fate::Goes ? EDue::Goes : bList ? EDue::Another : EDue::Returns;
}

void AshRefill::Forget(UGameInstance* GI, const FString& Key)
{
	UAshReferenceState& S = *GI->GetSubsystem<UAshReferenceState>();
	S.Dead.Remove(Key);
	S.Health.Remove(Key);
	S.DiedAt.Remove(Key);
	S.Posed.Remove(Key);
	S.Slack.Remove(Key);
	S.PosedAngles.Remove(Key);
	S.StatChanges.Remove(Key);
	S.Disabled.Remove(Key);
	S.Deleted.Remove(Key);
	S.Orders.Remove(Key);
	S.Companions.Remove(Key);
	S.Moved.Remove(Key);
	S.Scale.Remove(Key);
	S.Werewolves.Remove(Key);
	AshStray::Forget(S, Key);
	if (UAshInventorySubsystem* Inv = GI->GetSubsystem<UAshInventorySubsystem>()) Inv->ForgetHolder(Key);
	if (UAshScriptSubsystem* Sc = GI->GetSubsystem<UAshScriptSubsystem>()) Sc->ForgetLocals(Key);
}

void AshRefill::Clear(UGameInstance* GI, const FString& Key)
{
	UAshReferenceState& S = *GI->GetSubsystem<UAshReferenceState>();
	const FRefillKey K(Key);
	UE_LOG(LogAshRefill, Display, TEXT("The body of %s is gone"), *K.Id);
	if (Key.StartsWith(TEXT("summon#"), ESearchCase::CaseSensitive)) return;  // remembered as dead until the spell is over (AshConjure), or another would come
	Forget(GI, Key);
	if (RefillMade(K.Cell))
	{
		// One that a script made is no more; from a list, it is kept under the list's name.
		FString List;
		for (const auto& [Name, P] : S.Moved)
			if (P.RefNum == K.RefNum && P.Origin == K.Cell) { List = Name; break; }
		S.Moved.Remove(List);
		S.Rolls.Remove(RefillListKey(K.Cell, K.RefNum));
		return;
	}
	S.Dead.Add(Key);  // still dead to whoever asks
	S.Health.Add(Key, 0.f);
	S.Deleted.Add(Key);
}

void AshRefill::SettleList(UGameInstance* GI, const FString& Cell, int32 RefNum)
{
	UAshReferenceState& S = *GI->GetSubsystem<UAshReferenceState>();
	const FString List = RefillListKey(Cell, RefNum);
	const FString* Had = S.Rolls.Find(List);
	if (!Had) return;
	if (Had->IsEmpty())
	{
		const float* Since = S.DiedAt.Find(List);
		if (!Since) { NoteEmpty(GI, Cell, RefNum); return; }  // rolled before this was kept
		const UAshScriptSubsystem* Sc = GI->GetSubsystem<UAshScriptSubsystem>();
		if (RefillMade(Cell) || !Sc || !Sc->World() || RefillNow(GI) - *Since < Sc->World()->gameFloat("fCorpseRespawnDelay", 72.f)) return;
		S.DiedAt.Remove(List);
		S.Rolls.Remove(List);
		return;
	}
	const FString Key = Rolled(GI, Cell, RefNum);
	if (Due(GI, Key) != EDue::Another) return;
	Forget(GI, Key);
	S.Rolls.Remove(List);
	UE_LOG(LogAshRefill, Verbose, TEXT("%s: the list is rolled anew"), *Key);
}

void AshRefill::NoteEmpty(UGameInstance* GI, const FString& Cell, int32 RefNum)
{
	GI->GetSubsystem<UAshReferenceState>()->DiedAt.Add(RefillListKey(Cell, RefNum), RefillNow(GI));
}

void AshRefill::SettleMoved(UGameInstance* GI, const FString& Cell)
{
	UAshReferenceState& S = *GI->GetSubsystem<UAshReferenceState>();
	TArray<FString> Keys;
	for (const auto& [Key, P] : S.Moved)
		if (P.Cell.Equals(Cell, ESearchCase::IgnoreCase) && !IsSummoned(Key))
		{
			const FString Creature = Rolled(GI, P.Origin, P.RefNum);
			Keys.Add(S.Dead.Contains(Key) || Creature.IsEmpty() ? Key : Creature);
		}
	for (const FString& Key : Keys)
	{
		const EDue What = Due(GI, Key);
		if (What == EDue::Goes) Clear(GI, Key);
		else if (What == EDue::Another)
		{
			const FRefillKey K(Key);
			Forget(GI, Key);
			S.Rolls.Remove(RefillListKey(K.Cell, K.RefNum));
		}
	}
}

void AshRefill::Sweep(UGameInstance* GI)
{
	UAshReferenceState& S = *GI->GetSubsystem<UAshReferenceState>();
	const auto IsGone = [&S](const FString& Key)
	{
		if (AshLively::IsKey(Key)) return false;
		if (Key.StartsWith(TEXT("foesummon#"), ESearchCase::CaseSensitive)) return true;
		const FRefillKey K(Key);
		if (K.Id.IsEmpty() || !RefillMade(K.Cell) || S.Moved.Contains(Key)) return false;
		for (const auto& [Name, P] : S.Moved) if (P.RefNum == K.RefNum && P.Origin == K.Cell) return false;
		return true;
	};
	TSet<FString> Gone;
	for (const auto& [Key, At] : S.DiedAt) if (IsGone(Key)) Gone.Add(Key);
	for (const auto& [Key, Life] : S.Health) if (IsGone(Key)) Gone.Add(Key);
	for (const FString& Key : Gone) Forget(GI, Key);
}

// Ash.Later <hours>: so many hours pass at once, wherever the player is (tests).
static FAutoConsoleCommandWithWorldAndArgs GAshLaterCmd(TEXT("Ash.Later"), TEXT("Ash.Later <hours>: that much time passes at once"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		UAshClockSubsystem* Clock = W && W->GetGameInstance() ? W->GetGameInstance()->GetSubsystem<UAshClockSubsystem>() : nullptr;
		if (Clock && A.Num()) Clock->AdvanceHours(FMath::Max(0.f, FCString::Atof(*A[0])));
	}));
