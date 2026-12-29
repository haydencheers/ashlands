#include "AshLocks.h"
#include "AshCombat.h"
#include "ash/combat/Crime.h"
#include "AshCharacter.h"
#include "AshInventory.h"
#include "AshMagic.h"
#include "AshMessages.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "AshTone.h"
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
	float Power = 0.f;  // the highest level it can deal with
};

// The best lockpick or probe carried, and how far the player's skill takes it.
FTool BestTool(UGameInstance* GI, ash::esm::BaseType Type)
{
	FTool Best;
	UAshInventorySubsystem* Inv = GI->GetSubsystem<UAshInventorySubsystem>();
	UAshCharacterSubsystem* Ch = GI->GetSubsystem<UAshCharacterSubsystem>();
	const UAshScriptSubsystem* Sc = GI->GetSubsystem<UAshScriptSubsystem>();
	const ash::esm::WorldDatabase* D = Sc ? Sc->World() : nullptr;
	if (!Inv || !Ch || !D) return Best;
	const ash::character::Character& Pc = Ch->Pc();
	UAshCombatSubsystem* Cb = GI->GetSubsystem<UAshCombatSubsystem>();
	const ash::combat::Stats* Live = Cb ? &Cb->PlayerStats() : nullptr;  // magic counts
	const float Skill = Live ? Live->skills[kSecurity] + Live->attributes[ash::character::Agility] / 5.f + Live->attributes[ash::character::Luck] / 10.f
		: Pc.skills[kSecurity] + Pc.attributes[ash::character::Agility] / 5.f + Pc.attributes[ash::character::Luck] / 10.f;
	for (const ash::items::ItemStack& S : Inv->PlayerInventory().stacks())
		if (const ash::esm::BaseObject* B = D->findItem(S.id); B && B->type == Type && B->item)
			if (const float Power = Skill * B->item->quality; Power > Best.Power) Best = {B, Power};
	return Best;
}

// One use of a tool; the last one breaks it.
void Wear(UGameInstance* GI, const FTool& Tool)
{
	UAshReferenceState* State = GI->GetSubsystem<UAshReferenceState>();
	UAshInventorySubsystem* Inv = GI->GetSubsystem<UAshInventorySubsystem>();
	if (!State || !Inv || !Tool.Item || Tool.Item->item->uses <= 0) return;
	const FString Id = FString(UTF8_TO_TCHAR(Tool.Item->id.c_str())).ToLower();
	int32& Used = State->ToolWear.FindOrAdd(Id);
	if (++Used < Tool.Item->item->uses) return;
	Used = 0;
	Inv->PlayerInventory().remove(TCHAR_TO_UTF8(*Id), 1);
	Say(Inv, FString::Printf(TEXT("Your %s has broken."), *LockName(*Tool.Item)));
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
	Wear(GI, Pick);
	return true;
}

void AshLocks::SpringTrap(UObject* Context, const UAshReferenceComponent* Ref, const FString& TrapSpell)
{
	UGameInstance* GI = Context && Context->GetWorld() ? Context->GetWorld()->GetGameInstance() : nullptr;
	UAshReferenceState* State = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
	const UAshScriptSubsystem* Sc = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	const ash::esm::WorldDatabase* D = Sc ? Sc->World() : nullptr;
	if (!State || !D || !Ref || TrapSpell.IsEmpty() || State->Disarmed.Contains(Ref->Key())) return;
	State->Disarmed.Add(Ref->Key());
	const ash::esm::SpellData* Spell = D->findSpell(TCHAR_TO_UTF8(*TrapSpell));
	// A stronger trap costs more to cast.
	const FTool Probe = BestTool(GI, ash::esm::BaseType::Probe);
	if (Probe.Item && (!Spell || Probe.Power >= Spell->cost))
	{
		AshTone::PlayAlways(GI, TEXT("Disarm Trap"));
		Say(Context, TEXT("You disarm the trap."));
		if (UAshCharacterSubsystem* Ch = GI->GetSubsystem<UAshCharacterSubsystem>()) Ch->Practice(kSecurity, 0);
		Wear(GI, Probe);
		return;
	}
	if (Probe.Item) AshTone::PlayAlways(GI, TEXT("Disarm Trap Fail"));
	Say(Context, TEXT("It was trapped!"));
	if (UAshMagicSubsystem* M = GI->GetSubsystem<UAshMagicSubsystem>()) M->ScriptCast(nullptr, TrapSpell);
}
