#include "AshDialogue.h"
#include "AshRide.h"
#include "AshWerewolf.h"
#include "EngineUtils.h"
#include "AshGamepad.h"
#include "AshMagic.h"
#include "AshCombat.h"
#include "AshCombatComponent.h"
#include "ash/combat/Combat.h"

#include "AshDialogueWindow.h"
#include "AshJournalWindow.h"
#include "AshMap.h"
#include "AshQuests.h"
#include "Framework/Application/SlateApplication.h"
#include "AshMessages.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "AshInventory.h"
#include "AshVoice.h"
#include "AshSky.h"
#include "AshCharacter.h"
#include "AshServices.h"
#include "AshTone.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

#include <algorithm>

#pragma push_macro("check")
#undef check
#include "ash/dialogue/Session.h"
#pragma pop_macro("check")
#include "ash/esm/WorldDatabase.h"
#include "ash/script/Vm.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshDialogue, Log, All);

namespace
{
FString FromUtf8(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
std::string ToUtf8(const FString& S) { return std::string(TCHAR_TO_UTF8(*S)); }
// Character offset of a byte offset into UTF-8 text.
int32 CharOffset(const std::string& Utf8, size_t Byte) { return FromUtf8(Utf8.substr(0, FMath::Min(Byte, Utf8.size()))).Len(); }
}  // namespace

// The speaker and the player as the response filters see them (ash::dialogue::DialogueContext).
class FAshSpeakerContext : public ash::dialogue::DialogueContext
{
public:
	FAshSpeakerContext(const UAshDialogueSubsystem& InD, UAshScriptSubsystem& InS, UAshReferenceComponent* InR)
		: D(InD), S(InS), R(InR)
	{
		Base = S.World() ? S.World()->findBase(ToUtf8(R->BaseId.ToString())) : nullptr;
		Actor = Base && Base->actor ? &*Base->actor : nullptr;
	}
	std::string speakerId() const override { return Base ? Base->id : ToUtf8(R->BaseId.ToString()); }
	std::string speakerRace() const override { return Actor ? Actor->race : std::string(); }
	std::string speakerClass() const override { return Actor ? Actor->cls : std::string(); }
	std::string speakerFaction() const override { return Actor ? Actor->faction : std::string(); }
	int speakerRank() const override
	{
		if (!Actor || Actor->faction.empty()) return -1;
		if (const UAshReferenceState* Kept = S.GetGameInstance()->GetSubsystem<UAshReferenceState>())
			if (const TMap<FString, float>* Changed = Kept->StatChanges.Find(R->Key()); Changed && Changed->Contains(TEXT("rank")))
				return int((*Changed)[TEXT("rank")]);  // RaiseRank
		return Actor->stats.rank;
	}
	bool speakerFemale() const override { return Actor && (Actor->flags & ash::esm::kNpcFemale); }
	std::string speakerCell() const override { return ToUtf8(D.CellName()); }
	int disposition() const override { return D.Disposition(R); }
	bool speakerLocal(std::string_view Name, double& Value) const override
	{
		ash::script::Locals* L = S.LocalsFor(R);
		ash::script::LocalSlot Slot;
		if (!L || !L->find(Name, Slot)) return false;
		Value = L->get(Slot);
		return true;
	}
	bool playerInFaction(std::string_view F) const override { return D.Factions.member(F); }
	int playerRank(std::string_view F) const override { return D.Factions.rank(F); }
	int itemCount(std::string_view Id) const override                         // in the player's inventory (M3)
	{
		const UAshInventorySubsystem* Inv = S.GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
		return Inv ? const_cast<UAshInventorySubsystem*>(Inv)->PlayerInventory().count(ash::esm::toLowerAscii(Id)) : 0;
	}
	int journalIndex(std::string_view Quest) const override
	{
		const int32* V = S.Journal.Find(FromUtf8(std::string(Quest)).ToLower());
		return V ? *V : 0;
	}
	int deadCount(std::string_view Id) const override { return Combat().DeadCount(FromUtf8(std::string(Id))); }
	bool global(std::string_view Name, double& Value) const override
	{
		std::string L(Name);
		for (char& C : L) C = char(std::tolower(static_cast<unsigned char>(C)));
		if (const UAshClockSubsystem* Clock = S.GetGameInstance()->GetSubsystem<UAshClockSubsystem>())
		{
			if (L == "gamehour") { Value = Clock->GetHour(); return true; }
			if (L == "dayspassed") { Value = Clock->GetDay(); return true; }
		}
		const auto& G = S.GlobalValues();
		const auto It = G.find(L);
		if (It == G.end()) return false;
		Value = It->second;
		return true;
	}
	// Function conditions (spec/dialogue.md §4.4). Real values where the game has them; the rest are the
	// defaults of a fresh, law-abiding, healthy character until those systems exist.
	bool function(uint8_t Code, double& V) const override
	{
		using namespace ash::dialogue::fn;
		const FAshPlayerSheet& P = D.Player;
		// Attributes and skills as magic has them just now (B-061).
		if (Code >= PcSkillFirst && Code <= PcSkillLast) { V = Combat().PlayerStats().skills[Code - PcSkillFirst]; return true; }
		auto Attr = [this](int32 I) { return Combat().PlayerStats().attributes[I]; };
		switch (Code)
		{
		case PcLevel: V = P.Level; return true;
		case PcStrength: V = Attr(0); return true;
		case PcIntelligence: V = Attr(1); return true;
		case PcWillpower: V = Attr(2); return true;
		case PcAgility: V = Attr(3); return true;
		case PcSpeed: V = Attr(4); return true;
		case PcEndurance: V = Attr(5); return true;
		case PcPersonality: V = Attr(6); return true;
		case PcLuck: V = Attr(7); return true;
		case PcSex: V = P.bFemale ? 1 : 0; return true;
		case PcClothingModifier: { const UAshInventorySubsystem* Inv = S.GetGameInstance()->GetSubsystem<UAshInventorySubsystem>(); V = Inv ? Inv->WornWorth() : 0; return true; }
		case PcHealthPercent: { const ash::combat::Stats& St = Combat().PlayerStats(); V = St.maxHealth > 0.f ? int32(100.f * St.health / St.maxHealth) : 100; return true; }
		case HealthPercent: { const UAshCombatComponent* CC = R && R->GetOwner() ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr; V = CC ? int32(100.f * const_cast<UAshCombatComponent*>(CC)->Health() / FMath::Max(1.f, const_cast<UAshCombatComponent*>(CC)->MaxHealth())) : 100; return true; }
		case PcHealth: V = int32(Combat().PlayerStats().health); return true;
		case PcCrimeLevel: V = Combat().Bounty; return true;
		case Alarmed: V = R && Combat().IsArresting(R->GetOwner()) ? 1 : 0; return true;  // the guard who came for the player
		case PcMagicka: V = int32(Combat().PlayerStats().magicka); return true;
		case PcFatigue: V = int32(Combat().PlayerStats().fatigue); return true;
		case ReactionLow: case ReactionHigh:
		{
			const ash::esm::FactionData* F = SpeakerFaction();
			int32 Low = 0, High = 0;
			bool Any = false;
			if (F)
				for (const auto& [Id, M] : D.Factions.book)
					if (M.rank >= 0)
					{
						int32 X = ash::social::reaction(*F, Id);
						if (const UAshReferenceState* RS = S.GetGameInstance()->GetSubsystem<UAshReferenceState>())
							if (const int32* Add = RS->Reactions.Find(FString::Printf(TEXT("%s|%s"), UTF8_TO_TCHAR(F->id.c_str()), UTF8_TO_TCHAR(Id.c_str())).ToLower())) X += *Add;
						Low = Any ? FMath::Min(Low, X) : X;
						High = Any ? FMath::Max(High, X) : X;
						Any = true;
					}
			V = Code == ReactionLow ? Low : High;
			return true;
		}
		case RankRequirement:
		{
			const ash::esm::FactionData* F = SpeakerFaction();
			UAshCharacterSubsystem* Ch = D.GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
			V = F && Ch ? ash::social::rankRequirement(*F, D.Factions.rank(F->id) + 1, Ch->Pc(), D.Factions.reputation(F->id)) : 0;
			return true;
		}
		case Reputation: V = D.ReputationOf(R); return true;
		case PcReputation: V = D.Reputation; return true;
		case PcExpelled: V = D.Factions.expelled(speakerFaction()) ? 1 : 0; return true;
		case SameFaction: V = D.Factions.member(speakerFaction()) ? 1 : 0; return true;
		case FactionRankDifference: V = speakerFaction().empty() ? 0 : D.Factions.rank(speakerFaction()) - FMath::Max(0, speakerRank()); return true;
		case SameSex: V = (P.bFemale == speakerFemale()) ? 1 : 0; return true;
		case SameRace: V = FString(UTF8_TO_TCHAR(speakerRace().c_str())).Equals(P.Race, ESearchCase::IgnoreCase) ? 1 : 0; return true;
		case Level: V = Actor ? Actor->stats.level : 1; return true;
		case TalkedToPc: V = D.TalkedTo.Contains(R->Key()) ? 1 : 0; return true;
		case Detected: V = R && Combat().Notices(R->GetOwner()) ? 1 : 0; return true;
		case PcCommonDisease: case PcBlightDisease:
		{
			const UAshMagicSubsystem* Mg = S.GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
			V = Mg && Mg->HasDisease(Code == PcBlightDisease ? ash::magic::kBlight : ash::magic::kDisease) ? 1 : 0;
			return true;
		}
		case PcCorprus:
		{
			const UAshMagicSubsystem* Mg = S.GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
			V = Mg && Mg->HasCorprus() ? 1 : 0;
			return true;
		}
		case PcVampire: { double G = 0; V = global("PCVampire", G) ? int32(G) : 0; return true; }
		case FriendHit:
		{
			const UAshCombatComponent* CC = R && R->GetOwner() ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
			V = CC ? CC->FriendlyHits() : 0;
			return true;
		}
		case CreatureTarget:  // the one it fights is a creature
		{
			const UAshCombatComponent* CC = R && R->GetOwner() ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
			const AActor* At = CC ? CC->GetTarget() : nullptr;
			const UAshCombatComponent* Foe = At ? At->FindComponentByClass<UAshCombatComponent>() : nullptr;
			V = Foe && Foe->bCreature ? 1 : 0;
			return true;
		}
		case ShouldAttack:  // would go for the player as things stand
		{
			UAshCombatComponent* CC = R && R->GetOwner() ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
			V = CC && Combat().WouldAttackPlayer(CC->GetStats(), 200.f) ? 1 : 0;
			return true;
		}
		case PcWerewolfKills: V = AshWerewolf::Kills(S.GetGameInstance()); return true;
		case Werewolf: V = R && AshWerewolf::Is(S.GetGameInstance(), R) ? 1 : 0; return true;  // the speaker: a beast growls (all seven uses in the data)
		case Weather:
		{
			TActorIterator<AAshSky> Sky(S.GetGameInstance()->GetWorld());
			const UAshClockSubsystem* Clock = S.GetGameInstance()->GetSubsystem<UAshClockSubsystem>();
			V = Sky ? Sky->GetWeather() : Clock ? FMath::Max(0, Clock->SavedCurrent) : 0;
			return true;
		}
		case Flee: V = Changed(TEXT("flee"), Actor ? Actor->ai.flee : 0); return true;
		case Alarm: V = Changed(TEXT("alarm"), Actor ? Actor->ai.alarm : 0); return true;
		case Attacked: { const UAshCombatComponent* CC = R && R->GetOwner() ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr; V = CC && (CC->bWasHit || CC->IsFighting()) ? 1 : 0; return true; }
		case Fight: V = Changed(TEXT("fight"), Actor ? Actor->ai.fight : 30) + D.FightChange.FindRef(R->Key()); return true;
		case Hello: V = Actor ? Actor->ai.hello : 30; return true;
		case Choice: V = 0; return true;   // ChoiceContext answers while a choice is pending
		default: V = 0; return true;       // reactions, reputation, crime, diseases, vampirism, AI states...
		}
	}

	// A value scripts may have set since the record was read.
	double Changed(const TCHAR* Stat, double Was) const
	{
		if (const UAshReferenceState* Kept = S.GetGameInstance()->GetSubsystem<UAshReferenceState>())
			if (const TMap<FString, float>* Now = Kept->StatChanges.Find(R->Key()); Now && Now->Contains(Stat)) return (*Now)[Stat];
		return Was;
	}
	UAshCombatSubsystem& Combat() const { return *D.GetGameInstance()->GetSubsystem<UAshCombatSubsystem>(); }
	const ash::esm::FactionData* SpeakerFaction() const
	{
		return Actor && !Actor->faction.empty() && S.World() ? S.World()->findFaction(Actor->faction) : nullptr;
	}
private:
	const UAshDialogueSubsystem& D;
	UAshScriptSubsystem& S;
	UAshReferenceComponent* R;
	const ash::esm::BaseObject* Base = nullptr;
	const ash::esm::ActorData* Actor = nullptr;
};

FString UAshDialogueSubsystem::CellName() const
{
	UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	return S ? S->CurrentCellName() : FString();
}

int32 UAshDialogueSubsystem::Disposition(const UAshReferenceComponent* R) const
{
	UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	const ash::esm::BaseObject* B = S && S->World() && R ? S->World()->findBase(ToUtf8(R->BaseId.ToString())) : nullptr;
	const int32 Change = R ? DispositionChange.FindRef(R->Key()) + FMath::RoundToInt(PassingOpinion(R->Key())) : 0;
	if (!B || !B->actor) return FMath::Clamp(50 + Change, 0, 100);
	ash::social::DispositionInput In;
	In.base = B->actor->stats.disposition + Change;
	if (const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>()) In.base += FMath::RoundToInt(Mg->Total(ash::magic::fx::Charm, R));
	In.sameRace = FromUtf8(B->actor->race).Equals(Player.Race, ESearchCase::IgnoreCase);
	In.personality = Player.Attributes.IsValidIndex(6) ? Player.Attributes[6] : Player.Attribute;
	In.npcFaction = B->actor->faction;
	if (const UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>())
	{
		In.personality = const_cast<UAshCombatSubsystem*>(Cb)->PlayerStats().attributes[ash::character::Personality];  // as magic has it
		In.bounty = Cb->Bounty;
		In.weaponDrawn = Cb->IsWeaponReady();
	}
	if (const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>())
		In.diseased = Mg->HasDisease(ash::magic::kDisease) || Mg->HasDisease(ash::magic::kBlight);
	return ash::social::disposition(*S->World(), Factions, In);
}

int32 UAshDialogueSubsystem::ReputationOf(const UAshReferenceComponent* R) const
{
	const UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	const ash::esm::BaseObject* B = S && S->World() && R ? S->World()->findBase(ToUtf8(R->BaseId.ToString())) : nullptr;
	if (!B || !B->actor) return 0;
	const UAshReferenceState* Kept = GetGameInstance()->GetSubsystem<UAshReferenceState>();
	const TMap<FString, float>* Now = Kept ? Kept->StatChanges.Find(R->Key()) : nullptr;
	const float* Changed = Now ? Now->Find(TEXT("reputation")) : nullptr;
	return Changed ? int32(*Changed) : B->actor->stats.reputation;
}

float UAshDialogueSubsystem::PassingOpinion(const FString& Key, bool bTradeOnly) const
{
	const TArray<FAshPassing>* All = Passing.Find(Key);
	const UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>();
	float Sum = 0.f;
	if (All && Clock)
		for (const FAshPassing& P : *All)
			if (P.bTrade || !bTradeOnly) Sum += ash::social::opinionLeft(P.Amount, Clock->GetElapsedHours() - P.At);
	return Sum;
}

void UAshDialogueSubsystem::Impress(const UAshReferenceComponent* R, float Amount, bool bTrade)
{
	const UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>();
	if (!R || !Clock) return;
	const FString Key = R->Key();
	const float Now = Clock->GetElapsedHours();
	if (bTrade)
	{
		constexpr float Most = float(ash::social::kTradeOpinionMost);
		const float Had = PassingOpinion(Key, true);
		Amount = FMath::Clamp(Had + Amount, -Most, Most) - Had;
	}
	TArray<FAshPassing>& All = Passing.FindOrAdd(Key);
	All.RemoveAll([Now](const FAshPassing& P) { return Now - P.At >= ash::social::kOpinionHours; });
	if (Amount != 0.f) All.Add({Amount, Now, bTrade});
	if (All.IsEmpty()) Passing.Remove(Key);
}

void UAshDialogueSubsystem::FillVariables(ash::dialogue::MapTextVariables& Vars, const UAshReferenceComponent* Who) const
{
	UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	const ash::esm::WorldDatabase* W = S ? S->World() : nullptr;
	Vars.setGlobals(W);
	// Live values of the globals scripts and the engine change (the crime gold the guards quote, M5).
	if (S)
		for (const char* GName : {"crimegoldturnin", "crimegolddiscount", "pchascrimegold", "pchasturnin"})
			if (auto It = S->GlobalValues().find(GName); It != S->GlobalValues().end()) Vars.set(GName, TCHAR_TO_UTF8(*FString::FromInt(int32(It->second))));
	if (S)
		for (const auto& [GName, Value] : S->GlobalValues())
			if (FMath::IsNearlyEqual(Value, FMath::RoundToDouble(Value))) Vars.set(GName.c_str(), TCHAR_TO_UTF8(*FString::Printf(TEXT("%d"), int32(FMath::RoundToDouble(Value)))));
	Vars.set("pcname", ToUtf8(Player.Name));
	Vars.set("pcrace", ToUtf8(Player.Race));
	Vars.set("pcclass", ToUtf8(Player.Class));
	if (const UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>()) Vars.set("pccrimelevel", TCHAR_TO_UTF8(*FString::FromInt(Cb->Bounty)));
	else Vars.set("pccrimelevel", "0");
	Vars.set("cell", ToUtf8(CellName()));
	const UAshReferenceComponent* R = Who ? Who : Speaker.Get();
	const ash::esm::BaseObject* B = W && R ? W->findBase(ToUtf8(R->BaseId.ToString())) : nullptr;
	if (!B) return;
	Vars.set("name", B->name);
	if (!B->actor) return;
	const ash::esm::RaceData* Race = W->findRace(B->actor->race);
	const ash::esm::ClassData* Class = W->findClass(B->actor->cls);
	const ash::esm::FactionData* Faction = W->findFaction(B->actor->faction);
	Vars.set("race", Race ? Race->name : B->actor->race);
	Vars.set("class", Class ? Class->name : B->actor->cls);
	Vars.set("faction", Faction ? Faction->name : std::string());
	Vars.set("rank", Faction ? Faction->rankName(B->actor->stats.rank) : std::string());
	Vars.set("nextrank", Faction ? Faction->rankName(B->actor->stats.rank + 1) : std::string());
	const int32 Mine = Faction ? Factions.rank(Faction->id) : -1;
	Vars.set("pcrank", Faction && Mine >= 0 ? Faction->rankName(Mine) : std::string());
	Vars.set("nextpcrank", Faction ? Faction->rankName(Mine + 1) : std::string());
	Vars.set("pcnextrank", Faction ? Faction->rankName(Mine + 1) : std::string());
}

bool UAshDialogueSubsystem::Start(UAshReferenceComponent* InSpeaker, bool bForced)
{
	UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (IsOpen() || !InSpeaker || !S || !S->DialogueSession() || !GEngine || !GEngine->GameViewport) return false;
	// Nobody talks with a werewolf, but for those whose script says that they may speak up (by having this variable).
	if (bForced && AshWerewolf::Is(GetGameInstance()))
	{
		const ash::script::Locals* L = S->LocalsFor(InSpeaker);
		if (ash::script::LocalSlot Slot; !L || !L->find("allowwerewolfforcegreeting", Slot)) return false;
	}
	else if (AshWerewolf::Refuses(GetGameInstance())) return false;
	if (UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>()) Mg->Reveal();
	Speaker = InSpeaker;
	bGoodbye = false;
	PendingChoices.Reset();
	const ash::esm::BaseObject* B = S->World()->findBase(ToUtf8(InSpeaker->BaseId.ToString()));
	const FString Name = B && !B->name.empty() ? FromUtf8(B->name) : InSpeaker->BaseId.ToString();
	Window = SNew(SAshDialogueWindow)
		.SpeakerName(Name)
		.Opinion(B && B->actor && !B->actor->creature ? TFunction<int32()>([this]() { return Speaker.IsValid() ? Disposition(Speaker.Get()) : 0; }) : TFunction<int32()>())
		.OnTopic_Lambda([this](const FString& T) { Ask(T); })
		.OnChoice_Lambda([this](int32 N) { Choose(N); })
		.OnGoodbye_Lambda([this]() { End(); })
		.OnService_Lambda([this](const FString& Name) { if (UAshServicesSubsystem* Sv = GetGameInstance()->GetSubsystem<UAshServicesSubsystem>()) Sv->Open(Name); });
	GEngine->GameViewport->AddViewportWidgetContent(Window.ToSharedRef(), 70);
	AshPad::Menu(Window.ToSharedRef(), 70);
	if (APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController())
	{
		PC->SetShowMouseCursor(true);
		FInputModeUIOnly Mode;
		Mode.SetWidgetToFocus(Window);
		PC->SetInputMode(Mode);
		FSlateApplication::Get().SetKeyboardFocus(Window);
	}
	UE_LOG(LogAshDialogue, Display, TEXT("Talking to %s (%s), disposition %d"), *Name, *InSpeaker->BaseId.ToString(), Disposition(InSpeaker));

	// Before the greeting: a talk counts for the entries that stood when it began, not for one it writes.
	UAshQuestSubsystem* Quests = GetGameInstance()->GetSubsystem<UAshQuestSubsystem>();
	if (Quests) Quests->Spoke(InSpeaker->BaseId.ToString());
	FAshSpeakerContext Ctx(*this, *S, InSpeaker);
	ash::dialogue::MapTextVariables Vars;
	FillVariables(Vars);
	const ash::dialogue::Line L = S->DialogueSession()->greeting(Ctx, &Vars);
	Show(L, FString());
	if (Quests) Quests->Finished();
	TalkedTo.Add(InSpeaker->Key());
	RefreshTopics();
	RefreshServices();
	return true;
}

bool UAshDialogueSubsystem::Bark(UAshReferenceComponent* Who, const char* Topic)
{
	UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	UAshVoiceSubsystem* V = GetGameInstance()->GetSubsystem<UAshVoiceSubsystem>();
	if (!Who || !S || !S->DialogueSession() || !V) return false;
	const FAshSpeakerContext Ctx(*this, *S, Who);
	ash::dialogue::MapTextVariables Vars;
	FillVariables(Vars, Who);
	const ash::dialogue::Line L = S->DialogueSession()->special(Topic, Ctx, &Vars);
	if (!L.response || L.response->sound.empty()) return false;
	V->SayUnasked(Who, FromUtf8(L.response->sound), FromUtf8(L.text));
	UE_LOG(LogAshDialogue, Verbose, TEXT("%s says a %s line"), *Who->BaseId.ToString(), UTF8_TO_TCHAR(Topic));
	return true;
}

void UAshDialogueSubsystem::End()
{
	if (UAshServicesSubsystem* Sv = GetGameInstance()->GetSubsystem<UAshServicesSubsystem>()) Sv->Close();
	if (Window.IsValid() && GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(Window.ToSharedRef());
	Window.Reset();
	Speaker.Reset();
	if (APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController())
	{
		AshPad::Restore(PC->GetGameInstance());
	}
}

void UAshDialogueSubsystem::Remember(const ash::dialogue::Line& L)
{
	UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	const UAshReferenceComponent* R = Speaker.Get();
	const ash::dialogue::Topic* T = S && S->DialogueData() ? S->DialogueData()->find(L.topic) : nullptr;
	if (!R || !T || T->type != ash::dialogue::TopicType::Topic || L.text.empty()) return;
	// A refusal to speak of it comes from another topic: it says nothing of this one.
	if (std::none_of(T->responses.begin(), T->responses.end(), [&L](const ash::dialogue::Response& X) { return &X == L.response; })) return;
	FAshHeard H;
	H.Topic = FromUtf8(L.topic);
	H.Text = FromUtf8(L.text);
	if (Heard.ContainsByPredicate([&H](const FAshHeard& Had) { return Had.Topic == H.Topic && Had.Text == H.Text; })) return;
	const ash::esm::BaseObject* B = S->World() ? S->World()->findBase(ToUtf8(R->BaseId.ToString())) : nullptr;
	H.Who = B && !B->name.empty() ? FromUtf8(B->name) : R->BaseId.ToString();
	if (const UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>()) H.Day = Clock->GetDay();
	Heard.Add(MoveTemp(H));
}

void UAshDialogueSubsystem::Show(const ash::dialogue::Line& L, const FString& Heading)
{
	if (!Window.IsValid()) return;
	if (!L.response)
	{
		UE_LOG(LogAshDialogue, Display, TEXT("No response for '%s'"), *Heading);
		return;
	}
	CurrentTopic = FromUtf8(L.topic);
	Remember(L);
	const FString Text = FromUtf8(L.text);
	if (!L.response->sound.empty())  // voiced line (SNAM)
		if (UAshVoiceSubsystem* V = GetGameInstance()->GetSubsystem<UAshVoiceSubsystem>()) V->Say(Speaker.Get(), FromUtf8(L.response->sound), FString());
	for (const ash::dialogue::TextSpan& Span : L.links)
	{
		const FString Topic = FromUtf8(Span.topic);
		// Seeing a topic in a line adds it to the topics the player can ask about.
		KnownTopics.Add(Topic.ToLower());
		TopicNames.Add(Topic.ToLower(), Topic);
	}
	// Only a word this speaker has something to say about is a link (or would, liking the player better).
	auto Links = [this, &L]()
	{
		TArray<SAshDialogueWindow::FLink> Out;
		UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
		UAshReferenceComponent* R = Speaker.Get();
		if (!S || !R || !S->DialogueSession()) return Out;
		const FAshSpeakerContext Ctx(*this, *S, R);
		for (const ash::dialogue::TextSpan& Span : L.links)
			if (!S->DialogueSession()->availableTopics({Span.topic}, Ctx).empty())
				Out.Add({CharOffset(L.text, Span.begin), CharOffset(L.text, Span.end), FromUtf8(Span.topic)});
		return Out;
	};
	Window->AddLine(Heading, Text, Links());
	UE_LOG(LogAshDialogue, Display, TEXT("[%s] %s"), *CurrentTopic, *Text);
	if (L.result.empty()) return;
	RunResult(L.result);
	if (Window.IsValid()) Window->Relink(Text, Links());  // the result may have opened a topic
}

void UAshDialogueSubsystem::RunResult(const std::string& Script)
{
	UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	UAshReferenceComponent* R = Speaker.Get();
	if (!S || !S->GetVm() || !R) return;
	bInResult = true;
	S->GetVm()->runFragment(Script, ash::script::RefHandle{S->HandleFor(R)});
	bInResult = false;
	for (const auto& C : PendingChoices) UE_LOG(LogAshDialogue, Display, TEXT("  choice %d: %s"), C.Value, *C.Key);
	if (Window.IsValid())
	{
		Window->SetChoices(PendingChoices);
		if (bGoodbye) Window->SetGoodbyeOnly(true);
	}
}

void UAshDialogueSubsystem::Ask(const FString& Topic)
{
	UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	UAshReferenceComponent* R = Speaker.Get();
	if (!S || !R || bGoodbye || PendingChoices.Num()) return;
	FAshSpeakerContext Ctx(*this, *S, R);
	ash::dialogue::MapTextVariables Vars;
	FillVariables(Vars);
	const ash::dialogue::Line L = S->DialogueSession()->respond(ToUtf8(Topic), Ctx, &Vars);
	// A copy: showing a line adds the topics it names, which moves what the map holds (it crashed here).
	const FString Heading = TopicNames.FindRef(Topic.ToLower());
	Show(L, Heading.IsEmpty() ? FString(Topic) : Heading);
	RefreshTopics();
}

void UAshDialogueSubsystem::Choose(int32 Choice)
{
	UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	UAshReferenceComponent* R = Speaker.Get();
	if (!S || !R) return;
	FString Picked;
	for (const auto& C : PendingChoices) if (C.Value == Choice) Picked = C.Key;
	PendingChoices.Reset();
	if (Window.IsValid()) Window->SetChoices({});
	FAshSpeakerContext Ctx(*this, *S, R);
	ash::dialogue::MapTextVariables Vars;
	FillVariables(Vars);
	const ash::dialogue::Line L = S->DialogueSession()->choose(ToUtf8(CurrentTopic), Choice, Ctx, &Vars);
	Show(L, Picked);
	RefreshTopics();
}

void UAshDialogueSubsystem::RefreshTopics()
{
	UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	UAshReferenceComponent* R = Speaker.Get();
	if (!S || !R || !Window.IsValid()) return;
	std::vector<std::string> Known;
	KnownTopics.Add(AshRide::kTopic);  // everybody knows that much; few have something to say of it
	for (const FString& T : KnownTopics)
	{
		const FString* Name = TopicNames.Find(T);
		Known.push_back(ToUtf8(Name ? *Name : T));
	}
	FAshSpeakerContext Ctx(*this, *S, R);
	TArray<FString> Topics;
	for (const std::string& T : S->DialogueSession()->availableTopics(Known, Ctx)) Topics.Add(FromUtf8(T));
	Window->SetTopics(Topics);
	if (PendingChoices.Num()) Window->SetChoices(PendingChoices);
}

bool UAshDialogueSubsystem::SayService(const FString& Topic, const FString& Heading)
{
	UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	UAshReferenceComponent* R = Speaker.Get();
	if (!S || !R) return false;
	FAshSpeakerContext Ctx(*this, *S, R);
	ash::dialogue::MapTextVariables Vars;
	FillVariables(Vars);
	const ash::dialogue::Line L = S->DialogueSession()->special(ToUtf8(Topic), Ctx, &Vars);
	if (!L.response) return false;
	Show(L, Heading);
	RefreshTopics();
	return true;
}

void UAshDialogueSubsystem::Note(const FString& Text)
{
	if (Window.IsValid()) Window->AddNote(Text);
}

void UAshDialogueSubsystem::RefreshServices()
{
	UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	UAshReferenceComponent* R = Speaker.Get();
	const ash::esm::BaseObject* B = S && S->World() && R ? S->World()->findBase(ToUtf8(R->BaseId.ToString())) : nullptr;
	if (!Window.IsValid() || !B || !B->actor) return;
	TArray<FString> Offered;
	if (!B->actor->creature) Offered.Add(TEXT("Persuade"));
	if (B->actor->ai.services & ash::social::kServiceBarterMask) Offered.Add(TEXT("Barter"));
	if (B->actor->ai.services & ash::social::kServiceSpells) Offered.Add(TEXT("Spells"));
	if (B->actor->ai.services & ash::social::kServiceTraining) Offered.Add(TEXT("Training"));
	if (!B->actor->travel.empty()) Offered.Add(TEXT("Travel"));
	if (B->actor->ai.services & ash::social::kServiceRepair) Offered.Add(TEXT("Repair"));
	if (B->actor->ai.services & ash::social::kServiceSpellmaking) Offered.Add(TEXT("Spellmaking"));
	if (B->actor->ai.services & ash::social::kServiceEnchanting) Offered.Add(TEXT("Enchanting"));
	if (AshRide::Sells(B)) Offered.Add(TEXT("Mounts"));
	// A follower whose script has "companion" set will carry things for the player.
	if (ash::script::Locals* L = S->LocalsFor(R))
		if (ash::script::LocalSlot Slot; L->find("companion", Slot) && L->get(Slot) == 1.0) Offered.Add(TEXT("Share"));
	Window->SetServices(Offered);
}

bool UAshDialogueSubsystem::HandleCall(const FString& Fn, UAshReferenceComponent* Self, std::span<const ash::script::Value> Args, double& Result)
{
	Result = 0;
	auto Str = [&](size_t I) { return I < Args.size() && Args[I].isString ? FString(int32(Args[I].text.size()), UTF8_TO_TCHAR(std::string(Args[I].text).c_str())) : FString(); };
	auto Num = [&](size_t I) { return I < Args.size() && !Args[I].isString ? Args[I].number : 0.0; };
	if (Fn.Equals(TEXT("Choice"), ESearchCase::IgnoreCase))
	{
		// Text and number pairs (spec/dialogue.md §9: the topic is asked again with Choice = n).
		// One line of the data (Velanda Omani's, over the forged deed) closes its first answer with ' instead of ", so the first text swallows
		// its number and the second falls into words, with its number last: put together again as it was meant.
		int32 Mark = INDEX_NONE;
		if (Args.size() > 2 && Str(0).FindLastChar(TEXT('\''), Mark) && Str(0).Mid(Mark + 1).TrimStartAndEnd().IsNumeric())
		{
			PendingChoices.Add({Str(0).Left(Mark), FCString::Atoi(*Str(0).Mid(Mark + 1).TrimStartAndEnd())});
			FString Rest = Str(1);
			for (size_t I = 2; I + 1 < Args.size(); ++I) Rest += TEXT(" ") + Str(I);
			PendingChoices.Add({Rest, FCString::Atoi(*Str(Args.size() - 1).TrimStartAndEnd())});
			return true;
		}
		for (size_t I = 0; I + 1 < Args.size(); I += 2) PendingChoices.Add({Str(I), int32(Num(I + 1))});
		return true;
	}
	if (Fn.Equals(TEXT("Goodbye"), ESearchCase::IgnoreCase)) { bGoodbye = true; return true; }
	if (Fn.Equals(TEXT("AddTopic"), ESearchCase::IgnoreCase))
	{
		const FString T = Str(0);
		KnownTopics.Add(T.ToLower());
		TopicNames.FindOrAdd(T.ToLower(), T);
		if (Window.IsValid() && !bInResult) RefreshTopics();
		return true;
	}
	if (Fn.Equals(TEXT("ModDisposition"), ESearchCase::IgnoreCase) || Fn.Equals(TEXT("SetDisposition"), ESearchCase::IgnoreCase))
	{
		if (!Self) return true;
		int32& Change = DispositionChange.FindOrAdd(Self->Key());
		if (Fn.Equals(TEXT("ModDisposition"), ESearchCase::IgnoreCase)) Change += int32(Num(0));
		else Change += int32(Num(0)) - Disposition(Self);
		return true;
	}
	if (Fn.Equals(TEXT("GetDisposition"), ESearchCase::IgnoreCase)) { Result = Disposition(Self); return true; }
	if (Fn.Equals(TEXT("ForceGreeting"), ESearchCase::IgnoreCase))
	{
		if (Self && !IsOpen()) Start(Self, true);
		return true;
	}
	if (HandleFactionCall(Fn, Self, Args, Result)) return true;
	return false;
}

bool UAshDialogueSubsystem::HandleFactionCall(const FString& Fn, UAshReferenceComponent* Self, std::span<const ash::script::Value> Args, double& Result)
{
	auto Is = [&Fn](const TCHAR* Name) { return Fn.Equals(Name, ESearchCase::IgnoreCase); };
	const bool bModRep = Is(TEXT("ModPCFacRep")), bGetRank = Is(TEXT("GetPCRank")), bJoin = Is(TEXT("PCJoinFaction")), bRaise = Is(TEXT("PCRaiseRank")),
		bExpel = Is(TEXT("PCExpell")), bExpelled = Is(TEXT("PCExpelled")), bClear = Is(TEXT("PCClearExpelled"));
	// Of the one they are aimed at: the player, or somebody with a reputation of their own (B-083).
	if (Is(TEXT("GetReputation")) || Is(TEXT("SetReputation")) || Is(TEXT("ModReputation")))
	{
		const int32 By = int32(Args.size() ? Args[0].number : 0);
		const bool bSet = Is(TEXT("SetReputation"));
		if (Is(TEXT("GetReputation"))) Result = Self ? ReputationOf(Self) : Reputation;
		else if (!Self) Reputation = bSet ? By : Reputation + By;
		else if (UAshReferenceState* Kept = GetGameInstance()->GetSubsystem<UAshReferenceState>())
			Kept->StatChanges.FindOrAdd(Self->Key()).Add(TEXT("reputation"), float(bSet ? By : ReputationOf(Self) + By));
		return true;
	}
	if (Is(TEXT("SameFaction")) || Is(TEXT("GetPCFacRep")) || Is(TEXT("SetPCFacRep")) || Is(TEXT("PCLowerRank")) || Is(TEXT("GetFactionReaction")) || Is(TEXT("SetFactionReaction")))
	{
		UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
		const ash::esm::WorldDatabase* D = Sc ? Sc->World() : nullptr;
		if (!D) return true;
		const UAshReferenceComponent* R = Self ? Self : Speaker.Get();
		const ash::esm::BaseObject* B = R ? D->findBase(ToUtf8(R->BaseId.ToString())) : nullptr;
		const std::string Own = B && B->actor ? B->actor->faction : std::string();
		auto Arg = [&](size_t I) { return I < Args.size() && Args[I].isString ? std::string(Args[I].text) : std::string(); };
		if (Is(TEXT("SameFaction"))) { Result = !Own.empty() && D->findFaction(Own) && Factions.member(D->findFaction(Own)->id) ? 1 : 0; return true; }
		if (Is(TEXT("GetFactionReaction")) || Is(TEXT("SetFactionReaction")))
		{
			const ash::esm::FactionData* Of = D->findFaction(Arg(0));
			UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>();
			if (!Of || !State) return true;
			const FString Key = (FromUtf8(Arg(0)) + TEXT("|") + FromUtf8(Arg(1))).ToLower();
			const int32 Stated = ash::social::reaction(*Of, Arg(1));
			if (Is(TEXT("GetFactionReaction"))) Result = Stated + State->Reactions.FindRef(Key);
			else State->Reactions.Add(Key, int32(Args.size() > 2 ? Args[2].number : 0) - Stated);
			return true;
		}
		// The faction named, else the speaker's.
		std::string Id = Arg(Is(TEXT("SetPCFacRep")) ? 1 : 0);
		if (Id.empty()) Id = Own;
		const ash::esm::FactionData* F = Id.empty() ? nullptr : D->findFaction(Id);
		if (!F) return true;
		if (Is(TEXT("GetPCFacRep"))) Result = Factions.reputation(F->id);
		else if (Is(TEXT("SetPCFacRep"))) Factions.modReputation(F->id, int32(Args.size() ? Args[0].number : 0) - Factions.reputation(F->id));
		else Factions.lower(F->id);
		return true;
	}
	if (!bModRep && !bGetRank && !bJoin && !bRaise && !bExpel && !bExpelled && !bClear) return false;
	UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	const ash::esm::WorldDatabase* W = S ? S->World() : nullptr;
	if (!W) return true;
	// The faction named in the call, else the one the NPC the script runs on belongs to.
	const size_t IdArg = bModRep ? 1 : 0;
	std::string Id = IdArg < Args.size() && Args[IdArg].isString ? std::string(Args[IdArg].text) : std::string();
	if (Id.empty())
	{
		const UAshReferenceComponent* R = Self ? Self : Speaker.Get();
		const ash::esm::BaseObject* B = R ? W->findBase(ToUtf8(R->BaseId.ToString())) : nullptr;
		if (B && B->actor) Id = B->actor->faction;
	}
	const ash::esm::FactionData* F = Id.empty() ? nullptr : W->findFaction(Id);
	if (!F) return true;
	const FString Name = FromUtf8(F->name.empty() ? F->id : F->name);
	auto Tell = [this](const FString& Text)
	{
		if (Window.IsValid()) Window->AddNote(Text);
		else if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>()) M->Show(Text);
		UE_LOG(LogAshDialogue, Display, TEXT("%s"), *Text);
	};
	int32 Ranks = 0;
	for (size_t I = 0; I < F->ranks.size(); ++I) if (!F->rankName(int(I)).empty()) Ranks = int32(I) + 1;
	if (bGetRank) Result = Factions.rank(F->id);
	else if (bExpelled) Result = Factions.expelled(F->id) ? 1 : 0;
	else if (bModRep) Factions.modReputation(F->id, Args.size() ? int32(Args[0].number) : 0);
	else if (bJoin)
	{
		if (!Factions.member(F->id)) { Factions.join(F->id); Tell(FString::Printf(TEXT("You have joined the %s."), *Name)); }
	}
	else if (bRaise)
	{
		const int32 Before = Factions.rank(F->id);
		Factions.raise(F->id, FMath::Max(0, Ranks - 1));
		if (Factions.rank(F->id) != Before) Tell(FString::Printf(TEXT("%s: you are now %s."), *Name, *FromUtf8(F->rankName(Factions.rank(F->id)))));
	}
	else if (bExpel) { Factions.expel(F->id); Tell(FString::Printf(TEXT("You have been expelled from the %s."), *Name)); }
	else if (bClear) Factions.clearExpelled(F->id);
	return true;
}

void UAshDialogueSubsystem::AddJournalEntry(const FString& Quest, int32 Index)
{
	UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (!S || !S->DialogueSession()) return;
	if (JournalEntries.ContainsByPredicate([&](const FAshJournalEntry& Had) { return Had.Index == Index && Had.Quest == Quest; })) return;
	ash::dialogue::MapTextVariables Vars;
	FillVariables(Vars);
	FAshJournalEntry E;
	E.Quest = Quest;
	E.Index = Index;
	E.Text = FromUtf8(S->DialogueSession()->journalText(ToUtf8(Quest), Index, Vars));
	if (UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>()) E.Day = Clock->GetDay();
	JournalEntries.Add(E);
	UE_LOG(LogAshDialogue, Display, TEXT("Journal %s %d: %s"), *Quest, Index, *E.Text);
	if (Window.IsValid()) Window->AddNote(TEXT("Your journal has been updated."));
	else if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>()) M->Show(TEXT("Your journal has been updated."));
	if (UAshQuestSubsystem* Q = GetGameInstance()->GetSubsystem<UAshQuestSubsystem>()) Q->Finished();  // tells of what this ends
}

// Ash.Talk <id>: talk to the nearest loaded reference with this id. Ash.Ask <topic>, Ash.Choose <n>, Ash.Goodbye,
// Ash.Journal: drive and inspect conversations from the console (tests).
static UAshDialogueSubsystem* DialogueOf(UWorld* W)
{
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UAshDialogueSubsystem>() : nullptr;
}
static FAutoConsoleCommandWithWorldAndArgs GAshTalkCmd(TEXT("Ash.Talk"), TEXT("Ash.Talk <id>: talk to someone who is here, from any distance"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		UAshReferenceSubsystem* R = UAshReferenceSubsystem::Get(W);
		UAshDialogueSubsystem* D = DialogueOf(W);
		if (!R || !D || !A.Num()) return;
		const FString Id = FString::Join(A, TEXT(" ")).ToLower();
		const TArray<UAshReferenceComponent*> Found = R->Find(FName(*Id));
		// As a player: nobody hidden away can be spoken to.
		UAshReferenceComponent* const* Who = Found.FindByPredicate([](const UAshReferenceComponent* X) { return !X->IsDisabled(); });
		if (Who) D->Start(*Who);
		else UE_LOG(LogAshDialogue, Display, TEXT("%s '%s'"), Found.Num() ? TEXT("Hidden:") : TEXT("No loaded reference"), *Id);
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshJournalCmd(TEXT("Ash.Journal"), TEXT("Ash.Journal: log the journal's entries with their quest ids and numbers"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* W)
	{
		if (UAshDialogueSubsystem* D = DialogueOf(W))
			for (const FAshJournalEntry& E : D->JournalEntries) UE_LOG(LogAshDialogue, Display, TEXT("Day %d, %s %d: %s"), E.Day, *E.Quest, E.Index, *E.Text);
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshGoodbyeCmd(TEXT("Ash.Goodbye"), TEXT("Ash.Goodbye: end the conversation"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* W)
	{
		if (UAshDialogueSubsystem* D = DialogueOf(W)) D->End();
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshAskCmd(TEXT("Ash.Ask"), TEXT("Ash.Ask <topic words...>: ask whoever the player is talking to, known topic or not"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		if (UAshDialogueSubsystem* D = DialogueOf(W)) D->Ask(FString::Join(A, TEXT(" ")));
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshChooseCmd(TEXT("Ash.Choose"), TEXT("Ash.Choose <n>: give the answer with this number (the script's number, not the row)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		if (UAshDialogueSubsystem* D = DialogueOf(W); D && A.Num()) D->Choose(FCString::Atoi(*A[0]));
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshFaceCmd(TEXT("Ash.Face"), TEXT("Ash.Face <id> [distanceCm]: stand in front of a loaded reference, looking at it"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		UAshReferenceSubsystem* R = UAshReferenceSubsystem::Get(W);
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		if (!R || !PC || !PC->GetPawn() || !A.Num()) return;
		TArray<FString> Words = A;
		float Dist = 150.f;
		if (Words.Num() > 1 && Words.Last().IsNumeric()) Dist = FCString::Atof(*Words.Pop());
		const FString Id = FString::Join(Words, TEXT(" ")).ToLower();
		const TArray<UAshReferenceComponent*> Found = R->Find(FName(*Id));
		if (!Found.Num()) { UE_LOG(LogAshDialogue, Display, TEXT("No loaded reference '%s'"), *Id); return; }
		const AActor* T = Found[0]->GetOwner();
		// People face their mesh's +y, a quarter turn from the actor's yaw.
		const FVector At = T->GetActorLocation() + FRotator(0.f, T->GetActorRotation().Yaw - 90.f, 0.f).Vector() * Dist + FVector(0, 0, 92);
		PC->GetPawn()->SetActorLocation(At, false, nullptr, ETeleportType::TeleportPhysics);
		const FRotator Look = (T->GetActorLocation() + FVector(0, 0, 40) - (At + FVector(0, 0, 60))).Rotation();
		PC->SetControlRotation(Look);
	}));

void UAshDialogueSubsystem::AnnounceFinished(const FString& Title)
{
	const FString Note = TEXT("Quest complete: ") + Title;
	UE_LOG(LogAshDialogue, Display, TEXT("%s"), *Note);
	++Announced;
	if (Window.IsValid()) Window->AddNote(Note);
	else if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>()) M->Show(Note);
}

void UAshDialogueSubsystem::ToggleJournal()
{
	UWorld* W = GetGameInstance()->GetWorld();
	APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	if (!GEngine || !GEngine->GameViewport) return;
	if (JournalWindow.IsValid())
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(JournalWindow.ToSharedRef());
		JournalWindow.Reset();
		AshTone::Play(GetGameInstance(), TEXT("book close"));
		if (PC && !IsOpen())
		{
			AshPad::Restore(PC->GetGameInstance());
		}
		return;
	}
	if (IsOpen()) return;  // not over a conversation
	UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	TArray<SAshJournalWindow::FEntry> Entries;
	UAshQuestSubsystem* Quests = GetGameInstance()->GetSubsystem<UAshQuestSubsystem>();
	for (const FAshJournalEntry& J : JournalEntries)
	{
		SAshJournalWindow::FEntry E;
		E.Quest = J.Quest;
		E.Text = J.Text;
		E.Day = J.Day;
		if (S && S->DialogueSession())
		{
			E.QuestName = FromUtf8(S->DialogueSession()->questName(ToUtf8(J.Quest)));
			E.bFinished = S->DialogueSession()->questFinished(ToUtf8(J.Quest), J.Index);
			if (const ash::dialogue::Topic* T = S->DialogueData()->find(ToUtf8(J.Quest))) E.Quest = FromUtf8(T->id);
		}
		if (Quests) E.bFinished = Quests->IsOver(J.Quest);
		Entries.Add(E);
	}
	// The quest the compass is marking shows as followed, chosen or not.
	const UAshMapSubsystem* Map = GetGameInstance()->GetSubsystem<UAshMapSubsystem>();
	const FString Marked = Map ? Map->MarkedQuest() : FString();
	TSharedRef<SAshJournalWindow> Jw = SNew(SAshJournalWindow)
		.Entries(Entries)
		.Heard(Heard)
		.Links([S](const FString& Text)
		{
			TArray<SAshDialogueWindow::FLink> Out;
			if (!S || !S->DialogueSession()) return Out;
			const std::string Said = ToUtf8(Text);
			for (const ash::dialogue::TextSpan& Span : S->DialogueSession()->findLinks(Said))
				Out.Add({CharOffset(Said, Span.begin), CharOffset(Said, Span.end), FromUtf8(Span.topic)});
			return Out;
		})
		.OnClose(FSimpleDelegate::CreateUObject(this, &UAshDialogueSubsystem::ToggleJournal))
		.Followed(Marked.IsEmpty() && Quests ? Quests->Followed() : Marked)
		.OnFollow(SAshJournalWindow::FOnFollow::CreateLambda([this](const FString& Q)
		{
			if (UAshQuestSubsystem* To = GetGameInstance()->GetSubsystem<UAshQuestSubsystem>()) To->Follow(Q);
		}));
	JournalWindow = Jw;
	AshTone::Play(GetGameInstance(), TEXT("book open"));
	GEngine->GameViewport->AddViewportWidgetContent(Jw, 71);
	AshPad::Menu(Jw, 71, TEXT("D-pad: move    A: follow or open    LB / RB: other page    Right stick: scroll    B: back"));
	if (PC)
	{
		PC->SetShowMouseCursor(true);
		FInputModeUIOnly Mode;
		Mode.SetWidgetToFocus(Jw);
		PC->SetInputMode(Mode);
	}
	FSlateApplication::Get().SetKeyboardFocus(Jw);
}

static FAutoConsoleCommandWithWorldAndArgs GAshJournalWindowCmd(TEXT("Ash.JournalWindow"), TEXT("Ash.JournalWindow [quests, or topics [topic]]: open or close the journal window; with topics an open one stays"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		UAshDialogueSubsystem* D = DialogueOf(W);
		if (!D) return;
		const bool bTopics = A.Num() && A[0] == TEXT("topics");
		if (!bTopics || !D->IsJournalOpen()) D->ToggleJournal();
		SAshJournalWindow* J = D->JournalWindowWidget();
		if (!A.Num() || !J) return;
		if (bTopics && A.Num() > 1) J->OpenTopic(FString::Join(TArray<FString>(A.GetData() + 1, A.Num() - 1), TEXT(" ")));
		else J->ShowPage(bTopics ? SAshJournalWindow::EPage::Topics : SAshJournalWindow::EPage::Quests);
	}));
