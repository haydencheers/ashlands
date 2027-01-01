#include "AshMagic.h"
#include "AshBehind.h"
#include "AshOptions.h"
#include "AshAmbience.h"
#include "AshSound.h"
#include "AshWerewolf.h"
#include "AshWorld.h"
#include "AshWanderComponent.h"
#include "AshWear.h"
#include "ash/magic/Making.h"
#include "ash/esm/Actors.h"
#include "AshConjure.h"
#include "AshPerks.h"

#include "AshCells.h"
#include "AshCharacter.h"
#include "AshCombat.h"
#include "AshCombatComponent.h"
#include "AshDoors.h"
#include "AshInventory.h"
#include "AshMessages.h"
#include "AshReference.h"
#include "AshRules.h"
#include "AshScripts.h"
#include "AshSky.h"
#include "AshSpellShow.h"
#include "AshUnits.h"

#include "Components/SceneComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "UObject/UObjectIterator.h"

#include <algorithm>
#include <set>

#include "ash/combat/Combat.h"
#include "ash/esm/WorldDatabase.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshMagic, Log, All);

namespace
{
namespace fx = ash::magic::fx;
FString MgF(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
std::string MgS(const FString& S) { return std::string(TCHAR_TO_UTF8(*S)); }
const FString kPlayerKey(TEXT("player"));
constexpr float kFootCm = 30.f;          // spell areas are given in feet
constexpr float kTouchReach = 260.f;
constexpr float kBoltSpeed = 1500.f;     // cm/s at MGEF speed 1
constexpr float kBoltLife = 3.f;
constexpr int32 kAlchemy = 16;
constexpr int32 kEnchant = 9;
constexpr int32 kEnchantOnce = 0, kEnchantStrike = 1, kEnchantUsed = 2, kEnchantConstant = 3;
constexpr float kChargePerHour = 1.f;    // an item's charge coming back (I)
const FString kItemPrefix(TEXT("item:"));

// Adds the change in modifiers to the numbers in play.
void Shift(ash::combat::Stats& S, const ash::magic::Modifiers& Now, const ash::magic::Modifiers& Was)
{
	for (int32 I = 0; I < ash::character::AttributeCount; ++I) S.attributes[I] += FMath::RoundToInt(Now.attributes[I]) - FMath::RoundToInt(Was.attributes[I]);
	for (int32 I = 0; I < ash::character::kSkillCount; ++I) S.skills[I] += FMath::RoundToInt(Now.skills[I]) - FMath::RoundToInt(Was.skills[I]);
	const float H = Now.health - Was.health, M = Now.magicka - Was.magicka, F = Now.fatigue - Was.fatigue;
	S.maxHealth = FMath::Max(1.f, S.maxHealth + H);
	S.maxMagicka = FMath::Max(0.f, S.maxMagicka + M);
	S.maxFatigue = FMath::Max(0.f, S.maxFatigue + F);
	// A fortified pool fills with it; losing the bonus never kills.
	S.health = H > 0 ? S.health + H : FMath::Min(S.health, S.maxHealth);
	S.magicka = M > 0 ? S.magicka + M : FMath::Min(S.magicka, S.maxMagicka);
	S.fatigue = F > 0 ? S.fatigue + F : FMath::Min(S.fatigue, S.maxFatigue);
}
}  // namespace

UAshMagicSubsystem* UAshMagicSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* W = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	return W && W->GetGameInstance() ? W->GetGameInstance()->GetSubsystem<UAshMagicSubsystem>() : nullptr;
}

void UAshMagicSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (UAshClockSubsystem* Clock = Collection.InitializeDependency<UAshClockSubsystem>()) Clock->HoursPassed.AddUObject(this, &UAshMagicSubsystem::HoursPass);
}

const ash::esm::WorldDatabase* UAshMagicSubsystem::Db() const
{
	const UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	return S ? S->World() : nullptr;
}

void UAshMagicSubsystem::Say(const FString& Text) const
{
	UE_LOG(LogAshMagic, Display, TEXT("%s"), *Text);
	if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>()) M->Show(Text);
}

namespace { constexpr int32 kSoulTrap = 58; }  // MGEF order

bool UAshMagicSubsystem::Works(const std::vector<ash::esm::MagicEffect>& Effects)
{
	// Curing corprus and vampirism are left to the quests that do it.
	for (const ash::esm::MagicEffect& E : Effects)
		if (E.effect >= 0 && E.effect != fx::CureCorprus) return true;
	return false;
}

// ---- What is known ----

TArray<FString> UAshMagicSubsystem::KnownSpells() const
{
	TArray<FString> Out;
	const ash::esm::WorldDatabase* D = Db();
	UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
	const UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (!D || !Ch || !S) return Out;
	for (const std::string& Id : Ch->Pc().spells) Out.AddUnique(MgF(Id).ToLower());
	if (const TSet<FString>* Added = S->SpellsAdded.Find(kPlayerKey))
		for (const FString& Id : *Added) Out.AddUnique(Id.ToLower());
	if (const TSet<FString>* Removed = S->SpellsRemoved.Find(kPlayerKey))
		for (const FString& Id : *Removed) Out.Remove(Id.ToLower());
	return Out;
}

bool UAshMagicSubsystem::Knows(const FString& Id) const { return KnownSpells().Contains(Id.ToLower()); }

void UAshMagicSubsystem::Learn(const FString& Id)
{
	if (UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>())
	{
		S->SpellsAdded.FindOrAdd(kPlayerKey).Add(Id.ToLower());
		S->SpellsRemoved.FindOrAdd(kPlayerKey).Remove(Id.ToLower());
	}
}

// ---- State ----

UAshMagicSubsystem::FState& UAshMagicSubsystem::StateOf(UAshReferenceComponent* Ref)
{
	FState& State = States.FindOrAdd(Ref ? Ref->Key() : kPlayerKey);
	if (Ref && State.Ref.Get() != Ref)
	{
		// Their place was left and entered again: the numbers they fight with are new, without what is at work on them.
		State.bBack = State.bBack || !State.Effects.list.empty();
		State.Applied = {};
	}
	State.Ref = Ref;
	const ash::esm::WorldDatabase* D = Db();
	if (Ref && !State.bInnate && D)
	{
		State.bInnate = true;
		UpdateActorInnate(Ref);
	}
	return States.FindChecked(Ref ? Ref->Key() : kPlayerKey);
}

void UAshMagicSubsystem::ScriptEffect(UAshReferenceComponent* Ref, int32 Effect, float Magnitude, bool bSet)
{
	FState& State = StateOf(Ref);
	const std::string Source = "script:" + std::to_string(Effect);
	for (ash::magic::Active& A : State.Effects.list)
		if (A.source == Source) { A.magnitude = bSet ? Magnitude : A.magnitude + Magnitude; return; }
	ash::magic::Active A;
	A.effect = Effect;
	A.magnitude = Magnitude;
	A.constant = true;
	A.source = Source;
	State.Effects.list.push_back(A);
}

void UAshMagicSubsystem::ScriptRemove(UAshReferenceComponent* Ref, int32 Effect, const FString& Source)
{
	FState& State = StateOf(Ref);
	if (Effect >= 0) State.Effects.removeEffect(Effect);
	else State.Effects.removeSource(TCHAR_TO_UTF8(*Source.ToLower()));
}

void UAshMagicSubsystem::UpdateActorInnate(UAshReferenceComponent* Ref)
{
	const ash::esm::WorldDatabase* D = Db();
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	FState* State = Ref ? States.Find(Ref->Key()) : nullptr;
	if (!D || !Sc || !State) return;
	std::set<std::string> Have;
	auto Keep = [&](const std::string& Source, const std::vector<ash::esm::MagicEffect>& Effects) {
		Have.insert(Source);
		if (!State->Effects.hasSource(Source)) State->Effects.add(Source, Effects, ash::magic::kRangeSelf, [this] { return Random(); }, true, false);
	};
	for (const FString& Id : Sc->ActorSpells(Ref))
		if (const ash::esm::SpellData* Sp = D->findSpell(MgS(Id)); Sp && Sp->type != ash::magic::kSpell && Sp->type != ash::magic::kPower)
			Keep("innate:" + MgS(Id.ToLower()), Sp->effects);
	const UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
	if (UAshCombatComponent* C = Ref->GetOwner() ? Ref->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr; C && Cb)
		for (const FString& Id : Cb->ActorArmor(C))
			if (const ash::esm::EnchantmentData* En = EnchantmentOf(Id); En && En->type == kEnchantConstant)
				Keep("innate:" + MgS(Id.ToLower()), En->effects);
	// Rings, amulets and clothes that work by being worn.
	if (UAshInventorySubsystem* Bag = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>())
		if (const ash::items::Inventory* Has = Bag->InventoryIfBuilt(Ref->Key()); Has && D)
			for (const ash::items::ItemStack& Stack : Has->stacks())
				if (const ash::esm::BaseObject* B = D->findItem(Stack.id); B && B->wearable && !B->wearable->armor)
					if (const ash::esm::EnchantmentData* En = EnchantmentOf(MgF(Stack.id)); En && En->type == kEnchantConstant) Keep("innate:" + Stack.id, En->effects);
	auto& List = State->Effects.list;
	List.erase(std::remove_if(List.begin(), List.end(), [&Have](const ash::magic::Active& A)
		{ return A.source.rfind("innate:", 0) == 0 && !Have.count(A.source); }), List.end());
}

// Whole days since the player caught corprus; noted among the switches a save keeps.
int32 UAshMagicSubsystem::CorprusDays()
{
	UAshReferenceState* Kept = GetGameInstance()->GetSubsystem<UAshReferenceState>();
	const UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>();
	if (!Kept || !Clock) return 0;
	const float Now = Clock->GetElapsedHours();
	for (const FString& Flag : Kept->Flags)
		if (Flag.StartsWith(TEXT("corprus|"))) return FMath::Clamp(FMath::FloorToInt((Now - FCString::Atof(*Flag.RightChop(8))) / 24.f), 0, 100);
	Kept->Flags.Add(FString::Printf(TEXT("corprus|%.2f"), Now));
	return 0;
}

// Abilities and diseases work for as long as they are known.
void UAshMagicSubsystem::UpdateInnate()
{
	const ash::esm::WorldDatabase* D = Db();
	if (!D) return;
	FState& Me = StateOf(nullptr);
	std::set<std::string> Have;
	bool bCorprus = false;
	for (const FString& Id : KnownSpells())
	{
		const ash::esm::SpellData* Sp = D->findSpell(MgS(Id));
		if (!Sp || Sp->type == ash::magic::kSpell || Sp->type == ash::magic::kPower) continue;
		const std::string Source = "innate:" + MgS(Id);
		Have.insert(Source);
		// Corprus grows with every day it is borne: what it takes and what it gives alike.
		if (ash::magic::isCorprus(*Sp))
		{
			bCorprus = true;
			// Resistance to it slows what it does; it takes nothing back.
			const float Times = ash::magic::corprusGrowth(CorprusDays(), Me.Effects.total(fx::ResistCorprus) - Me.Effects.total(fx::WeaknessCorprus));
			if (FMath::Abs(Times - CorprusSeen) > 0.01f || !Me.Effects.hasSource(Source))
			{
				CorprusSeen = Times;
				std::vector<ash::esm::MagicEffect> Grown = Sp->effects;
				for (ash::esm::MagicEffect& E : Grown) if (E.effect != fx::Corprus) { E.magnitudeMin = FMath::RoundToInt(E.magnitudeMin * Times); E.magnitudeMax = FMath::RoundToInt(E.magnitudeMax * Times); }
				Me.Effects.removeSource(Source);
				Me.Effects.add(Source, Grown, ash::magic::kRangeSelf, [this] { return Random(); }, true, false);
			}
			continue;
		}
		if (!Me.Effects.hasSource(Source))
			Me.Effects.add(Source, Sp->effects, ash::magic::kRangeSelf, [this] { return Random(); }, true, false);
	}
	if (!bCorprus)
		if (UAshReferenceState* Kept = GetGameInstance()->GetSubsystem<UAshReferenceState>())
			for (auto It = Kept->Flags.CreateIterator(); It; ++It) if (It->StartsWith(TEXT("corprus|"))) It.RemoveCurrent();
	if (const UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>())
		for (const auto& [Slot, Id] : Inv->Equipped)
		{
			const ash::esm::EnchantmentData* En = EnchantmentOf(Id);
			if (!En || En->type != kEnchantConstant) continue;
			const std::string Source = "innate:" + MgS(Id.ToLower());
			Have.insert(Source);
			if (!Me.Effects.hasSource(Source))
				Me.Effects.add(Source, En->effects, ash::magic::kRangeSelf, [this] { return Random(); }, true, false);
		}
	auto& List = Me.Effects.list;
	List.erase(std::remove_if(List.begin(), List.end(), [&Have](const ash::magic::Active& A)
		{ return A.source.rfind("innate:", 0) == 0 && !Have.count(A.source); }), List.end());
}

float UAshMagicSubsystem::Total(int32 Effect, const UAshReferenceComponent* Ref) const
{
	const FState* S = States.Find(Ref ? Ref->Key() : kPlayerKey);
	return S ? S->Effects.total(Effect) : 0.f;
}

const std::vector<ash::magic::Active>* UAshMagicSubsystem::OnThem(const UAshReferenceComponent* Ref) const
{
	const FState* S = States.Find(Ref ? Ref->Key() : kPlayerKey);
	return S ? &S->Effects.list : nullptr;
}

float UAshMagicSubsystem::NormalWeaponResist(UAshReferenceComponent* Ref)
{
	StateOf(Ref);  // an actor nothing has touched yet still has its innate abilities
	constexpr int32 kWeakness = 36, kResist = 98;
	return FMath::Clamp((Total(kResist, Ref) - Total(kWeakness, Ref)) / 100.f, 0.f, 1.f);
}

TArray<FString> UAshMagicSubsystem::Describe() const
{
	TArray<FString> Out;
	if (const FState* S = States.Find(kPlayerKey))
		for (const ash::magic::Active& A : S->Effects.list)
		{
			FString Line = UTF8_TO_TCHAR(ash::magic::effectName(A.effect));
			const bool bAttribute = A.effect == fx::FortifyAttribute || A.effect == fx::DrainAttribute || A.effect == fx::DamageAttribute || A.effect == fx::RestoreAttribute;
			if (A.arg >= 0 && bAttribute) Line += FString::Printf(TEXT(" (%s)"), UTF8_TO_TCHAR(ash::character::attributeName(A.arg)));
			else if (A.arg >= 0 && A.arg < ash::character::kSkillCount) Line += FString::Printf(TEXT(" (%s)"), UTF8_TO_TCHAR(ash::character::skillName(A.arg)));
			if (A.magnitude > 1.f) Line += FString::Printf(TEXT(" %d"), FMath::RoundToInt(A.magnitude));
			if (!A.constant) Line += FString::Printf(TEXT(" (%d s)"), FMath::CeilToInt(A.remaining));
			Out.Add(Line);
		}
	return Out;
}

TArray<FAshWorking> UAshMagicSubsystem::Working() const
{
	TArray<FAshWorking> Out;
	const FState* S = States.Find(kPlayerKey);
	const ash::esm::WorldDatabase* D = Db();
	const UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	if (!S || !D || !Inv) return Out;
	for (const ash::magic::Active& A : S->Effects.list)
	{
		FAshWorking W;
		W.What = UTF8_TO_TCHAR(ash::magic::effectName(A.effect));
		const bool bAttribute = W.What.Contains(TEXT("Attribute"));
		if (A.arg >= 0 && bAttribute) W.What.ReplaceInline(TEXT("Attribute"), UTF8_TO_TCHAR(ash::character::attributeName(A.arg)));
		else if (A.arg >= 0 && A.arg < ash::character::kSkillCount) W.What.ReplaceInline(TEXT("Skill"), UTF8_TO_TCHAR(ash::character::skillName(A.arg)));
		if (A.magnitude > 1.f) W.What += FString::Printf(TEXT(" %d"), FMath::RoundToInt(A.magnitude));
		if (!A.constant) W.Left = FMath::Max(0.f, A.remaining);
		W.bHarm = ash::magic::harmful(A.effect);
		FString Id = MgF(A.source);
		Id.RemoveFromStart(TEXT("innate:"));
		if (const ash::esm::SpellData* Sp = D->findSpell(MgS(Id))) W.From = Sp->name.empty() ? FString() : MgF(Sp->name);
		else if (D->findItem(MgS(Id))) W.From = Inv->DisplayName(Id);
		Out.Add(W);
	}
	return Out;
}

float UAshMagicSubsystem::PowerWait(const FString& Id) const
{
	const float* Used = PowerUsedAt.Find(Id.ToLower());
	const UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>();
	return Used && Clock ? FMath::Max(0.f, 24.f - (Clock->GetElapsedHours() - *Used)) : 0.f;
}

bool UAshMagicSubsystem::CanForget(const FString& Id) const
{
	const ash::esm::WorldDatabase* D = Db();
	const ash::esm::SpellData* Sp = D ? D->findSpell(MgS(Id)) : nullptr;
	UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
	if (!Sp || !Ch || Sp->type != ash::magic::kSpell || !Knows(Id)) return false;
	for (const std::string& Born : Ch->Pc().spells) if (MgF(Born).Equals(Id, ESearchCase::IgnoreCase)) return false;
	return true;
}

void UAshMagicSubsystem::Forget(const FString& Id)
{
	UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (!S || !CanForget(Id)) return;
	const FString Low = Id.ToLower();
	S->SpellsAdded.FindOrAdd(kPlayerKey).Remove(Low);
	S->SpellsRemoved.FindOrAdd(kPlayerKey).Add(Low);
	if (Selected == Low) Selected.Reset();
	if (UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>())
		for (auto It = State->QuickKeys.CreateIterator(); It; ++It) if (It->Value == TEXT("spell:") + Low) It.RemoveCurrent();
	UE_LOG(LogAshMagic, Display, TEXT("Forgot %s"), *Low);
}

void UAshMagicSubsystem::Clear()
{
	States.Reset();
	for (const FAshBolt& B : Bolts)
		if (B.Actor) B.Actor->Destroy();
	Bolts.Reset();
	Move = {};
	PowerUsedAt.Reset();
	ChargeUsed.Reset();
	ChargedAt = -1.f;
	MarkMap.Reset();
	MarkMap2.Reset();
	BladePoison.Reset();
	BladeStrokes = 0;
	InnateIn = 0.f;
}

// ---- The mind ----

namespace
{
constexpr uint8 kCalm = 1, kFrenzy = 2, kFear = 4, kCourage = 8, kCommand = 16;
uint8 MindOf(int32 Effect)
{
	switch (Effect)
	{
	case fx::CalmHumanoid: case fx::CalmCreature: return kCalm;
	case fx::FrenzyHumanoid: case fx::FrenzyCreature: return kFrenzy;
	case 53: case 54: case 101: return kFear;  // demoralize, turn undead
	case 55: case 56: return kCourage;
	case 118: case 119: return kCommand;
	default: return 0;
	}
}
}  // namespace

bool UAshMagicSubsystem::Sways(const UAshReferenceComponent& Who, int32 Effect, float Strength) const
{
	const ash::esm::WorldDatabase* D = Db();
	const ash::esm::BaseObject* B = D ? D->findBase(MgS(Who.BaseId.ToString())) : nullptr;
	UAshCombatComponent* A = Who.GetOwner() ? Who.GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
	if (!B || !B->actor || !A) return false;
	const bool bCreature = B->type == ash::esm::BaseType::Creature;
	if (Effect == 101) { if (!bCreature || !B->actor->creature || B->actor->creature->type != 2) return false; }
	else if (bCreature != (Effect == fx::CalmCreature || Effect == fx::FrenzyCreature || Effect == 54 || Effect == 56 || Effect == 118)) return false;
	return float(A->GetStats().level) <= Strength;
}

void UAshMagicSubsystem::UpdateMind(FState& State, UAshCombatComponent& Actor)
{
	uint8 Now = 0;
	for (const ash::magic::Active& A : State.Effects.list) Now |= MindOf(A.effect);
	const uint8 Began = Now & ~State.Mind, Ended = State.Mind & ~Now;
	State.Mind = Now;
	const APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController();
	APawn* Player = PC ? PC->GetPawn() : nullptr;
	AActor* Me = Actor.GetOwner();
	UAshWanderComponent* Wc = Me->FindComponentByClass<UAshWanderComponent>();
	if ((Now & (kCalm | kCommand)) && Actor.IsFighting() && (!(Now & kCommand) || Actor.GetTarget() == Player)) Actor.StopCombat();
	if (Began & kCommand)
		if (Wc && Player) Wc->AiFollow(Player, 0.f);
	if ((Ended & kCommand) && Wc) Wc->AiWander(512.f, 0.f);
	if (Now & kFrenzy)
	{
		// At whoever is nearest, friend or not.
		if (!Actor.IsFighting() && !(Now & kCalm))
		{
			AActor* Nearest = Player;
			double Far = Player ? FVector::Dist(Player->GetActorLocation(), Me->GetActorLocation()) : 1e9;
			for (UAshCombatComponent* Other : UAshCombatComponent::All(Me->GetWorld()))
				if (Other != &Actor && !Other->IsDead())
					if (const double Dist = FVector::Dist(Other->GetOwner()->GetActorLocation(), Me->GetActorLocation()); Dist < Far && Dist < 1500.0) { Far = Dist; Nearest = Other->GetOwner(); }
			if (Nearest && Far < 2500.0) Actor.StartCombat(Nearest);
		}
	}
	else if (Ended & kFrenzy) Actor.StopCombat();
	if ((Now & kFear) && Player) { if (!Actor.IsFleeing()) Actor.Demoralize(Player); }
	else if (Ended & kFear) Actor.CalmDown();
	if (Now & kCourage) Actor.Rally();
	else if (Ended & kCourage) Actor.CalmDown();
}

bool UAshMagicSubsystem::HoldsPeace(const UAshReferenceComponent* Who) const
{
	const FState* S = Who ? States.Find(Who->Key()) : nullptr;
	return S && (S->Mind & (kCalm | kCommand)) != 0;
}

void UAshMagicSubsystem::BreakCalm(const UAshReferenceComponent* Who)
{
	FState* S = Who ? States.Find(Who->Key()) : nullptr;
	if (!S || !(S->Mind & kCalm)) return;
	S->Effects.removeEffect(fx::CalmHumanoid);
	S->Effects.removeEffect(fx::CalmCreature);
	S->Mind &= ~kCalm;
}

void UAshMagicSubsystem::Reveal(bool bAttack)
{
	FState* S = States.Find(kPlayerKey);
	if (!S) return;
	auto& List = S->Effects.list;
	// One thing taken, opened or asked is borne, by who has the practice; an attack never is.
	if (!bAttack && !bBorne && S->Effects.has(fx::Invisibility) && AshPerks::Has(GetGameInstance(), AshPerks::Illusion, 100)) { bBorne = true; return; }
	const size_t Before = List.size();
	List.erase(std::remove_if(List.begin(), List.end(), [](const ash::magic::Active& A) { return !A.constant && A.effect == fx::Invisibility; })
, List.end());
	if (List.size() != Before) UE_LOG(LogAshMagic, Display, TEXT("The player can be seen again"));
}

// ---- Time ----

void UAshMagicSubsystem::Apply(const FString& Key, FState& State, float DeltaTime)
{
	UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
	if (!Cb) return;
	const ash::magic::Pulse P = State.Effects.tick(DeltaTime);
	ash::magic::Modifiers Now = State.Effects.modifiers();
	UAshCombatComponent* Actor = nullptr;
	if (Key != kPlayerKey)
	{
		UAshReferenceComponent* R = State.Ref.Get();
		Actor = R && R->GetOwner() ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
		if (Actor && Actor->IsDead() && !State.Effects.list.empty())
		{
			State.Effects.list.clear();  // what was conjured for them does not stay with the body
			AshConjure::Bind(GetGameInstance(), *R, State.Effects.list);
		}
		if (!Actor || Actor->IsDead()) return;
	}
	else if (Cb->IsPlayerDead()) return;
	ash::combat::Stats& S = Actor ? Actor->GetStats() : Cb->PlayerStats();
	const float Was = S.health;
	// Nothing sinks below nothing (B-086): what is taken stops there.
	for (int32 I = 0; I < ash::character::AttributeCount; ++I) Now.attributes[I] = FMath::Max(Now.attributes[I], -float(S.attributes[I] - FMath::RoundToInt(State.Applied.attributes[I])));
	for (int32 I = 0; I < ash::character::kSkillCount; ++I) Now.skills[I] = FMath::Max(Now.skills[I], -float(S.skills[I] - FMath::RoundToInt(State.Applied.skills[I])));
	// Magicka and fatigue follow the attributes they are made of (B-039).
	{
		namespace ch = ash::character;
		float Mult = 1.f, More = 0.f;
		if (const ash::esm::WorldDatabase* D = Db(); D && !Actor)
			if (UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>())
			{
				Mult = ch::magickaMultiplier(*D, Ch->Pc());
				for (const ash::magic::Active& A : State.Effects.list)  // race and birthsign are in the multiplier already
					if (A.effect == fx::FortifyMaximumMagicka && !(A.source.rfind("innate:", 0) == 0 && D->findSpell(A.source.substr(7)))) More += A.magnitude / 10.f;
			}
		const float Mind = float(S.attributes[ch::Intelligence] - FMath::RoundToInt(State.Applied.attributes[ch::Intelligence]));
		Now.magicka += FMath::RoundToFloat(Now.attributes[ch::Intelligence]) * (Mult + More) + Mind * More;
		for (const int32 A : {int32(ch::Strength), int32(ch::Willpower), int32(ch::Agility), int32(ch::Endurance)}) Now.fatigue += FMath::RoundToFloat(Now.attributes[A]);
	}
	Shift(S, Now, State.Applied);
	State.Applied = Now;
	if (Actor && State.bBack) S.health = FMath::Min(Was, S.maxHealth);
	State.bBack = false;

	S.magicka = FMath::Clamp(S.magicka + P.magicka, 0.f, FMath::Max(S.maxMagicka, S.magicka));
	S.fatigue = FMath::Clamp(S.fatigue + P.fatigue, 0.f, FMath::Max(S.maxFatigue, S.fatigue));
	if (P.health > 0.f) S.health = FMath::Min(S.health + P.health, FMath::Max(S.maxHealth, S.health));
	// What was absorbed goes to whoever cast it: the player, or another.
	if (Actor && State.bTheirs)
	{
		UAshCombatComponent* Taker = State.HurtBy.IsValid() ? State.HurtBy->FindComponentByClass<UAshCombatComponent>() : nullptr;
		if (Taker && !Taker->IsDead())
		{
			ash::combat::Stats& Theirs = Taker->GetStats();
			Theirs.health = FMath::Min(Theirs.health + P.healthToCaster, Theirs.maxHealth);
			Theirs.magicka = FMath::Min(Theirs.magicka + P.magickaToCaster, Theirs.maxMagicka);
			Theirs.fatigue = FMath::Min(Theirs.fatigue + P.fatigueToCaster, Theirs.maxFatigue);
		}
	}
	else if (Actor && (P.healthToCaster > 0.f || P.magickaToCaster > 0.f || P.fatigueToCaster > 0.f))
	{
		ash::combat::Stats& Mine = Cb->PlayerStats();
		Mine.health = FMath::Min(Mine.health + P.healthToCaster, Mine.maxHealth);
		Mine.magicka = FMath::Min(Mine.magicka + P.magickaToCaster + (AshPerks::Has(GetGameInstance(), AshPerks::Mysticism, 100) ? 0.5f * (P.healthToCaster + P.fatigueToCaster) : 0.f), Mine.maxMagicka);
		Mine.fatigue = FMath::Min(Mine.fatigue + P.fatigueToCaster, Mine.maxFatigue);
	}
	// And a creature that absorbs from the player gains what it takes.
	if (!Actor && State.HurtBy.IsValid() && (P.healthToCaster > 0.f || P.magickaToCaster > 0.f || P.fatigueToCaster > 0.f))
		if (UAshCombatComponent* Taker = State.HurtBy->FindComponentByClass<UAshCombatComponent>(); Taker && !Taker->IsDead())
		{
			ash::combat::Stats& Theirs = Taker->GetStats();
			Theirs.health = FMath::Min(Theirs.health + P.healthToCaster, Theirs.maxHealth);
			Theirs.magicka = FMath::Min(Theirs.magicka + P.magickaToCaster, Theirs.maxMagicka);
			Theirs.fatigue = FMath::Min(Theirs.fatigue + P.fatigueToCaster, Theirs.maxFatigue);
		}
	if (P.health < 0.f)
	{
		const float Harm = -P.health * (!Actor && State.HurtBy.IsValid() ? AshOptions::Difficulty() : 1.f)  // somebody's spell, as with their blows
			* (!Actor && AshPerks::Has(GetGameInstance(), AshPerks::Unarmored, 50) && AshPerks::Bare(GetGameInstance()) ? 0.9f : 1.f);
		if (!Actor) Cb->HurtPlayer(bPassing ? FMath::Clamp(Harm, 0.f, FMath::Max(0.f, S.health - 1.f)) : Harm);
		else { State.PendingDamage -= P.health; }
	}
	if (Actor)
	{
		// The sun burns whoever it burns, not only the player; the harm is whoever's spell it is.
		if (State.Effects.has(fx::SunDamage) && !bPassing && SunShines())
			for (const ash::magic::Active& A : State.Effects.list)
				if (A.effect == fx::SunDamage) (A.constant ? State.PendingSun : State.PendingDamage) += A.magnitude * DeltaTime;  // what they wear or are is nobody's blow
		if (State.PendingSun > 0.f && State.PendingFor >= 0.5f)
		{
			const float Damage = State.PendingSun;
			State.PendingSun = 0.f;
			Cb->DeliverSpellDamage(nullptr, Actor->GetOwner(), Damage);
			if (Actor->IsDead()) return;
			if (State.PendingDamage <= 0.f) State.PendingFor = 0.f;
		}
		if (const UAshReferenceComponent* Who = State.Ref.Get()) Actor->SetLaden(TooHeavy(*Who, *Actor, State.Effects));
		State.PendingFor += DeltaTime;
		bool bStill = false;
		for (const ash::magic::Active& A : State.Effects.list) bStill |= !A.constant;
		if (State.PendingDamage > 0.f && (State.PendingFor >= 0.5f || !bStill))
		{
			APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController();
			const float Damage = State.PendingDamage;
			State.PendingDamage = 0.f;
			State.PendingFor = 0.f;
			Cb->DeliverSpellDamage(State.HurtBy.IsValid() ? State.HurtBy.Get() : PC && !State.bTheirs ? PC->GetPawn() : nullptr, Actor->GetOwner(), Damage);
		}
		// Paralysis stops them where they stand.
		Actor->GetOwner()->CustomTimeDilation = State.Effects.has(fx::Paralyze) ? 0.f : 1.f;
		UpdateMind(State, *Actor);
		if (UAshReferenceComponent* Who = State.Ref.Get())
		{
			uint32 Bound = 0;
			for (const ash::magic::Active& A : State.Effects.list) if (AshConjure::IsBound(A.effect)) Bound |= 1u << (A.effect - 120);
			if (Bound != State.Bound && AshConjure::Bind(GetGameInstance(), *Who, State.Effects.list)) Actor->Rearm();
			State.Bound = Bound;
		}
	}
}

void UAshMagicSubsystem::HoursPass(float Hours)
{
	const UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>();
	if (!Clock || Hours <= 0.f || !Db()) return;
	TGuardValue<bool> Passing(bPassing, true);
	const float Seconds = Clock->SecondsOf(Hours);
	TArray<FString> Keys;
	States.GetKeys(Keys);
	for (const FString& Key : Keys)
		if (FState* S = States.Find(Key)) Apply(Key, *S, Seconds);
	UpdateFoeSummons(Seconds);
	UpdateMovement();
	UE_LOG(LogAshMagic, Display, TEXT("%.1f hours pass: %.0f s for what is at work"), Hours, Seconds);
}

float UAshMagicSubsystem::HoursOfRest(float Hours, float HealthPerHour) const
{
	const UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>();
	UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
	const FState* Mine = States.Find(kPlayerKey);
	if (!Clock || !Cb || !Mine) return Hours;
	const ash::combat::Stats& S = Cb->PlayerStats();
	const float Hour = Clock->SecondsOf(1.f);
	return Mine->Effects.secondsUntil(S.health, S.maxHealth, HealthPerHour / Hour, FMath::Max(5.f, S.maxHealth * 0.1f), Hours * Hour) / Hour;
}

bool UAshMagicSubsystem::SunShines() const
{
	const UWorld* W = GetGameInstance()->GetWorld();
	const UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>();
	return W && Clock && FAshCellBuilder::IsUnderSky(W) && Clock->GetHour() > 6.f && Clock->GetHour() < 20.f;
}

bool UAshMagicSubsystem::TooHeavy(const UAshReferenceComponent& Who, UAshCombatComponent& Actor, const ash::magic::Effects& On) const
{
	const ash::esm::WorldDatabase* D = Db();
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	const float More = On.total(fx::Burden);
	if (More <= 0.f || !D || !Inv) return false;  // nobody sets out with more than they can carry
	return Inv->InventoryOf(&Who).totalWeight(*D) + More - On.total(fx::Feather) > 5.f * float(Actor.GetStats().attributes[ash::character::Strength]);  // fEncumbranceStrMult
}

void UAshMagicSubsystem::Tick(float DeltaTime)
{
	UWorld* W = GetGameInstance()->GetWorld();
	APlayerController* PC = W && W->HasBegunPlay() ? W->GetFirstPlayerController() : nullptr;
	UAshScriptSubsystem* Scripts = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (!PC || !PC->GetPawn() || !Scripts || Scripts->IsMenuMode() || !Db()) return;  // nothing moves in menus
	if (const UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>())
	{
		const float Now = Clock->GetElapsedHours(), Back = ChargedAt < 0.f ? 0.f : FMath::Max(0.f, Now - ChargedAt) * kChargePerHour * (AshPerks::Has(GetGameInstance(), AshPerks::Enchant, 50) ? 1.5f : 1.f);
		ChargedAt = Now;
		for (auto It = ChargeUsed.CreateIterator(); It; ++It)
			if ((It.Value() -= Back) <= 0.f) It.RemoveCurrent();
	}
	if (const float Burn = Total(fx::SunDamage); Burn > 0.f && SunShines())
		if (UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>()) Cb->HurtPlayer(Burn * DeltaTime);
	if (CastTime >= 0.f)
	{
		const float Before = CastTime;
		CastTime += DeltaTime;
		if (Before < kCastRelease && CastTime >= kCastRelease) Cast();
		if (CastTime >= kCastEnd) CastTime = -1.f;
	}
	if (UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>(); Cb && !Cb->IsPlayerDead())
		if (ash::combat::Stats& S = Cb->PlayerStats(); S.magicka < S.maxMagicka) S.magicka = FMath::Min(S.maxMagicka, S.magicka + MagickaReturn() * DeltaTime);
	InnateIn -= DeltaTime;
	if (InnateIn <= 0.f)
	{
		InnateIn = 1.f;
		UpdateInnate();
		for (UAshCombatComponent* C : UAshCombatComponent::All(W))
			if (UAshReferenceComponent* Who = C->GetOwner()->FindComponentByClass<UAshReferenceComponent>(); Who && !C->IsDead())
			{
				StateOf(Who);
				UpdateActorInnate(Who);
			}
	}
	TArray<FString> Keys;
	States.GetKeys(Keys);
	for (const FString& Key : Keys)
		if (FState* S = States.Find(Key)) Apply(Key, *S, DeltaTime);
	UpdateMovement();
	static const std::vector<ash::magic::Active> kNone;
	const FState* Mine = States.Find(kPlayerKey);
	AshConjure::Update(GetGameInstance(), Mine ? Mine->Effects.list : kNone);

	UpdateFoeSummons(DeltaTime);
	for (int32 I = Bolts.Num() - 1; I >= 0; --I)
	{
		FAshBolt& B = Bolts[I];
		if (!B.Actor || B.Actor->GetWorld() != W) { Bolts.RemoveAt(I); continue; }
		const FVector From = B.Actor->GetActorLocation(), To = From + B.Velocity * DeltaTime;
		B.Age += DeltaTime;
		FHitResult Hit;
		FCollisionQueryParams Q(TEXT("AshBolt"), false, B.Caster.IsValid() ? B.Caster.Get() : static_cast<AActor*>(PC->GetPawn()));
		Q.AddIgnoredActor(B.Actor);
		const bool bHit = W->SweepSingleByChannel(Hit, From, To, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(15.f), Q);
		if (!bHit && B.Age < kBoltLife) { B.Actor->SetActorLocation(To); continue; }
		const FAshBolt Done = B;
		Bolts.RemoveAt(I);
		if (bHit && !Done.Caster.IsExplicitlyNull())
		{
			// An actor's spell is meant for the player: a direct hit, or near enough for its area.
			int32 Area = 0;
			for (const ash::esm::MagicEffect& E : Done.Effects)
				if (E.range == ash::magic::kRangeTarget) Area = FMath::Max(Area, int32(E.area));
			if (Hit.GetActor() == PC->GetPawn() || FVector::Dist(PC->GetPawn()->GetActorLocation(), Hit.ImpactPoint) <= Area * kFootCm)
			{
				LandOnPlayer(Done.Effects, ash::magic::kRangeTarget, Done.Source, Done.Caster.Get());
				Flash(Hit.ImpactPoint, Done.Effects, ash::magic::kRangeTarget, true);
			}
			else if (AActor* Other = Hit.GetActor(); Other && Other->FindComponentByClass<UAshCombatComponent>())
			{
				Affect(Other, Done.Effects, ash::magic::kRangeTarget, Done.Source, Done.Caster.Get());
				Flash(Hit.ImpactPoint, Done.Effects, ash::magic::kRangeTarget, true);
			}
		}
		else if (bHit) Burst(Hit.ImpactPoint, Hit.GetActor(), Done.Effects, Done.Source);
		if (UAshSpellShowSubsystem* Looks = UAshSpellShowSubsystem::Get(W)) Looks->Land(Done.Actor);
		Done.Actor->Destroy();
	}
}

void UAshMagicSubsystem::UpdateMovement()
{
	FAshMagicMovement M;
	if (const FState* S = States.Find(kPlayerKey))
	{
		const ash::magic::Effects& E = S->Effects;
		M.Swim = 1.f + E.total(fx::SwiftSwim) / 100.f;
		M.Jump = 1.f + E.total(fx::Jump) / 50.f;
		const UAshReferenceState* RS = GetGameInstance()->GetSubsystem<UAshReferenceState>();
		M.bLevitate = E.has(fx::Levitate) && !(RS && RS->Forbidden.Contains(TEXT("levitate")));
		M.Speed = M.bLevitate ? FMath::Clamp(0.5f + E.total(fx::Levitate) / 50.f, 0.5f, 3.f) : 1.f;
		M.bWaterWalk = E.has(fx::WaterWalking);
		M.bWaterBreath = E.has(fx::WaterBreathing);
		if (Move.bLevitate && !M.bLevitate && AshPerks::Has(GetGameInstance(), AshPerks::Alteration, 50)) SoftUntil = FPlatformTime::Seconds() + 8.0;
		M.bSlowFall = E.has(fx::SlowFall) || FPlatformTime::Seconds() < SoftUntil;
		M.bParalyzed = E.has(fx::Paralyze);
		M.NightEye = E.total(fx::NightEye);
		M.Light = E.total(fx::Light);
	}
	Move = M;
}

// ---- Arriving ----

bool UAshMagicSubsystem::OnceADay(const FString& What)
{
	const UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>();
	const float Now = Clock ? Clock->GetElapsedHours() : 0.f;
	if (const float* Last = PowerUsedAt.Find(What); Last && Now - *Last < 24.f) return false;
	PowerUsedAt.Add(What, Now);
	return true;
}

void UAshMagicSubsystem::Wound(AActor* Of)
{
	ash::esm::MagicEffect E;
	E.effect = 23;  // Damage Health
	E.skill = E.attribute = -1;
	E.range = ash::magic::kRangeTouch;
	E.magnitudeMin = 1;
	E.magnitudeMax = 2;
	E.duration = 6;
	Affect(Of, {E}, ash::magic::kRangeTouch, TEXT("wound"));
}

void UAshMagicSubsystem::AffectSelf(const std::vector<ash::esm::MagicEffect>& Given, const FString& Source)
{
	// What practice adds to it (AshPerks): to spells, and to potions what is said of potions.
	std::vector<ash::esm::MagicEffect> Effects = Given;
	UGameInstance* GI = GetGameInstance();
	if (const ash::esm::WorldDatabase* Records = Db(); Records && AshRules::IsNew(EAshRule::Perks))
	{
		const bool bSpell = Records->findSpell(MgS(Source)) != nullptr;
		const ash::esm::BaseObject* From = bSpell ? nullptr : Records->findItem(MgS(Source));
		const UAshCombatSubsystem* Cb = GI->GetSubsystem<UAshCombatSubsystem>();
		for (ash::esm::MagicEffect& E : Effects)
		{
			if (E.range != ash::magic::kRangeSelf) continue;
			if (E.effect == fx::Invisibility) bBorne = false;
			const bool bShield = E.effect == fx::Shield || E.effect == fx::FireShield || E.effect == fx::LightningShield || E.effect == fx::FrostShield;
			if (bSpell && ((bShield && AshPerks::Has(GI, AshPerks::Alteration, 25)) || (E.effect >= 102 && E.effect <= 142 && E.effect != 118 && E.effect != 119 && AshPerks::Has(GI, AshPerks::Conjuration, 50)))) E.duration = E.duration * 5 / 4;
			if (From && From->potion && !ash::magic::harmful(E.effect) && AshPerks::Has(GI, AshPerks::Alchemy, 100)) E.duration = E.duration * 3 / 2;
			if (bSpell && E.effect == 75 && Cb && !Cb->AnyoneFighting() && AshPerks::Has(GI, AshPerks::Restoration, 50)) { E.magnitudeMin = E.magnitudeMin * 3 / 2; E.magnitudeMax = E.magnitudeMax * 3 / 2; }
		}
	}
	FState& Me = StateOf(nullptr);
	for (const ash::esm::MagicEffect& E : Effects)
		if (E.range == ash::magic::kRangeSelf && (E.effect == 100 || (E.effect >= fx::CureCommon && E.effect <= fx::CureParalyze))) Cure(E.effect);
		else if (E.range == ash::magic::kRangeSelf && (E.effect == fx::Mark || E.effect == fx::Recall || E.effect == fx::DivineIntervention || E.effect == fx::AlmsiviIntervention))
		{
			Teleport(E.effect);
		}
		else if (E.range == ash::magic::kRangeSelf && E.effect == fx::Dispel)
		{
			auto& L = Me.Effects.list;
			const float Chance = float(E.magnitudeMin + E.magnitudeMax) * 0.5f;
			L.erase(std::remove_if(L.begin(), L.end(), [this, Chance](const ash::magic::Active& A) { return !A.constant && Random() * 100.f < Chance; }), L.end());
		}
	Me.Effects.add(MgS(Source), Effects, ash::magic::kRangeSelf, [this] { return Random(); });
	const APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController();
	if (UAshSpellShowSubsystem* Looks = GetGameInstance()->GetSubsystem<UAshSpellShowSubsystem>(); Looks && PC) Looks->Landed(PC->GetPawn(), Effects, ash::magic::kRangeSelf);
}

void UAshMagicSubsystem::Affect(AActor* Target, const std::vector<ash::esm::MagicEffect>& Sent, int32 Range, const FString& Source, AActor* By)
{
	std::vector<ash::esm::MagicEffect> Effects = Sent;
	UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
	UAshReferenceComponent* R = Target ? Target->FindComponentByClass<UAshReferenceComponent>() : nullptr;
	if (!Cb || !R) return;
	// Locks: doors.
	if (UAshDoorComponent* Door = Target->FindComponentByClass<UAshDoorComponent>())
		for (const ash::esm::MagicEffect& E : Effects)
		{
			if (E.range != Range) continue;
			if (E.effect == fx::Open && Door->IsLocked())
			{
				if (E.magnitudeMax >= Door->LockLevel) { Door->SetLock(0); Say(TEXT("The lock opens.")); if (UAshReferenceState* St = GetGameInstance()->GetSubsystem<UAshReferenceState>(); St && !Door->TrapSpell.IsEmpty() && AshPerks::Has(GetGameInstance(), AshPerks::Alteration, 75)) St->Disarmed.Add(R->Key()); }
				else Say(TEXT("The lock is too strong."));
			}
			else if (E.effect == fx::Lock) { Door->SetLock(FMath::Max(Door->LockLevel, E.magnitudeMax)); Say(TEXT("The door locks.")); }
		}
	else if (UAshReferenceState* Locks = GetGameInstance()->GetSubsystem<UAshReferenceState>())  // and chests
	{
		const int32* Now = Locks->Locks.Find(R->Key());
		const int32 Level = Now ? *Now : R->LockLevel;
		for (const ash::esm::MagicEffect& E : Effects)
		{
			if (E.range != Range) continue;
			if (E.effect == fx::Open && Level > 0)
			{
				if (E.magnitudeMax >= Level) { Locks->Locks.Add(R->Key(), 0); Say(TEXT("The lock opens.")); if (AshPerks::Has(GetGameInstance(), AshPerks::Alteration, 75)) Locks->Disarmed.Add(R->Key()); }
				else Say(TEXT("The lock is too strong."));
			}
			else if (const UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>(); E.effect == fx::Lock && Inv && Inv->IsContainer(R))
			{
				Locks->Locks.Add(R->Key(), FMath::Max(Level, E.magnitudeMax));
				Say(TEXT("The lock closes."));
			}
		}
	}
	UAshCombatComponent* Actor = Target->FindComponentByClass<UAshCombatComponent>();
	if (!Actor || Actor->IsDead()) return;
	// Cures and Remove Curse (100) on someone else take the affliction from them for good.
	if (UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>())
		for (const ash::esm::MagicEffect& E : Effects)
			if (E.range == Range && (E.effect == fx::CureCommon || E.effect == fx::CureBlight || E.effect == 100))
				Sc->DropActorSpells(R, E.effect == fx::CureCommon ? ash::magic::kDisease : E.effect == fx::CureBlight ? ash::magic::kBlight : ash::magic::kCurse);
	bool bAtThem = false;
	if (!By)
	{
		UGameInstance* Own = GetGameInstance();
		std::vector<ash::esm::MagicEffect> More;
		for (ash::esm::MagicEffect& E : Effects)
		{
			if (E.range != Range) continue;
			if ((E.effect == fx::CalmHumanoid || E.effect == fx::CalmCreature) && AshPerks::Has(Own, AshPerks::Illusion, 50)) E.duration = FMath::Max(E.duration, 1200);  // until a blow ends it
			if (E.effect == kSoulTrap && AshPerks::Has(Own, AshPerks::Mysticism, 50)) E.duration = E.duration * 3 / 2;
			if (!AshPerks::Has(Own, AshPerks::Destruction, 50)) continue;
			if (E.effect == fx::FireDamage && Source != TEXT("wound"))
			{
				ash::esm::MagicEffect Burn = E;  // it burns on, a fifth as hot
				Burn.magnitudeMin = Burn.magnitudeMax = FMath::Max(1, FMath::RoundToInt32((E.magnitudeMin + E.magnitudeMax) * 0.1f));
				Burn.duration = E.duration + 4;
				More.push_back(Burn);
			}
			else if (E.effect == fx::FrostDamage) Actor->Slow(float(FMath::Max(1, E.duration)) + 2.f);
			else if (E.effect == fx::ShockDamage) Actor->GetStats().magicka = FMath::Max(0.f, Actor->GetStats().magicka - (E.magnitudeMin + E.magnitudeMax) * 0.5f);
		}
		Effects.insert(Effects.end(), More.begin(), More.end());
	}
	for (const ash::esm::MagicEffect& E : Effects) bAtThem |=
 E.range == Range && ash::magic::harmful(E.effect);
	if (bAtThem && Turned(Effects, Range, Source, R, By)) { if (!By) Cb->HostileSpell(Target); return; }
	if (UAshSpellShowSubsystem* Looks = UAshSpellShowSubsystem::Get(Target)) Looks->Landed(Target, Effects, Range);
	StateOf(R).HurtBy = By;
	StateOf(R).bTheirs = By != nullptr;
	for (const ash::esm::MagicEffect& E : Effects)
	{
		if (E.range != Range) continue;
		const int32 What = E.effect == fx::CurePoison ? int32(fx::Poison) : E.effect == fx::CureParalyze ? int32(fx::Paralyze) : -1;
		if (E.effect != fx::Dispel && What < 0) continue;
		auto& List = StateOf(R).Effects.list;
		const float Chance = What < 0 ? float(E.magnitudeMin + E.magnitudeMax) * 0.5f : 100.f;
		List.erase(std::remove_if(List.begin(), List.end(), [this, What, Chance](const ash::magic::Active& A) { return !A.constant && (What < 0 || A.effect == What) && Random() * 100.f < Chance; }), List.end());
	}
	StateOf(R).Effects.add(MgS(Source), Effects, Range, [this] { return Random(); });
	// Spells of the mind that are not for this kind, or too weak for this one, do not take hold.
	{
		auto& List = StateOf(R).Effects.list;
		const std::string From = MgS(Source.ToLower());
		bool bWeak = false;
		List.erase(std::remove_if(List.begin(), List.end(), [&](const ash::magic::Active& A)
		{
			if (A.source != From || !MindOf(A.effect) || Sways(*R, A.effect, A.magnitude + (!By && AshPerks::Has(GetGameInstance(), AshPerks::Illusion, 75) ? 5.f : 0.f))) return false;
			bWeak = true;
			return true;
		}), List.end());
		if (bWeak && !By) Say(TEXT("The spell has no hold on them."));
	}
	bool bHostile = false;
	for (const ash::esm::MagicEffect& E : Effects)
		if (E.range == Range)
		{
			bHostile |= ash::magic::harmful(E.effect);
			// A quality taken is a quality gained, for as long (B-081).
			if (E.effect == fx::AbsorbAttribute || E.effect == fx::AbsorbSkill) Gain(E, MgS(Source), By);
			if (E.effect == 37 || E.effect == 38) Wreck(*Actor, *R, E);
		}
	if (bHostile)
	{
		if (By) Actor->StartCombat(By);  // another's quarrel, not the player's doing
		else Cb->HostileSpell(Target);
	}
	UpdateMind(StateOf(R), *Actor);
}

void UAshMagicSubsystem::Gain(const ash::esm::MagicEffect& Taken, const std::string& Source, AActor* By)
{
	ash::esm::MagicEffect E = Taken;
	E.effect = Taken.effect == fx::AbsorbAttribute ? fx::FortifyAttribute : fx::FortifySkill;
	E.range = ash::magic::kRangeSelf;
	UAshReferenceComponent* Who = By ? By->FindComponentByClass<UAshReferenceComponent>() : nullptr;
	if (By && !Who) return;
	StateOf(Who).Effects.add("absorbed:" + Source, {E}, ash::magic::kRangeSelf, [this] { return Random(); });
}

void UAshMagicSubsystem::Wreck(UAshCombatComponent& Actor, const UAshReferenceComponent& Ref, const ash::esm::MagicEffect& E)
{
	const float Harm = float(E.magnitudeMin + E.magnitudeMax) * 0.5f * float(FMath::Max(1, E.duration));
	const UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
	if (E.effect == 37) Actor.WearWeapon(Harm);
	else if (Cb)
		for (const FString& A : Cb->ActorArmor(&Actor)) AshWear::DamageTheirs(GetGameInstance(), &Ref, A, Harm);
}

void UAshMagicSubsystem::Touch(const std::vector<ash::esm::MagicEffect>& Effects, const FString& Source)
{
	UWorld* W = GetGameInstance()->GetWorld();
	APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->GetPawn()) return;
	FVector Eye;
	FRotator Look;
	AshView::Aim(PC, Eye, Look);
	FHitResult Hit;
	const FCollisionQueryParams Q(TEXT("AshTouch"), false, PC->GetPawn());
	if (W->SweepSingleByChannel(Hit, Eye, Eye + Look.Vector() * kTouchReach, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(20.f), Q))
	{
		Affect(Hit.GetActor(), Effects, ash::magic::kRangeTouch, Source);
		Flash(Hit.ImpactPoint, Effects, ash::magic::kRangeTouch, true);
	}
}

void UAshMagicSubsystem::Launch(const std::vector<ash::esm::MagicEffect>& Effects, const FString& Source, AActor* Caster, const AActor* At)
{
	UWorld* W = GetGameInstance()->GetWorld();
	APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	const ash::esm::WorldDatabase* D = Db();
	if (!PC || !D) return;
	FVector Eye;
	FRotator Look;
	AshView::Aim(PC, Eye, Look);
	float Speed = 1.f;
	FString BoltSound;
	for (const ash::esm::MagicEffect& E : Effects)
		if (E.range == ash::magic::kRangeTarget && E.effect >= 0 && size_t(E.effect) < D->magicEffects().size())
		{
			const ash::esm::MagicEffectData& Info = D->magicEffects()[size_t(E.effect)];
			Speed = Info.speed > 0.f ? Info.speed : 1.f;
			BoltSound = AshSpellSound(Info, Info.boltSound, TEXT("bolt"));
			break;
		}
	FAshBolt Bolt;
	AActor* A = W->SpawnActor<AActor>();
	USceneComponent* Middle = NewObject<USceneComponent>(A);
	Middle->SetMobility(EComponentMobility::Movable);
	A->SetRootComponent(Middle);
	Middle->RegisterComponent();
	// It hums as it flies, until it is gone.
	if (const ash::esm::SoundData* SD = D->findSound(TCHAR_TO_UTF8(*BoltSound)))
		if (USoundWave* Wave = AshSoundAsset(this, FString(UTF8_TO_TCHAR(SD->file.c_str())), true))
			AshAddLoopSound(A, Wave, float(SD->volume) / 255.f, 1.f, SD->minRange, SD->maxRange);
	FVector From = Eye + Look.Vector() * 60.f - FVector(0, 0, 15.f), Way = Look.Vector();
	if (Caster && At)
	{
		From = Caster->GetActorLocation() + FVector(0, 0, 130.f);
		Way = (At->GetActorLocation() - From).GetSafeNormal();
		From += Way * 50.f;
		Bolt.Caster = Caster;
	}
	A->SetActorLocation(From);
	Bolt.Actor = A;
	Bolt.Velocity = Way * kBoltSpeed * Speed;
	if (UAshSpellShowSubsystem* Looks = UAshSpellShowSubsystem::Get(W)) Looks->Fly(A, Effects, Bolt.Velocity);
	Bolt.Effects = Effects;
	Bolt.Source = Source;
	Bolts.Add(MoveTemp(Bolt));
}

void UAshMagicSubsystem::ScriptBurst(AActor* From, const FString& SpellId)
{
	const ash::esm::WorldDatabase* D = Db();
	const ash::esm::SpellData* Sp = D ? D->findSpell(MgS(SpellId)) : nullptr;
	UWorld* W = GetGameInstance()->GetWorld();
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	const APawn* Me = PC ? PC->GetPawn() : nullptr;
	if (!Sp || !From || !Me) return;
	const FVector At = From->GetActorLocation();
	if (FVector::Dist(At, Me->GetActorLocation()) < 400.f) ScriptCast(nullptr, SpellId);
	// Others only as far as the spell itself reaches about it: one without a reach is for whoever set it off.
	int32 Area = 0;
	for (const ash::esm::MagicEffect& E : Sp->effects) if (E.range != ash::magic::kRangeSelf) Area = FMath::Max(Area, int32(E.area));
	if (Area > 0)
		for (TObjectIterator<UAshCombatComponent> It; It; ++It)
			if (It->GetWorld() == W && It->GetOwner() && It->GetOwner() != Me && It->GetOwner() != From && FVector::Dist(It->GetOwner()->GetActorLocation(), At) <= Area * kFootCm)
				ScriptCast(It->GetOwner(), SpellId);
	std::vector<ash::esm::MagicEffect> Shown = Sp->effects;
	for (ash::esm::MagicEffect& E : Shown) E.range = ash::magic::kRangeTarget;
	Flash(At, Shown, ash::magic::kRangeTarget, true);
}

void UAshMagicSubsystem::Burst(const FVector& At, AActor* Hit, const std::vector<ash::esm::MagicEffect>& Effects, const FString& Source)
{
	TSet<AActor*> Targets;
	if (Hit) Targets.Add(Hit);
	int32 Area = 0;
	for (const ash::esm::MagicEffect& E : Effects)
		if (E.range == ash::magic::kRangeTarget) Area = FMath::Max(Area, int32(E.area));
	if (AshPerks::Has(GetGameInstance(), AshPerks::Destruction, 75)) Area = FMath::RoundToInt32(Area * 1.33f);
	UWorld* W = GetGameInstance()->GetWorld();
	if (Area > 0 && W)
	{
		APlayerController* PC = W->GetFirstPlayerController();
		for (TObjectIterator<UAshCombatComponent> It; It; ++It)  // never the caster
			if (It->GetWorld() == W && It->GetOwner() && (!PC || It->GetOwner() != PC->GetPawn()) &&
				FVector::Dist(It->GetOwner()->GetActorLocation(), At) <= Area * kFootCm)
				Targets.Add(It->GetOwner());
	}
	for (AActor* T : Targets) Affect(T, Effects, ash::magic::kRangeTarget, Source);
	Flash(At, Effects, ash::magic::kRangeTarget, true);
}

// ---- Teleports ----

void UAshMagicSubsystem::Teleport(int32 Effect)
{
	UWorld* W = GetGameInstance()->GetWorld();
	APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	UAshTravelSubsystem* Travel = GetGameInstance()->GetSubsystem<UAshTravelSubsystem>();
	const ash::esm::WorldDatabase* D = Db();
	if (!PC || !PC->GetPawn() || !Travel || !D) return;
	const bool bInterior = !FAshCellBuilder::UrlCell(W).IsEmpty();
	if (const UAshReferenceState* RS = GetGameInstance()->GetSubsystem<UAshReferenceState>(); RS && RS->Forbidden.Contains(TEXT("teleport")) && Effect != fx::Mark)
	{
		Say(TEXT("Something here holds you."));
		return;
	}
	if (Effect == fx::Mark)
	{
		if (AshPerks::Has(GetGameInstance(), AshPerks::Mysticism, 75)) { MarkMap2 = MarkMap; MarkLocation2 = MarkLocation; }
		MarkMap = bInterior ? FAshCellBuilder::InteriorMap(FAshCellBuilder::UrlCell(W)) : FAshCellBuilder::ExteriorMap();
		MarkLocation = PC->GetPawn()->GetActorLocation();
		Say(TEXT("You mark this place."));
		return;
	}
	if (Effect == fx::Recall)
	{
		if (MarkMap.IsEmpty()) { Say(TEXT("You have marked no place.")); return; }
		if (UAshMessageSubsystem* Ask = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>(); Ask && !MarkMap2.IsEmpty() && AshPerks::Has(GetGameInstance(), AshPerks::Mysticism, 75))
		{
			Ask->ShowWithCallback(TEXT("Which of the two places?"), {TEXT("The one marked last"), TEXT("The one before"), TEXT("Neither")}, [Weak = TWeakObjectPtr<UAshMagicSubsystem>(this)](int32 Which)
			{
				UAshMagicSubsystem* Me = Weak.Get();
				UAshTravelSubsystem* Go = Me && Which < 2 ? Me->GetGameInstance()->GetSubsystem<UAshTravelSubsystem>() : nullptr;
				APlayerController* Who = Me ? Me->GetGameInstance()->GetFirstLocalPlayerController() : nullptr;
				if (Go && Who) Go->Journey(Who, Which ? Me->MarkMap2 : Me->MarkMap, FTransform(Who->GetControlRotation(), Which ? Me->MarkLocation2 : Me->MarkLocation), TEXT("Recall"));
			});
			return;
		}
		Travel->Journey(PC, MarkMap, FTransform(PC->GetControlRotation(), MarkLocation), TEXT("Recall"));
		return;
	}
	// Intervention: the nearest marker of its kind in the outdoor world.
	if (!GoToNearest(Effect == fx::DivineIntervention ? "divinemarker" : "templemarker", TEXT("Intervention"))) Say(TEXT("Nothing answers."));
}

bool UAshMagicSubsystem::GoToNearest(const char* Marker, const FString& Title)
{
	const ash::esm::WorldDatabase* D = Db();
	APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController();
	UAshTravelSubsystem* Travel = GetGameInstance()->GetSubsystem<UAshTravelSubsystem>();
	UWorld* W = GetGameInstance()->GetWorld();
	if (!D || !PC || !PC->GetPawn() || !Travel || !W) return false;
	const bool bInterior = !FAshCellBuilder::UrlCell(W).IsEmpty();
	const FVector Here = PC->GetPawn()->GetActorLocation();
	std::array<float, 3> From{float(Here.X / AshConvert::DefaultUnitScale), float(-Here.Y / AshConvert::DefaultUnitScale), 0.f};
	bool bKnown = !bInterior;
	if (bInterior)  // where the nearest way out comes out, however many rooms away
		if (const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>())
		{
			std::vector<std::string> Rooms = {ash::esm::toLowerAscii(MgS(Sc->CurrentCellName()))};
			std::set<std::string> Seen(Rooms.begin(), Rooms.end());
			for (size_t I = 0; I < Rooms.size() && !bKnown; ++I)
				if (const ash::esm::MergedCell* Room = D->findInterior(Rooms[I]))
					for (const auto& Placed : Room->refs)
					{
						if (!Placed.ref.door) continue;
						if (Placed.ref.door->cell.empty()) { From = Placed.ref.door->pos; bKnown = true; break; }
						if (const std::string Next = ash::esm::toLowerAscii(Placed.ref.door->cell); Seen.insert(Next).second) Rooms.push_back(Next);
					}
		}
	const ash::esm::CellRef* Best = nullptr;
	float BestDist = 0.f;
	for (const auto& [Grid, Cell] : D->exteriors())
		for (const auto& Placed : Cell.refs)
			if (ash::esm::toLowerAscii(Placed.ref.baseId) == Marker)
			{
				const float Dx = Placed.ref.pos[0] - From[0], Dy = Placed.ref.pos[1] - From[1];
				const float Dist = bKnown ? Dx * Dx + Dy * Dy : 0.f;  // nowhere to measure from
				if (!Best || Dist < BestDist) { Best = &Placed.ref; BestDist = Dist; }
			}
	if (!Best) return false;
	ash::esm::DoorDestination To;
	To.pos = Best->pos;
	To.rot = Best->rot;
	Travel->Journey(PC, FAshCellBuilder::ExteriorMap(), FAshCellBuilder::DoorArrival(To), Title);
	return true;
}

void UAshMagicSubsystem::Cure(int32 Effect)
{
	const ash::esm::WorldDatabase* D = Db();
	UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (!D || !S) return;
	FState& Me = StateOf(nullptr);
	auto& List = Me.Effects.list;
	if ((Effect == fx::CurePoison || Effect == fx::CureParalyze || Effect == fx::CureCommon || Effect == fx::CureBlight) && AshPerks::Has(GetGameInstance(), AshPerks::Restoration, 75))
	{
		List.erase(std::remove_if(List.begin(), List.end(), [](const ash::magic::Active& A)
			{ return !A.constant && (A.effect == fx::DrainAttribute || A.effect == fx::DrainSkill || A.effect == fx::DrainHealth || A.effect == fx::DrainMagicka || A.effect == fx::DrainFatigue); }), List.end());
		for (float& Lost : Me.Effects.damagedAttribute) Lost = 0.f;
		for (float& Lost : Me.Effects.damagedSkill) Lost = 0.f;
	}
	const auto Drop = [&List](int32 What)
	{
		List.erase(std::remove_if(List.begin(), List.end(), [What](const ash::magic::Active& A) { return !A.constant && A.effect == What; }), List.end());
	};
	if (Effect == fx::CurePoison) { Drop(fx::Poison); return; }
	if (Effect == fx::CureParalyze) { Drop(fx::Paralyze); return; }
	constexpr int32 kRemoveCurse = 100;
	const int32 Kind = Effect == fx::CureCommon ? ash::magic::kDisease : Effect == fx::CureBlight ? ash::magic::kBlight : Effect == kRemoveCurse ? ash::magic::kCurse : -1;
	for (const FString& Id : KnownSpells())
		if (const ash::esm::SpellData* Sp = D->findSpell(MgS(Id)); Sp && Sp->type == Kind && !ash::magic::isCorprus(*Sp))  // which no common cure touches
		{
			S->SpellsRemoved.FindOrAdd(kPlayerKey).Add(Id);
			S->SpellsAdded.FindOrAdd(kPlayerKey).Remove(Id);
		}
	InnateIn = 0.f;
}

// ---- Enchanted things ----

const ash::esm::EnchantmentData* UAshMagicSubsystem::EnchantmentOf(const FString& ItemId) const
{
	const ash::esm::WorldDatabase* D = Db();
	const ash::esm::BaseObject* B = D ? D->findItem(MgS(ItemId)) : nullptr;
	return B && B->item && !B->item->enchantment.empty() ? D->findEnchantment(B->item->enchantment) : nullptr;
}

bool UAshMagicSubsystem::IsScroll(const FString& ItemId) const
{
	const ash::esm::EnchantmentData* En = EnchantmentOf(ItemId);
	return En && En->type == kEnchantOnce;
}

void UAshMagicSubsystem::ItemRenamed(const FString& From, const FString& To)
{
	if (Selected == kItemPrefix + From) Selected = kItemPrefix + To;
}

float UAshMagicSubsystem::ChargeLeft(const FString& ItemId) const
{
	const ash::esm::EnchantmentData* En = EnchantmentOf(ItemId);
	return En ? FMath::Max(0.f, float(En->charge) - ChargeUsed.FindRef(ItemId.ToLower())) : 0.f;
}

bool UAshMagicSubsystem::SpendCharge(const FString& ItemId, const ash::esm::EnchantmentData& Ench)
{
	// A practised enchanter draws less.
	UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
	const int32 Skill = Ch ? Ch->Pc().skills[kEnchant] : 0;
	const float Cost = FMath::Max(1.f, float(Ench.cost) * (110 - FMath::Min(Skill, 100)) / 100.f * (AshPerks::Has(GetGameInstance(), AshPerks::Enchant, 25) ? 0.9f : 1.f));
	if (ChargeLeft(ItemId) < Cost) return false;
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	ChargeUsed.FindOrAdd(Inv ? Inv->Single(Inv->PlayerInventory(), ItemId) : ItemId.ToLower()) += Cost;
	return true;
}

TArray<FString> UAshMagicSubsystem::CastableItems() const
{
	TArray<FString> Out;
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	if (!Inv) return Out;
	for (const ash::items::ItemStack& S : Inv->PlayerInventory().stacks())
	{
		const FString Id = MgF(S.id).ToLower();
		const ash::esm::EnchantmentData* En = S.count > 0 ? EnchantmentOf(Id) : nullptr;
		if (En && (En->type == kEnchantOnce || En->type == kEnchantUsed)) Out.AddUnique(Id);
	}
	return Out;
}

void UAshMagicSubsystem::Deliver(const std::vector<ash::esm::MagicEffect>& Effects, const FString& Source)
{
	bool bTouch = false, bTarget = false;
	for (const ash::esm::MagicEffect& E : Effects)
	{
		bTouch |= E.range == ash::magic::kRangeTouch;
		bTarget |= E.range == ash::magic::kRangeTarget;
	}
	AffectSelf(Effects, Source);
	// At the casting hand, a little ahead of the eyes.
	if (const APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController())
	{
		// (The Cast button has begun it already.)
		if (UAshSpellShowSubsystem* Looks = UAshSpellShowSubsystem::Get(PC); Looks && CastTime < 0.f) Looks->Casting(PC->GetPawn(), Effects, 0.5f);
		FVector Eye;
		FRotator Look;
		AshView::Aim(PC, Eye, Look);
		const FVector Hand = Eye + Look.Vector() * 90.f - FVector(0, 0, 30.f);
		Flash(Hand, Effects, bTarget ? ash::magic::kRangeTarget : bTouch ? ash::magic::kRangeTouch : ash::magic::kRangeSelf, false);
	}
	if (bTouch) Touch(Effects, Source);
	if (bTarget) Launch(Effects, Source);
}

bool UAshMagicSubsystem::UseScroll(const FString& ItemId)
{
	const ash::esm::EnchantmentData* En = EnchantmentOf(ItemId);
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	const UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
	if (!En || En->type != kEnchantOnce || !Inv || !Ch || !Ch->Controls.bMagic || Total(fx::Paralyze) > 0.f) return false;
	if (!Inv->PlayerInventory().remove(MgS(ItemId.ToLower()), 1)) return false;
	Say(FString::Printf(TEXT("You read the %s."), *Inv->DisplayName(ItemId)));
	Deliver(En->effects, ItemId.ToLower());
	return true;
}

void UAshMagicSubsystem::Strike(AActor* Victim, const FString& WeaponId)
{
	if (BladeStrokes > 0)
	{
		const ash::esm::BaseObject* Bottle = Db() ? Db()->findItem(MgS(BladePoison)) : nullptr;
		--BladeStrokes;
		if (Bottle && Bottle->potion)
		{
			std::vector<ash::esm::MagicEffect> On = Bottle->potion->effects;
			for (ash::esm::MagicEffect& E : On) E.range = ash::magic::kRangeTouch;
			Affect(Victim, On, ash::magic::kRangeTouch, BladePoison);
		}
	}
	const ash::esm::EnchantmentData* En = EnchantmentOf(WeaponId);
	// An arrow, bolt or thrown weapon is spent with its magic; other weapons have a charge.
	const ash::esm::WorldDatabase* D = Db();
	const ash::esm::BaseObject* B = D ? D->findItem(MgS(WeaponId)) : nullptr;
	const bool bMissile = B && B->weapon && B->weapon->type >= 11;
	if (!En || En->type != kEnchantStrike || (!bMissile && !SpendCharge(WeaponId, *En))) return;
	const FString Source = WeaponId.ToLower();
	UE_LOG(LogAshMagic, Display, TEXT("Strike with %s, charge left %.0f of %d"), *Source, ChargeLeft(WeaponId), int32(En->charge));
	AffectSelf(En->effects, Source);
	Affect(Victim, En->effects, ash::magic::kRangeTouch, Source);
	Affect(Victim, En->effects, ash::magic::kRangeTarget, Source);
}

void UAshMagicSubsystem::StrikeOther(AActor* From, AActor* To, const FString& WeaponId)
{
	const ash::esm::EnchantmentData* En = EnchantmentOf(WeaponId);
	if (!En || En->type != kEnchantStrike) return;
	Affect(To, En->effects, ash::magic::kRangeTouch, WeaponId.ToLower(), From);
	Affect(To, En->effects, ash::magic::kRangeTarget, WeaponId.ToLower(), From);
}

void UAshMagicSubsystem::StrikePlayer(AActor* From, const FString& WeaponId)
{
	const ash::esm::EnchantmentData* En = EnchantmentOf(WeaponId);
	if (!En || En->type != kEnchantStrike) return;  // theirs never run dry (I)
	LandOnPlayer(En->effects, ash::magic::kRangeTouch, WeaponId.ToLower(), From);
	LandOnPlayer(En->effects, ash::magic::kRangeTarget, WeaponId.ToLower(), From);
}

// ---- Actors casting ----

const ash::esm::SpellData* UAshMagicSubsystem::ChooseSpell(UAshCombatComponent* Caster, float Distance) const
{
	const ash::esm::WorldDatabase* D = Db();
	const UAshReferenceComponent* R = Caster ? Caster->GetOwner()->FindComponentByClass<UAshReferenceComponent>() : nullptr;
	const ash::esm::BaseObject* B = D && R ? D->findBase(MgS(R->BaseId.ToString())) : nullptr;
	if (!B || !B->actor || Total(fx::Silence, R) > 0.f) return nullptr;
	const ash::combat::Stats& S = Caster->GetStats();
	TArray<const ash::esm::SpellData*> Kinds[4];
	std::vector<std::string> Theirs = AshSpellsOf(*D, *B);
	if (const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>())  // and what scripts gave or took
	{
		if (const TSet<FString>* Added = Sc->SpellsAdded.Find(R->Key())) for (const FString& Id : *Added) Theirs.push_back(MgS(Id));
		if (const TSet<FString>* Gone = Sc->SpellsRemoved.Find(R->Key())) Theirs.erase(std::remove_if(Theirs.begin(), Theirs.end(), [Gone](const std::string& Id) { return Gone->Contains(MgF(Id).ToLower()) || Gone->Contains(MgF(Id)); }), Theirs.end());
	}
	for (const std::string& Id : Theirs)
	{
		const ash::esm::SpellData* Sp = D->findSpell(Id);
		if (!Sp || Sp->type != ash::magic::kSpell || ash::magic::baseCost(*D, *Sp) > S.magicka) continue;
		Kinds[UseOf(Sp->effects, Sp->id, Caster, Distance)].Add(Sp);
	}
	// Healing first; now and then something to be better off with; else harm.
	const TArray<const ash::esm::SpellData*>& From = Kinds[2].Num() ? Kinds[2] : Kinds[3].Num() && (Kinds[1].IsEmpty() || FMath::FRand() < 0.4f) ? Kinds[3] : Kinds[1];
	return From.Num() ? From[FMath::RandRange(0, From.Num() - 1)] : nullptr;
}

int32 UAshMagicSubsystem::UseOf(const std::vector<ash::esm::MagicEffect>& Effects, const std::string& Source, UAshCombatComponent* Caster, float Distance) const
{
	const UAshReferenceComponent* R = Caster ? Caster->GetOwner()->FindComponentByClass<UAshReferenceComponent>() : nullptr;
	if (!R) return 0;
	const ash::combat::Stats& S = Caster->GetStats();
	const FState* Mine = States.Find(R->Key());
	const auto Has = [Mine](int32 E) { return Mine && Mine->Effects.has(E); };
	int32 Use = 0;
	for (const ash::esm::MagicEffect& E : Effects)
	{
		if (ash::magic::harmful(E.effect) && (E.range == ash::magic::kRangeTarget ? Distance < 2500.f : E.range == ash::magic::kRangeTouch && Distance < kTouchReach)) return 1;
		if (E.range != ash::magic::kRangeSelf) continue;
		if (E.effect == fx::RestoreHealth && S.health < S.maxHealth * 0.45f) Use = 2;
		if (Use == 2) continue;
		const bool bGood = AshConjure::Is(E.effect) || (E.effect >= fx::Shield && E.effect <= fx::FrostShield) || E.effect == fx::Invisibility || E.effect == fx::Chameleon || E.effect == fx::Sanctuary
			|| E.effect == 68 || E.effect == 67 || (E.effect >= fx::ResistFire && E.effect <= fx::ResistPoison) || (E.effect >= fx::FortifyAttribute && E.effect <= fx::FortifySkill) || E.effect == 117;
		if (bGood && !Has(E.effect) && !(Mine && Mine->Effects.hasSource(ash::esm::toLowerAscii(Source)))) Use = 3;
	}
	// One creature at a time.
	if (Use == 3)
		for (const auto& [Key, Master] : FoeMasters)
			if (Master.Get() == Caster->GetOwner())
				for (const ash::esm::MagicEffect& E : Effects) if (AshConjure::Is(E.effect) && !AshConjure::IsBound(E.effect)) return 0;
	return Use;
}

FString UAshMagicSubsystem::ChooseItem(UAshCombatComponent* Caster, float Distance) const
{
	const UAshReferenceComponent* R = Caster ? Caster->GetOwner()->FindComponentByClass<UAshReferenceComponent>() : nullptr;
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	if (!R || !Inv || !Caster->UsesWeapons()) return FString();
	TArray<FString> Kinds[4];
	for (const ash::items::ItemStack& Stack : Inv->InventoryOf(R).stacks())
	{
		const FString Id = MgF(Stack.id);
		const ash::esm::EnchantmentData* En = EnchantmentOf(Id);
		if (!En || Stack.count <= 0 || (En->type != kEnchantOnce && (En->type != 2 || ChargeLeft(Id) < float(En->cost)))) continue;
		Kinds[UseOf(En->effects, Stack.id, Caster, Distance)].Add(Id);
	}
	const TArray<FString>& From = Kinds[2].Num() ? Kinds[2] : Kinds[3].Num() ? Kinds[3] : Kinds[1];
	return From.Num() ? From[FMath::RandRange(0, From.Num() - 1)] : FString();
}

void UAshMagicSubsystem::ActorUse(UAshCombatComponent* Caster, const FString& ItemId, AActor* Target)
{
	UAshReferenceComponent* R = Caster ? Caster->GetOwner()->FindComponentByClass<UAshReferenceComponent>() : nullptr;
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	const ash::esm::EnchantmentData* En = EnchantmentOf(ItemId);
	if (!R || !Inv || !En) return;
	ash::items::Inventory& Bag = Inv->InventoryOf(R);
	if (Bag.have(MgS(ItemId)) <= 0) return;  // taken from them meanwhile
	ash::esm::SpellData Magic;
	Magic.id = MgS(ItemId.ToLower());
	Magic.name = MgS(Inv->DisplayName(ItemId));
	Magic.effects = En->effects;
	if (En->type == kEnchantOnce) Bag.remove(MgS(ItemId), 1);
	else ChargeUsed.FindOrAdd(Inv->Single(Bag, ItemId)) += float(En->cost);
	ActorCast(Caster, Magic, Target, true);
}


void UAshMagicSubsystem::ActorCast(UAshCombatComponent* Caster, const ash::esm::SpellData& Spell, AActor* Target, bool bFree)
{
	const ash::esm::WorldDatabase* D = Db();
	if (!D || !Caster || !Target) return;
	AActor* Owner = Caster->GetOwner();
	UAshReferenceComponent* R = Owner->FindComponentByClass<UAshReferenceComponent>();
	ash::combat::Stats& S = Caster->GetStats();
	if (!bFree) S.magicka = FMath::Max(0.f, S.magicka - ash::magic::baseCost(*D, Spell));
	const FString Source = MgF(Spell.id).ToLower();
	if (R && !bFree && Random() * 100.f < Total(48, R)) return;  // Sound drowns out the words
	UE_LOG(LogAshMagic, Display, TEXT("%s casts %s"), *Owner->GetActorNameOrLabel(), *MgF(Spell.name));
	bool bTouch = false, bTarget = false;
	for (const ash::esm::MagicEffect& E : Spell.effects)
	{
		bTouch |= E.range == ash::magic::kRangeTouch;
		bTarget |= E.range == ash::magic::kRangeTarget;
	}
	if (UAshSpellShowSubsystem* Looks = UAshSpellShowSubsystem::Get(Owner)) { Looks->Casting(Owner, Spell.effects, 0.7f); Looks->Landed(Owner, Spell.effects, ash::magic::kRangeSelf); }
	Flash(Owner->GetActorLocation() + FVector(0, 0, 110.f), Spell.effects, bTarget ? ash::magic::kRangeTarget : bTouch ? ash::magic::kRangeTouch : ash::magic::kRangeSelf, false, R);
	if (R) StateOf(R).Effects.add(Spell.id, Spell.effects, ash::magic::kRangeSelf, [this] { return Random(); });
	const APlayerController* PC = Owner->GetWorld()->GetFirstPlayerController();
	const bool bAtPlayer = PC && Target == PC->GetPawn();
	if (bTouch && bAtPlayer && FVector::Dist(Owner->GetActorLocation(), Target->GetActorLocation()) < kTouchReach * 1.3f)
	{
		LandOnPlayer(Spell.effects, ash::magic::kRangeTouch, Source, Owner);
		Flash(Target->GetActorLocation(), Spell.effects, ash::magic::kRangeTouch, true);
	}
	else if (bTouch && !bAtPlayer && FVector::Dist(Owner->GetActorLocation(), Target->GetActorLocation()) < kTouchReach * 1.3f)
		Affect(Target, Spell.effects, ash::magic::kRangeTouch, Source, Owner);
	if (bTarget) Launch(Spell.effects, Source, Owner, Target);
	SummonFor(Owner, Target, Spell.effects);
}

// ---- Enemy conjurers ----

void UAshMagicSubsystem::SummonFor(AActor* Caster, AActor* Foe, const std::vector<ash::esm::MagicEffect>& Effects)
{
	const ash::esm::WorldDatabase* D = Db();
	UWorld* W = Caster ? Caster->GetWorld() : nullptr;
	UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>();
	if (!D || !W || !State) return;
	for (const ash::esm::MagicEffect& E : Effects)
	{
		const std::string Id = E.range == ash::magic::kRangeSelf ? AshConjure::Creature(*D, E.effect) : std::string();
		if (Id.empty() || !D->findBase(Id)) continue;
		const FVector At = Caster->GetActorLocation() + Caster->GetActorForwardVector() * 150.f;
		FAshPlacement P;
		P.BaseId = UTF8_TO_TCHAR(Id.c_str());
		P.Position = FVector(At.X, -At.Y, At.Z) / AshConvert::DefaultUnitScale;
		P.Cell = FAshCellBuilder::CellLabel(W, P.Position, false);  // where they stand, room or land
		P.Origin = TEXT("foesummon");
		P.RefNum = State->NextRefNum++;
		const FString Key = FString::Printf(TEXT("%s#%d#%s"), *P.Origin, P.RefNum, *P.BaseId);
		FAshCellBuilder::Spawn(W, Key, P);
		if (UAshSpellShowSubsystem* Looks = UAshSpellShowSubsystem::Get(W)) Looks->Once(TEXT("VFX_Summon_Start"), At);
		FoeSummons.Add(Key, float(FMath::Max(1, E.duration)));
		FoeMasters.Add(Key, Caster);
		for (UAshCombatComponent* C : UAshCombatComponent::All(W))
			if (const UAshReferenceComponent* Ref = C->GetOwner()->FindComponentByClass<UAshReferenceComponent>(); Ref && Ref->Key() == Key && Foe)
				C->StartCombat(Foe);
	}
}

void UAshMagicSubsystem::UpdateFoeSummons(float DeltaTime)
{
	UWorld* W = GetGameInstance()->GetWorld();
	for (auto It = FoeSummons.CreateIterator(); It; ++It)
	{
		It.Value() -= DeltaTime;
		if (const TWeakObjectPtr<AActor>* Master = FoeMasters.Find(It.Key()))
			if (const UAshCombatComponent* Life = Master->IsValid() ? (*Master)->FindComponentByClass<UAshCombatComponent>() : nullptr; Life && Life->IsDead()) It.Value() = 0.f;
		if (It.Value() > 0.f) continue;
		FoeMasters.Remove(It.Key());
		for (UAshCombatComponent* C : UAshCombatComponent::All(W))
			if (const UAshReferenceComponent* Ref = C->GetOwner()->FindComponentByClass<UAshReferenceComponent>(); Ref && Ref->Key() == It.Key())
			{
				if (UAshSpellShowSubsystem* Looks = UAshSpellShowSubsystem::Get(W)) Looks->Once(TEXT("VFX_Summon_End"), C->GetOwner()->GetActorLocation());
				C->GetOwner()->Destroy();
				break;
			}
		It.RemoveCurrent();
	}
}

// ---- Scripts ----

namespace
{
struct FAshHealthBefore
{
	float Health = 0.f;
	explicit FAshHealthBefore(const UGameInstance* GI) { if (UAshCombatSubsystem* Cb = GI ? GI->GetSubsystem<UAshCombatSubsystem>() : nullptr) Health = Cb->PlayerStats().health; }
};
}  // namespace

void UAshMagicSubsystem::ScriptCast(AActor* Target, const FString& SpellId, AActor* By)
{
	const ash::esm::WorldDatabase* D = Db();
	const ash::esm::SpellData* Sp = D ? D->findSpell(MgS(SpellId)) : nullptr;
	if (!Sp) return;
	std::vector<ash::esm::MagicEffect> Effects = Sp->effects;
	for (ash::esm::MagicEffect& E : Effects) E.range = ash::magic::kRangeSelf;  // it lands where the script says
	if (!Target) AffectSelf(Effects, SpellId.ToLower());
	else Affect(Target, Effects, ash::magic::kRangeSelf, SpellId.ToLower(), By);
}

void UAshMagicSubsystem::StrikeAtOnce(const FString& SpellId)
{
	const ash::esm::WorldDatabase* D = Db();
	const ash::esm::SpellData* Sp = D ? D->findSpell(MgS(SpellId)) : nullptr;
	const FAshHealthBefore Before(GetGameInstance());
	ScriptCast(nullptr, SpellId);
	if (FState* S = Sp ? States.Find(kPlayerKey) : nullptr) for (int32 I = 0; I < 10; ++I) if (FState* Now = States.Find(kPlayerKey)) Apply(kPlayerKey, *Now, 0.1f);
	UE_LOG(LogAshMagic, Display, TEXT("%s strikes the player: health %.1f to %.1f"), *SpellId, Before.Health, FAshHealthBefore(GetGameInstance()).Health);
}

bool UAshMagicSubsystem::Affected(const UAshReferenceComponent* Ref, const FString& SpellId) const
{
	const FState* S = States.Find(Ref ? Ref->Key() : kPlayerKey);
	const std::string Id = MgS(SpellId.ToLower());
	return S && (S->Effects.hasSource(Id) || S->Effects.hasSource("innate:" + Id));
}

// ---- Casting and consuming ----

float UAshMagicSubsystem::MagickaReturn() const
{
	const UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
	if (!Cb || !AshOptions::SlowMagicka() || Total(136) > 0.f) return 0.f;  // Stunted Magicka: the Atronach
	const ash::combat::Stats& S = const_cast<UAshCombatSubsystem*>(Cb)->PlayerStats();
	return 0.01f * (0.75f + 0.02f * FMath::Max(0, S.attributes[ash::character::Willpower])) * S.maxMagicka;
}

const TCHAR* UAshMagicSubsystem::CastWay() const
{
	const ash::esm::WorldDatabase* D = Db();
	const std::vector<ash::esm::MagicEffect>* Effects = nullptr;
	if (D && Selected.StartsWith(kItemPrefix)) { if (const ash::esm::EnchantmentData* En = EnchantmentOf(Selected.RightChop(kItemPrefix.Len()))) Effects = &En->effects; }
	else if (const ash::esm::SpellData* Sp = D ? D->findSpell(MgS(Selected)) : nullptr) Effects = &Sp->effects;
	const int32 Range = Effects && !Effects->empty() ? (*Effects)[0].range : 0;
	return Range == 1 ? TEXT("Touch") : Range == 2 ? TEXT("Target") : TEXT("Self");
}

void UAshMagicSubsystem::BeginCast()
{
	if (CastTime >= 0.f) return;
	const ash::esm::WorldDatabase* D = Db();
	const UAshScriptSubsystem* Scripts = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
	const UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
	if (!D || !Cb || !Ch || !Scripts || Scripts->IsMenuMode()) return;
	// What cannot be cast says why at once, without the hands moving.
	const ash::esm::SpellData* Sp = Selected.StartsWith(kItemPrefix) ? nullptr : D->findSpell(MgS(Selected));
	const bool bItem = Selected.StartsWith(kItemPrefix);
	const bool bDear = Sp && Sp->type != ash::magic::kPower
		&& Cb->PlayerStats().magicka < AshPerks::Cost(GetGameInstance(), ash::magic::schoolSkill(ash::magic::schoolOf(*D, Sp->effects)), ash::magic::castCost(*D, *Sp, Cb->PlayerStats().skills[ash::magic::schoolSkill(ash::magic::schoolOf(*D, Sp->effects))]));
	if (AshWerewolf::Is(GetGameInstance()) || Cb->IsPlayerDead() || Cb->IsDown() || Cb->IsStaggered() || !Ch->Controls.bMagic || (!bItem && !Sp) || bDear || Total(fx::Paralyze) > 0.f) { Cast(); return; }
	CastTime = 0.f;
	const ash::esm::EnchantmentData* Item = bItem ? EnchantmentOf(Selected.RightChop(kItemPrefix.Len())) : nullptr;
	const APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController();
	if (UAshSpellShowSubsystem* Looks = GetGameInstance()->GetSubsystem<UAshSpellShowSubsystem>(); Looks && PC && (Sp || Item)) Looks->Casting(PC->GetPawn(), Sp ? Sp->effects : Item->effects, kCastRelease + 0.15f);
}

bool UAshMagicSubsystem::Cast()
{
	if (AshWerewolf::Refuses(GetGameInstance())) return false;
	const ash::esm::WorldDatabase* D = Db();
	UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
	UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
	UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>();
	const UAshScriptSubsystem* Scripts = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (!D || !Cb || !Ch || !Clock || !Scripts || Scripts->IsMenuMode() || Cb->IsPlayerDead() || Cb->IsDown() || Cb->IsStaggered() || !Ch->Controls.bMagic) return false;
	if (Selected.StartsWith(kItemPrefix))
	{
		const FString Item = Selected.RightChop(kItemPrefix.Len());
		UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
		const ash::esm::EnchantmentData* En = EnchantmentOf(Item);
		if (!Inv || !En || Inv->PlayerInventory().count(MgS(Item)) <= 0) { Say(TEXT("You no longer have it.")); return false; }
		if (En->type == kEnchantOnce) return UseScroll(Item);
		if (Total(fx::Paralyze) > 0.f) return false;
		if (!SpendCharge(Item, *En)) { Say(FString::Printf(TEXT("The %s is out of charge."), *Inv->DisplayName(Item))); return false; }
		Ch->Practice(kEnchant, 1);
		UE_LOG(LogAshMagic, Display, TEXT("Cast from %s, charge left %.0f"), *Item, ChargeLeft(Item));
		Reveal(true);
		Deliver(En->effects, Item);
		return true;
	}
	const ash::esm::SpellData* Sp = Selected.IsEmpty() ? nullptr : D->findSpell(MgS(Selected));
	if (!Sp || !Knows(Selected)) { Say(TEXT("No spell is ready. Press M to choose one.")); return false; }
	if (Total(fx::Paralyze) > 0.f) return false;
	const int32 School = ash::magic::schoolSkill(ash::magic::schoolOf(*D, Sp->effects));
	ash::combat::Stats& S = Cb->PlayerStats();
	const int32 Cost = AshPerks::Cost(GetGameInstance(), School, ash::magic::castCost(*D, *Sp, S.skills[School]));
	const FString Name = MgF(Sp->name.empty() ? Sp->id : Sp->name);
	if (Sp->type == ash::magic::kPower)
	{
		if (const float* Used = PowerUsedAt.Find(Selected); Used && Clock->GetElapsedHours() - *Used < 24.f)
		{
			Say(FString::Printf(TEXT("%s can be used once a day."), *Name));
			return false;
		}
		PowerUsedAt.Add(Selected, Clock->GetElapsedHours());
	}
	else
	{
		if (Total(fx::Silence) > 0.f) { Say(TEXT("You are silenced.")); return false; }
		if (S.magicka < Cost) { Say(TEXT("You do not have enough magicka.")); return false; }
		S.magicka -= Cost;
		Ch->Practice(School, 0);
	}
	UE_LOG(LogAshMagic, Display, TEXT("Cast %s for %d magicka"), *Name, Cost);
	if (GetGameInstance()->GetWorld()) LastCast = GetGameInstance()->GetWorld()->GetTimeSeconds();
	Reveal(true);  // before the spell lands: it may be the one that hides
	Deliver(Sp->effects, Selected);
	return true;
}

bool UAshMagicSubsystem::Consume(const FString& ItemId)
{
	const ash::esm::WorldDatabase* D = Db();
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
	const ash::esm::BaseObject* B = D ? D->findItem(MgS(ItemId)) : nullptr;
	if (!Inv || !Ch || !B || (!B->potion && !B->ingredient)) return false;
	const FString Name = MgF(B->name.empty() ? B->id : B->name);
	// All harm and no good: for the blade, not for the one who holds it.
	if (B->potion && !B->potion->effects.empty() && AshPerks::Has(GetGameInstance(), AshPerks::Alchemy, 75) && !Inv->EquippedWeapon().IsEmpty()
		&& std::all_of(B->potion->effects.begin(), B->potion->effects.end(), [](const ash::esm::MagicEffect& E) { return ash::magic::harmful(E.effect); }))
	{
		if (!Inv->PlayerInventory().remove(B->id, 1)) return false;
		BladePoison = ItemId.ToLower();
		BladeStrokes = 3;
		Say(FString::Printf(TEXT("You put the %s on your weapon, enough for three blows."), *Name));
		return true;
	}
	if (!Inv->PlayerInventory().remove(B->id, 1)) return false;
	if (B->potion)
	{
		AffectSelf(B->potion->effects, ItemId.ToLower());
		Say(FString::Printf(TEXT("You drink the %s."), *Name));
		return true;
	}
	// Eating an ingredient gives a taste of its first effect (I): stronger and longer for an alchemist.
	std::vector<ash::esm::MagicEffect> Taste;
	if (B->ingredient->effects[0] >= 0)
	{
		const int32 Skill = Ch->Pc().skills[kAlchemy];
		ash::esm::MagicEffect E;
		E.effect = int16(B->ingredient->effects[0]);
		E.skill = int8(B->ingredient->skills[0]);
		E.attribute = int8(B->ingredient->attributes[0]);
		E.magnitudeMin = E.magnitudeMax = 1 + Skill / 20;
		E.duration = 10 + Skill / 5;
		Taste.push_back(E);
		AffectSelf(Taste, ItemId.ToLower());
	}
	Say(Taste.empty() ? FString::Printf(TEXT("You eat the %s."), *Name)
		: FString::Printf(TEXT("You eat the %s: %s."), *Name, UTF8_TO_TCHAR(ash::magic::effectName(Taste[0].effect))));
	Ch->Practice(kAlchemy, 1);
	return true;
}

// Ash.Cast [spell id], Ash.Learn <spell id>, Ash.Effects, Ash.Consume <item id> (tests).
static FAutoConsoleCommandWithWorldAndArgs GAshCastCmd(TEXT("Ash.Cast"), TEXT("Ash.Cast [spell id]: cast this spell the player knows, or the one in hand"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		if (UAshMagicSubsystem* M = UAshMagicSubsystem::Get(W))
		{
			if (A.Num()) M->Select(FString::Join(A, TEXT(" ")));
			M->Cast();
		}
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshLearnCmd(TEXT("Ash.Learn"), TEXT("Ash.Learn <spell id>: the player knows this spell; the id is not checked"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		if (UAshMagicSubsystem* M = UAshMagicSubsystem::Get(W); M && A.Num()) M->Learn(FString::Join(A, TEXT(" ")));
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshEffectsCmd(TEXT("Ash.Effects"), TEXT("Ash.Effects: log the player's health, magicka and fatigue and the magic at work on them"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* W)
	{
		UAshMagicSubsystem* M = UAshMagicSubsystem::Get(W);
		UAshCombatSubsystem* C = UAshCombatSubsystem::Get(W);
		if (!M || !C) return;
		const ash::combat::Stats& S = C->PlayerStats();
		UE_LOG(LogAshMagic, Display, TEXT("Health %.0f/%.0f, magicka %.0f/%.0f, fatigue %.0f/%.0f | %s"), S.health, S.maxHealth, S.magicka, S.maxMagicka,
			S.fatigue, S.maxFatigue, *FString::Join(M->Describe(), TEXT(", ")));
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshConsumeCmd(TEXT("Ash.Consume"), TEXT("Ash.Consume <item id>: drink a potion or eat an ingredient the player carries"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		if (UAshMagicSubsystem* M = UAshMagicSubsystem::Get(W); M && A.Num()) M->Consume(FString::Join(A, TEXT(" ")));
	}));

void UAshMagicSubsystem::SoulTrapped(const UAshReferenceComponent* Dead)
{
	const ash::esm::WorldDatabase* D = Db();
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	if (!Dead || !D || !Inv || Total(kSoulTrap, Dead) <= 0.f) return;
	const ash::esm::BaseObject* B = D->findBase(MgS(Dead->BaseId.ToString()));
	// A leveled placement's record is the list; the creature that stood there is what it resolves to.
	if (B && B->type == ash::esm::BaseType::LeveledCreature) B = ash::esm::resolveLeveledCreature(*D, *B);
	const int32 Soul = B && B->actor && B->actor->creature ? B->actor->creature->soul : 0;
	if (Soul <= 0) return;
	std::string Best;
	int32 BestRoom = MAX_int32;
	for (const ash::items::ItemStack& S : Inv->PlayerInventory().stacks())
	{
		const ash::esm::BaseObject* Gem = S.state.soul.empty() && S.id.rfind("misc_soulgem_", 0) == 0 ? D->findItem(S.id) : nullptr;
		if (!Gem) continue;
		const int32 Room = ash::magic::soulCapacity(*Gem->item);
		if (Room >= Soul && Room < BestRoom) { Best = S.id; BestRoom = Room; }
	}
	if (Best.empty()) { Say(TEXT("You have no soul gem that will hold that soul.")); return; }
	ash::items::StackState State;
	State.soul = B->id;
	for (char& C : State.soul) C = char(FChar::ToLower(C));
	Inv->PlayerInventory().remove(Best, 1);  // takes an empty one first
	Inv->PlayerInventory().add(Best, 1, State);
	UE_LOG(LogAshMagic, Display, TEXT("Soul of %s trapped (%d)"), *Dead->BaseId.ToString(), Soul);
	Say(TEXT("You trap a soul."));
}

// ---- Disease ----

bool UAshMagicSubsystem::HasDisease(int32 Kind) const
{
	const ash::esm::WorldDatabase* D = Db();
	if (!D) return false;
	for (const FString& Id : KnownSpells())
		if (const ash::esm::SpellData* Sp = D->findSpell(MgS(Id)); Sp && Sp->type == Kind) return true;
	return false;
}

bool UAshMagicSubsystem::HasCorprus() const
{
	const ash::esm::WorldDatabase* D = Db();
	if (!D) return false;
	constexpr int32 kCorprusEffect = 132;  // MGEF order
	for (const FString& Id : KnownSpells())
		if (const ash::esm::SpellData* Sp = D->findSpell(MgS(Id)))
			for (const ash::esm::MagicEffect& E : Sp->effects)
				if (E.effect == kCorprusEffect) return true;
	return false;
}

void UAshMagicSubsystem::CatchDisease(const AActor* From)
{
	const ash::esm::WorldDatabase* D = Db();
	const UAshReferenceComponent* R = From ? From->FindComponentByClass<UAshReferenceComponent>() : nullptr;
	if (!D || !R) return;
	const ash::esm::BaseObject* B = D->findBase(MgS(R->BaseId.ToString()));
	if (B && B->type == ash::esm::BaseType::LeveledCreature) B = ash::esm::resolveLeveledCreature(*D, *B);
	if (!B || !B->actor) return;
	const float Chance = D->gameFloat("fDiseaseXferChance", 2.5f) / 100.f;
	for (const std::string& Id : B->actor->spells)
	{
		const ash::esm::SpellData* Sp = D->findSpell(Id);
		if (!Sp || (Sp->type != ash::magic::kDisease && Sp->type != ash::magic::kBlight)) continue;
		const FString Name = MgF(Sp->id).ToLower();
		if (Knows(Name)) continue;
		constexpr int32 kResistCommon = 94, kResistBlight = 95, kWeakCommon = 32, kWeakBlight = 33;
		// Corprus is written down as a blight, but has a resistance of its own.
		const bool bBlight = Sp->type == ash::magic::kBlight, bCorprus = ash::magic::isCorprus(*Sp);
		const float Resist = bCorprus ? Total(fx::ResistCorprus) - Total(fx::WeaknessCorprus) : Total(bBlight ? kResistBlight : kResistCommon) - Total(bBlight ? kWeakBlight : kWeakCommon);
		if (Random() >= Chance * FMath::Clamp(1.f - Resist / 100.f, 0.f, 2.f)) continue;
		Learn(Name);
		InnateIn = 0.f;
		Say(FString::Printf(TEXT("You have contracted %s."), *MgF(Sp->name)));
	}
}

// ---- Turning spells aside ----

float UAshMagicSubsystem::Magnitude(const std::vector<ash::esm::MagicEffect>& Effects, int32 Range) const
{
	float Out = 0.f;
	for (const ash::esm::MagicEffect& E : Effects)
		if (E.range == Range) Out += float(E.magnitudeMin + E.magnitudeMax) * 0.5f * float(FMath::Max(1, E.duration));
	return Out;
}

bool UAshMagicSubsystem::Turned(std::vector<ash::esm::MagicEffect>& Effects, int32 Range, const FString& Source, UAshReferenceComponent* Protected, AActor* Caster)
{
	constexpr int32 kAbsorption = 67, kReflect = 68;
	if (Random() * 100.f < Total(kAbsorption, Protected))
	{
		// Taken as magicka: what the spell would cost to cast.
		const ash::esm::WorldDatabase* D = Db();
		UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
		if (D && Cb && !Protected)
		{
			ash::esm::SpellData Spell;
			Spell.effects = Effects;
			Spell.flags = 0x1;
			ash::combat::Stats& Mine = Cb->PlayerStats();
			Mine.magicka = FMath::Min(Mine.maxMagicka, Mine.magicka + float(ash::magic::baseCost(*D, Spell)));
			Say(TEXT("You absorb the spell."));
		}
		return true;
	}
	if (Random() * 100.f >= Total(kReflect, Protected)) return false;
	// Only what harms goes back, and of that only what can (ash::magic::reflectable); the rest lands all the same.
	std::vector<ash::esm::MagicEffect> Back, Stays;
	const ash::esm::WorldDatabase* D = Db();
	for (const ash::esm::MagicEffect& E : Effects)
		(E.range == Range && ash::magic::harmful(E.effect) && D && size_t(E.effect) < D->magicEffects().size() && ash::magic::reflectable(D->magicEffects()[size_t(E.effect)]) ? Back : Stays).push_back(E);
	if (Back.empty()) return false;
	Effects = Stays;
	// Sent back where it came from, once: the other side does not reflect it again.
	const APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController();
	AActor* Mirror = Protected ? Protected->GetOwner() : PC ? PC->GetPawn() : nullptr;
	AActor* Struck = Caster ? Caster : Protected && PC ? PC->GetPawn() : nullptr;
	if (UAshSpellShowSubsystem* Looks = GetGameInstance()->GetSubsystem<UAshSpellShowSubsystem>(); Looks && Mirror)
	{
		Looks->Once(TEXT("VFX_Reflect"), FVector(0, 0, Protected ? 90.f : 0.f), Mirror->GetRootComponent());
		if (Struck) Looks->Landed(Struck, Back, Range);
	}
	if (UAshReferenceComponent* R = Caster ? Caster->FindComponentByClass<UAshReferenceComponent>() : nullptr)
	{
		StateOf(R).HurtBy = Mirror;
		StateOf(R).bTheirs = Protected != nullptr;
		StateOf(R).Effects.add(MgS(Source), Back, Range, [this] { return Random(); });
		if (!Protected) Say(TEXT("You reflect the spell."));
	}
	else if (Protected && !Caster)
	{
		StateOf(nullptr).Effects.add(MgS(Source), Back, Range, [this] { return Random(); });
		Say(TEXT("Your spell is reflected."));
	}
	return std::none_of(Stays.begin(), Stays.end(), [Range](const ash::esm::MagicEffect& E) { return E.range == Range; });
}

void UAshMagicSubsystem::LandOnPlayer(const std::vector<ash::esm::MagicEffect>& Sent, int32 Range, const FString& Source, AActor* Caster)
{
	std::vector<ash::esm::MagicEffect> Effects = Sent;
	if (Turned(Effects, Range, Source, nullptr, Caster)) return;
	{
		UGameInstance* Own = GetGameInstance();
		const UAshCombatSubsystem* Guard = Own->GetSubsystem<UAshCombatSubsystem>();
		float Through = 1.f;
		if (Guard && Caster && Guard->ShieldFaces(Caster) && AshPerks::Has(Own, AshPerks::Block, 100)) Through *= 0.5f;
		if (AshPerks::Has(Own, AshPerks::Alteration, 100))
			Through *= 1.f - FMath::Clamp((Total(fx::Shield) + Total(fx::FireShield) + Total(fx::LightningShield) + Total(fx::FrostShield)) / 100.f, 0.f, 0.5f);
		if (Through < 1.f)
			for (ash::esm::MagicEffect& E : Effects)
				if (E.range == Range && ash::magic::harmful(E.effect)) { E.magnitudeMin = FMath::RoundToInt32(E.magnitudeMin * Through); E.magnitudeMax = FMath::RoundToInt32(E.magnitudeMax * Through); }
	}
	const APlayerController* PC
 = GetGameInstance()->GetFirstLocalPlayerController();
	if (UAshSpellShowSubsystem* Looks = GetGameInstance()->GetSubsystem<UAshSpellShowSubsystem>(); Looks && PC) Looks->Landed(PC->GetPawn(), Effects, Range);
	StateOf(nullptr).HurtBy = Caster;
	StateOf(nullptr).Effects.add(MgS(Source), Effects, Range, [this] { return Random(); });
	for (const ash::esm::MagicEffect& E : Effects)
		if (E.range == Range && Caster && (E.effect == fx::AbsorbAttribute || E.effect == fx::AbsorbSkill)) Gain(E, MgS(Source), Caster);
	const UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	if (!Inv) return;
	for (const ash::esm::MagicEffect& E : Effects)
	{
		if (E.range != Range) continue;
		const float Harm = float(E.magnitudeMin + E.magnitudeMax) * 0.5f * float(FMath::Max(1, E.duration));
		if (E.effect == 37 && !Inv->EquippedWeapon().IsEmpty()) AshWear::Damage(GetGameInstance(), Inv->EquippedWeapon(), Harm);
		if (E.effect == 38)
			for (const FString& A : Inv->EquippedArmor()) AshWear::Damage(GetGameInstance(), A, Harm);
	}
}

// ---- Charge ----

TArray<FString> UAshMagicSubsystem::SpentItems() const
{
	TArray<FString> Out;
	ChargeUsed.GetKeys(Out);
	return Out;
}

void UAshMagicSubsystem::Recharge(const FString& ItemId, float Amount)
{
	if (float* Used = ChargeUsed.Find(ItemId.ToLower()))
		if ((*Used -= Amount) <= 0.f) ChargeUsed.Remove(ItemId.ToLower());
}

void UAshMagicSubsystem::ActorDrinks(UAshReferenceComponent* Who, const std::vector<ash::esm::MagicEffect>& Effects, const FString& Source)
{
	StateOf(Who).Effects.add(MgS(Source), Effects, ash::magic::kRangeSelf, [this] { return Random(); });
}
