#include "AshLocks.h"
#include "AshPick.h"
#include "AshPerks.h"
#include "AshChance.h"
#include "AshRules.h"
#include "AshBehind.h"
#include "AshCombat.h"
#include "ash/combat/Crime.h"
#include "AshCharacter.h"
#include "AshInventory.h"
#include "AshMagic.h"
#include "AshMessages.h"
#include "AshGamepad.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "AshTone.h"
#include "AshChatter.h"
#include "AshDialogue.h"
#include "AshDoors.h"
#include "AshWear.h"
#include "GameFramework/PlayerController.h"
#include "ash/items/Craft.h"
#include "ash/magic/Magic.h"
#include "Engine/GameInstance.h"
#include "ash/character/Character.h"
#include "ash/esm/WorldDatabase.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshLocks, Log, All);

namespace
{
constexpr int32 kSecurity = 18;  // skill index

FString LockName(const ash::esm::BaseObject& B) { return FString(UTF8_TO_TCHAR(B.name.empty() ? B.id.c_str() : B.name.c_str())); }

void Say(UObject* Context, const FString& Text)
{
	UE_LOG(LogAshLocks, Display, TEXT("%s"), *Text);
	if (UAshMessageSubsystem* M = UAshMessageSubsystem::Get(Context)) M->Show(Text);
}

struct FTool
{
	const ash::esm::BaseObject* Item = nullptr;
	FString Id;             // which of them
	float Power = 0.f;      // the highest level it can deal with
	bool bBegun = false;    // partly used
};

float SecurityPower(UGameInstance* GI)
{
	UAshCombatSubsystem* Cb = GI->GetSubsystem<UAshCombatSubsystem>();
	if (!Cb) return 0.f;
	const ash::combat::Stats& Live = Cb->PlayerStats();  // magic counts
	return ash::items::securityPower(Live.skills[kSecurity], Live.attributes[ash::character::Agility], Live.attributes[ash::character::Luck]);
}

// The best lockpick or probe carried, and how far the player's skill takes it. Of two as good, the one begun.
FTool BestTool(UGameInstance* GI, ash::esm::BaseType Type)
{
	FTool Best;
	UAshInventorySubsystem* Inv = GI->GetSubsystem<UAshInventorySubsystem>();
	const UAshScriptSubsystem* Sc = GI->GetSubsystem<UAshScriptSubsystem>();
	const ash::esm::WorldDatabase* D = Sc ? Sc->World() : nullptr;
	if (!Inv || !D) return Best;
	const float Skill = SecurityPower(GI);
	for (const ash::items::ItemStack& S : Inv->PlayerInventory().stacks())
		if (const ash::esm::BaseObject* B = D->findItem(S.id); B && B->type == Type && B->item)
		{
			const FString Id = UTF8_TO_TCHAR(S.id.c_str());
			const float Power = Skill * B->item->quality;
			int32 Left = 0, Most = 0;
			const bool bBegun = AshWear::Uses(GI, Id, Left, Most) && Left < Most;
			if (Power > Best.Power || (Best.Item && Power == Best.Power && bBegun && !Best.bBegun)) Best = {B, Id, Power, bBegun};
		}
	return Best;
}

// What it takes to disarm: a stronger trap costs more to cast.
const ash::esm::SpellData* TrapOf(UGameInstance* GI, const UAshReferenceComponent* Ref, const FString& Spell)
{
	const UAshReferenceState* State = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
	const UAshScriptSubsystem* Sc = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	if (!State || !Ref || Spell.IsEmpty() || State->Disarmed.Contains(Ref->Key()) || !Sc || !Sc->World()) return nullptr;
	return Sc->World()->findSpell(TCHAR_TO_UTF8(*Spell));
}

// Opened by magic from further off than a hand reaches.
constexpr float kArm = 300.f;
bool FromAfar(UGameInstance* GI, const UAshReferenceComponent* Ref)
{
	const UAshMagicSubsystem* Mg = GI->GetSubsystem<UAshMagicSubsystem>();
	const APlayerController* PC = GI->GetFirstLocalPlayerController();
	if (!Mg || !PC || !Ref->GetOwner() || Mg->Total(ash::magic::fx::Telekinesis) <= 0.f) return false;
	FVector Eye, Mid, Half;
	FRotator Way;
	AshView::Aim(PC, Eye, Way);  // their own eyes, not the camera behind them
	Ref->GetOwner()->GetActorBounds(false, Mid, Half);
	return FMath::Sqrt(FBox(Mid - Half, Mid + Half).ComputeSquaredDistanceToPoint(Eye)) > kArm;
}
}  // namespace

namespace
{
float Tired(UGameInstance* GI)  // 0.75 worn out, 1.25 rested
{
	UAshCombatSubsystem* Cb = GI->GetSubsystem<UAshCombatSubsystem>();
	if (!Cb) return 1.f;
	const ash::combat::Stats& S = Cb->PlayerStats();
	return 0.75f + 0.5f * (S.maxFatigue > 0.f ? FMath::Clamp(S.fatigue / S.maxFatigue, 0.f, 1.f) : 1.f);
}

float ChanceWith(UGameInstance* GI, const ash::esm::WorldDatabase& D, const FTool& Tool, const char* Mult, float MultElse, float Level)
{
	return ash::items::lockChance(SecurityPower(GI), Tool.Item->item->quality, Tired(GI), D.gameFloat(Mult, MultElse), Level);
}

FString Words(const ash::esm::WorldDatabase& D, const char* Id, const char* Else) { return UTF8_TO_TCHAR(D.gameString(Id, Else).c_str()); }
}

// Somebody's home: what stands in there is theirs. The data hardly ever says whose a door is.
bool AshLocks::IsSomebodysHome(const UGameInstance* GI, const FString& Room)
{
	const UAshScriptSubsystem* Sc = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	const UAshDialogueSubsystem* Talk = GI ? GI->GetSubsystem<UAshDialogueSubsystem>() : nullptr;
	const ash::esm::MergedCell* In = Sc && Sc->World() && !Room.IsEmpty() ? Sc->World()->findInterior(TCHAR_TO_UTF8(*Room)) : nullptr;
	if (!In) return false;
	for (const auto& Placed : In->refs)
	{
		const ash::esm::CellRef& R = Placed.ref;
		if (!R.ownerGlobal.empty()) continue;  // a room for rent
		if (!R.owner.empty() && ash::esm::toLowerAscii(R.owner) != "player") return true;
		if (R.faction.empty()) continue;
		const int32 Rank = Talk ? Talk->FactionRank(FString(UTF8_TO_TCHAR(R.faction.c_str())).ToLower()) : -1;
		if (Rank < R.factionRank || Rank < 0) return true;
	}
	return false;
}

AshLocks::EResult AshLocks::TryUnlock(UObject* Context, int32 LockLevel, const FString& KeyId, bool bOwned, const UAshReferenceComponent* Ref, TFunction<void()> Opened)
{
	UGameInstance* GI = Context && Context->GetWorld() ? Context->GetWorld()->GetGameInstance() : nullptr;
	UAshInventorySubsystem* Inv = GI ? GI->GetSubsystem<UAshInventorySubsystem>() : nullptr;
	const UAshScriptSubsystem* Sc = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	const ash::esm::WorldDatabase* D = Sc ? Sc->World() : nullptr;
	if (!Inv || !D) return EResult::No;
	if (!KeyId.IsEmpty() && Inv->PlayerInventory().count(TCHAR_TO_UTF8(*KeyId.ToLower())) > 0)
	{
		const ash::esm::BaseObject* Key = D->findItem(TCHAR_TO_UTF8(*KeyId));
		Say(Context, FString::Printf(TEXT("You unlock it with the %s."), Key ? *LockName(*Key) : *KeyId));
		return EResult::Yes;
	}
	const FTool Pick = BestTool(GI, ash::esm::BaseType::Lockpick);
	if (!Pick.Item)
	{
		Say(Context, FString::Printf(TEXT("Locked (level %d). You need a key or a lockpick."), LockLevel));
		return EResult::No;
	}
	const auto Work = [GI](const ash::esm::BaseObject* Tool) { if (UAshCombatSubsystem* Cb = GI->GetSubsystem<UAshCombatSubsystem>()) Cb->ShowTool(Tool); };
	const float Chance = ChanceWith(GI, *D, Pick, "fPickLockMult", -1.f, float(LockLevel));
	Work(Pick.Item);
	if (Chance <= 0.f)
	{
		AshTone::PlayAlways(GI, TEXT("Open Lock Fail"));
		Say(Context, FString::Printf(TEXT("Locked (level %d). It is beyond you and the %s."), LockLevel, *LockName(*Pick.Item)));
		return EResult::No;
	}
	const TWeakObjectPtr<UObject> Weak = Context;
	// Working at what belongs to others is a crime from the first moment somebody sees it, whether it opens or not (the owner, 1 January 2027): once.
	const TSharedRef<bool> bSeen = MakeShared<bool>(false);
	const UAshInventorySubsystem* Things = GI->GetSubsystem<UAshInventorySubsystem>();
	const FString Whose = Things ? Things->TheftOwner(Ref) : FString();
	const auto Look = [GI, bOwned, bSeen, Whose]()
	{
		UAshCombatSubsystem* Cb = bOwned && !*bSeen ? GI->GetSubsystem<UAshCombatSubsystem>() : nullptr;
		if (!Cb) return true;
		const int32 Before = Cb->Bounty;
		Cb->CommitCrime(uint8(ash::combat::Crime::Trespass), nullptr, 0, Whose);
		return *bSeen = Cb->Bounty > Before;
	};
	const auto Done = [GI, Weak, Look]()
	{
		Say(Weak.IsValid() ? Weak.Get() : GI, TEXT("You pick the lock."));
		Look();
		if (UAshCharacterSubsystem* Ch = GI->GetSubsystem<UAshCharacterSubsystem>()) Ch->Practice(kSecurity, 1);
		if (const UAshDoorComponent* Door = Cast<UAshDoorComponent>(Weak.Get())) AshChatter::BrokeInto(Door->DestCellName);
	};
	if (!AshRules::IsNew(EAshRule::Locks))
	{
		// The original's way: each try costs a use, and the dice decide.
		AshWear::Spend(GI, Pick.Id);
		if (float(AshChance::Roll()) >= Chance)
		{
			AshTone::PlayAlways(GI, TEXT("Open Lock Fail"));
			Say(Context, Words(*D, "sLockFail", "You fail to pick the lock."));
			Look();
			return EResult::No;
		}
		Done();
		return EResult::Yes;
	}
	const ash::items::LockFeel Feel = ash::items::lockFeel(Chance);
	if (Feel.atATouch || !Ref || (LockLevel <= 50 && AshPerks::Has(GI, AshPerks::Security, 100)))
	{
		AshWear::Spend(GI, Pick.Id);
		Done();
		return EResult::Yes;
	}
	AshPick::FWork Task;
	Task.At = Ref->GetOwner();
	Task.Title = FString::Printf(TEXT("Lock, level %d"), LockLevel);
	Task.ToolId = Pick.Id;
	Task.Half = Feel.half;
	Task.Strain = Feel.strain;
	Task.Spot = ash::items::lockSpot(GetTypeHash(Ref->Key()));
	Task.bTells = AshPerks::Has(GI, AshPerks::Security, 25);
	Task.bSide = AshPerks::Has(GI, AshPerks::Security, 50);
	Task.Again = [GI]() { return BestTool(GI, ash::esm::BaseType::Lockpick).Id; };
	if (bOwned) Task.Watched = Look;
	Task.Done = [Done, Opened]() { Done(); if (Opened) Opened(); };
	return AshPick::Begin(GI, MoveTemp(Task)) ? EResult::Begun : EResult::No;
}

FString AshLocks::LockWords(UGameInstance* GI, int32 LockLevel, const FString& KeyId)
{
	if (!GI || LockLevel <= 0) return FString();
	FString Out = FString::Printf(TEXT("Locked, level %d"), LockLevel);
	UAshInventorySubsystem* Inv = GI->GetSubsystem<UAshInventorySubsystem>();
	const UAshScriptSubsystem* Sc = GI->GetSubsystem<UAshScriptSubsystem>();
	const ash::esm::WorldDatabase* D = Sc ? Sc->World() : nullptr;
	const ash::esm::BaseObject* Key = D && !KeyId.IsEmpty() ? D->findItem(TCHAR_TO_UTF8(*KeyId)) : nullptr;
	if (!Inv || !Key) return Out;
	const FTool Pick = BestTool(GI, ash::esm::BaseType::Lockpick);
	if (Inv->PlayerInventory().count(TCHAR_TO_UTF8(*KeyId.ToLower())) > 0) Out += TEXT("\nYou have the ") + LockName(*Key);
	else if (!Pick.Item || ChanceWith(GI, *D, Pick, "fPickLockMult", -1.f, float(LockLevel)) <= 0.f) Out += TEXT("\nNeeds the ") + LockName(*Key);
	return Out;
}

FString AshLocks::TrapWords(UGameInstance* GI, const UAshReferenceComponent* Ref, const FString& TrapSpell)
{
	const ash::esm::SpellData* Spell = TrapOf(GI, Ref, TrapSpell);
	if (!Spell || !ash::items::noticesTrap(SecurityPower(GI), Spell->cost)) return FString();
	const FTool Probe = BestTool(GI, ash::esm::BaseType::Probe);
	return !Probe.Item ? TEXT("Trapped") : Probe.Power >= Spell->cost ? TEXT("Trapped: your probe will do") : TEXT("Trapped: too much for your probe");
}

bool AshLocks::SpringTrap(UObject* Context, const UAshReferenceComponent* Ref, const FString& TrapSpell)
{
	UGameInstance* GI = Context && Context->GetWorld() ? Context->GetWorld()->GetGameInstance() : nullptr;
	const ash::esm::SpellData* Spell = TrapOf(GI, Ref, TrapSpell);
	if (!Spell) return false;
	const auto Spent = [GI, Key = Ref->Key()]() { GI->GetSubsystem<UAshReferenceState>()->Disarmed.Add(Key); };
	if (FromAfar(GI, Ref))
	{
		Spent();
		Say(Context, TEXT("It was trapped, and the trap springs on nobody."));
		return false;
	}
	const FTool Probe = BestTool(GI, ash::esm::BaseType::Probe);
	if (Probe.Item)
		if (UAshCombatSubsystem* Cb = GI->GetSubsystem<UAshCombatSubsystem>()) Cb->ShowTool(Probe.Item);
	const TWeakObjectPtr<UObject> Weak = Context;
	const auto Cleared = [GI, Weak, Spent]()
	{
		Spent();
		AshTone::PlayAlways(GI, TEXT("Disarm Trap"));
		Say(Weak.IsValid() ? Weak.Get() : GI, TEXT("You disarm the trap."));
		if (UAshCharacterSubsystem* Ch = GI->GetSubsystem<UAshCharacterSubsystem>()) Ch->Practice(kSecurity, 0);
		if (AshPerks::Has(GI, AshPerks::Security, 75))
			if (UAshInventorySubsystem* Inv = GI->GetSubsystem<UAshInventorySubsystem>()) { Inv->PlayerInventory().add("repair_prongs", 1); Say(Weak.IsValid() ? Weak.Get() : GI, TEXT("You keep the parts of it: a prong to mend things with.")); }
	};
	const auto Bites = [GI, Weak, Spent, TrapSpell, bProbe = Probe.Item != nullptr, Name = FString(UTF8_TO_TCHAR(Spell->name.c_str()))]()
	{
		Spent();
		if (bProbe) AshTone::PlayAlways(GI, TEXT("Disarm Trap Fail"));
		Say(Weak.IsValid() ? Weak.Get() : GI, Name.IsEmpty() ? FString(TEXT("It was trapped!")) : FString::Printf(TEXT("It was trapped! %s"), *Name));
		AshPad::Shake(0.6f, 0.3f);
		if (UAshMagicSubsystem* M = GI->GetSubsystem<UAshMagicSubsystem>()) M->StrikeAtOnce(TrapSpell);
	};
	if (Probe.Item && !AshRules::IsNew(EAshRule::Locks))
	{
		// The original's way: a try a press, and a failure leaves the trap as it was.
		const float Chance = ChanceWith(GI, *GI->GetSubsystem<UAshScriptSubsystem>()->World(), Probe, "fTrapCostMult", 0.f, float(Spell->cost));
		AshWear::Spend(GI, Probe.Id);
		if (float(AshChance::Roll()) < Chance) { Cleared(); return true; }
		AshTone::PlayAlways(GI, TEXT("Disarm Trap Fail"));
		Say(Context, Words(*GI->GetSubsystem<UAshScriptSubsystem>()->World(), "sTrapFail", "You fail to disarm the trap."));
		return true;
	}
	if (Probe.Item && Probe.Power >= Spell->cost)
	{
		const ash::items::LockFeel Feel = ash::items::lockFeel(Probe.Power - Spell->cost);
		if (Feel.atATouch) { AshWear::Spend(GI, Probe.Id); Cleared(); return true; }
		AshPick::FWork Task;
		Task.bTrap = true;
		Task.At = Ref->GetOwner();
		Task.Title = TEXT("A trap");
		Task.ToolId = Probe.Id;
		Task.Half = Feel.half;
		Task.Strain = Feel.strain;
		Task.Done = Cleared;
		Task.Failed = Bites;
		if (AshPick::Begin(GI, MoveTemp(Task))) return true;
	}
	Bites();
	return false;
}
