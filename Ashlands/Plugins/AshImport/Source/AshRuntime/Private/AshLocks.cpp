#include "AshLocks.h"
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

bool AshLocks::TryUnlock(UObject* Context, int32 LockLevel, const FString& KeyId, bool bOwned)
{
	UGameInstance* GI = Context && Context->GetWorld() ? Context->GetWorld()->GetGameInstance() : nullptr;
	UAshInventorySubsystem* Inv = GI ? GI->GetSubsystem<UAshInventorySubsystem>() : nullptr;
	const UAshScriptSubsystem* Sc = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	const ash::esm::WorldDatabase* D = Sc ? Sc->World() : nullptr;
	if (!Inv || !D) return false;
	if (!KeyId.IsEmpty() && Inv->PlayerInventory().count(TCHAR_TO_UTF8(*KeyId.ToLower())) > 0)
	{
		const ash::esm::BaseObject* Key = D->findItem(TCHAR_TO_UTF8(*KeyId));
		Say(Context, FString::Printf(TEXT("You unlock it with the %s."), Key ? *LockName(*Key) : *KeyId));
		return true;
	}
	const FTool Pick = BestTool(GI, ash::esm::BaseType::Lockpick);
	if (!Pick.Item)
	{
		Say(Context, FString::Printf(TEXT("Locked (level %d). You need a key or a lockpick."), LockLevel));
		return false;
	}
	const auto Work = [GI](const ash::esm::BaseObject* Tool) { if (UAshCombatSubsystem* Cb = GI->GetSubsystem<UAshCombatSubsystem>()) Cb->ShowTool(Tool); };
	Work(Pick.Item);
	if (Pick.Power < LockLevel)
	{
		AshTone::PlayAlways(GI, TEXT("Open Lock Fail"));
		Say(Context, FString::Printf(TEXT("Locked (level %d). With the %s you can manage %d."), LockLevel, *LockName(*Pick.Item), FMath::FloorToInt32(Pick.Power)));
		return false;
	}
	Say(Context, TEXT("You pick the lock."));
	if (bOwned)
		if (UAshCombatSubsystem* Cb = GI->GetSubsystem<UAshCombatSubsystem>()) Cb->CommitCrime(uint8(ash::combat::Crime::Trespass), nullptr);
	if (UAshCharacterSubsystem* Ch = GI->GetSubsystem<UAshCharacterSubsystem>()) Ch->Practice(kSecurity, 1);
	AshWear::Spend(GI, Pick.Id);
	if (const UAshDoorComponent* Door = Cast<UAshDoorComponent>(Context)) AshChatter::BrokeInto(Door->DestCellName);
	return true;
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
	else if (!Pick.Item || Pick.Power < LockLevel) Out += TEXT("\nNeeds the ") + LockName(*Key);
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
	GI->GetSubsystem<UAshReferenceState>()->Disarmed.Add(Ref->Key());
	if (FromAfar(GI, Ref))
	{
		Say(Context, TEXT("It was trapped, and the trap springs on nobody."));
		return false;
	}
	const FTool Probe = BestTool(GI, ash::esm::BaseType::Probe);
	if (Probe.Item)
		if (UAshCombatSubsystem* Cb = GI->GetSubsystem<UAshCombatSubsystem>()) Cb->ShowTool(Probe.Item);
	if (Probe.Item && Probe.Power >= Spell->cost)
	{
		AshTone::PlayAlways(GI, TEXT("Disarm Trap"));
		Say(Context, TEXT("You disarm the trap."));
		if (UAshCharacterSubsystem* Ch = GI->GetSubsystem<UAshCharacterSubsystem>()) Ch->Practice(kSecurity, 0);
		AshWear::Spend(GI, Probe.Id);
		return true;
	}
	if (Probe.Item) AshTone::PlayAlways(GI, TEXT("Disarm Trap Fail"));
	Say(Context, Spell->name.empty() ? FString(TEXT("It was trapped!")) : FString::Printf(TEXT("It was trapped! %s"), UTF8_TO_TCHAR(Spell->name.c_str())));
	AshPad::Shake(0.6f, 0.3f);
	if (UAshMagicSubsystem* M = GI->GetSubsystem<UAshMagicSubsystem>()) M->StrikeAtOnce(TrapSpell);
	return false;
}
