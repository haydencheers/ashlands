#include "AshWear.h"
#include "AshPerks.h"
#include "AshTone.h"
#include "AshChance.h"
#include "AshCombat.h"
#include "ash/combat/Combat.h"
#include "ash/items/Craft.h"
#include "AshCharacter.h"
#include "AshInventory.h"
#include "AshMessages.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "ash/character/Character.h"
#include "ash/esm/WorldDatabase.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshWear, Log, All);

namespace
{
constexpr int32 kArmorer = 1;  // skill index

const ash::esm::BaseObject* WearItem(UGameInstance* GI, const FString& Id)
{
	const UAshScriptSubsystem* Sc = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	return Sc && Sc->World() ? Sc->World()->findItem(TCHAR_TO_UTF8(*Id)) : nullptr;
}

int32 MaxCondition(const ash::esm::BaseObject* B)
{
	return B && B->item && (B->type == ash::esm::BaseType::Weapon || B->type == ash::esm::BaseType::Armor) ? B->item->health : 0;
}

void WearSay(UGameInstance* GI, const FString& Text)
{
	UE_LOG(LogAshWear, Display, TEXT("%s"), *Text);
	if (UAshMessageSubsystem* M = GI->GetSubsystem<UAshMessageSubsystem>()) M->Show(Text);
}
}  // namespace

float AshWear::Condition(UGameInstance* GI, const FString& ItemId)
{
	if (int32 Left = 0, Most = 0; Uses(GI, ItemId, Left, Most)) return float(Left) / Most;
	const UAshReferenceState* State = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
	const float* Lost = State ? State->ItemWear.Find(ItemId.ToLower()) : nullptr;
	if (!Lost) return 1.f;
	const int32 Max = MaxCondition(WearItem(GI, ItemId));
	return Max > 0 ? FMath::Clamp(1.f - *Lost / Max, 0.f, 1.25f) : 1.f;  // past whole: a master's work (AshPerks)
}

bool AshWear::Mends(UGameInstance* GI, const FString& ItemId) { return MaxCondition(WearItem(GI, ItemId)) > 0; }

bool AshWear::Uses(UGameInstance* GI, const FString& ItemId, int32& Left, int32& Most)
{
	using ash::esm::BaseType;
	const UAshReferenceState* State = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
	const ash::esm::BaseObject* B = WearItem(GI, ItemId);
	if (!State || !B || !B->item || B->item->uses <= 0 || (B->type != BaseType::Lockpick && B->type != BaseType::Probe && B->type != BaseType::RepairItem)) return false;
	Most = B->item->uses;
	Left = FMath::Clamp(Most - State->ToolWear.FindRef(ItemId.ToLower()), 0, Most);
	return true;
}

FString AshWear::Spend(UGameInstance* GI, const FString& ItemId)
{
	UAshReferenceState* State = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
	UAshInventorySubsystem* Inv = GI ? GI->GetSubsystem<UAshInventorySubsystem>() : nullptr;
	int32 Left = 0, Most = 0;
	if (!State || !Inv || !Uses(GI, ItemId, Left, Most)) return ItemId.ToLower();
	const FString Id = Inv->Single(Inv->PlayerInventory(), Inv->Held(ItemId));
	if (++State->ToolWear.FindOrAdd(Id) < Most) return Id;
	const FString Name = Inv->DisplayName(Id);
	State->ToolWear.Remove(Id);
	Inv->PlayerInventory().remove(TCHAR_TO_UTF8(*Id), 1);
	WearSay(GI, FString::Printf(TEXT("Your %s has broken."), *Name));
	return FString();
}

float AshWear::Factor(UGameInstance* GI, const FString& ItemId) { return 0.5f + 0.5f * Condition(GI, ItemId); }

void AshWear::Damage(UGameInstance* GI, const FString& ItemId, float Amount)
{
	UAshReferenceState* State = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
	const int32 Max = MaxCondition(WearItem(GI, ItemId));
	if (!State || Max <= 0 || Amount <= 0.f) return;
	UAshInventorySubsystem* Inv = GI->GetSubsystem<UAshInventorySubsystem>();
	if (!Inv) return;
	const FString Id = Inv->Single(Inv->PlayerInventory(), Inv->Held(ItemId));
	float& Lost = State->ItemWear.FindOrAdd(Id);
	const bool bWasWhole = Lost < Max;
	Lost = FMath::Min(float(Max), Lost + Amount);
	if (bWasWhole && Lost >= Max)
	{
		WearSay(GI, FString::Printf(TEXT("Your %s has broken."), *Inv->DisplayName(Id)));
		Inv->Unequip(Id);
	}
}

FString AshWear::DamageTheirs(UGameInstance* GI, const UAshReferenceComponent* Whose, const FString& ItemId, float Amount)
{
	UAshReferenceState* State = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
	UAshInventorySubsystem* Inv = GI ? GI->GetSubsystem<UAshInventorySubsystem>() : nullptr;
	const int32 Max = MaxCondition(WearItem(GI, ItemId));
	if (!State || !Inv || !Whose || Max <= 0 || Amount <= 0.f) return ItemId;
	const FString Id = Inv->Single(Inv->InventoryOf(Whose), ItemId);
	float& Lost = State->ItemWear.FindOrAdd(Id);
	Lost = FMath::Min(float(Max), Lost + Amount);
	return Id;
}

float AshWear::MendsTo(UGameInstance* GI) { return AshPerks::Has(GI, AshPerks::Armorer, 100) ? 1.25f : AshPerks::Has(GI, AshPerks::Armorer, 50) ? 1.1f : 1.f; }

bool AshWear::Repair(UGameInstance* GI, FString& HammerId, const FString& Target)
{
	UAshReferenceState* State = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
	UAshInventorySubsystem* Inv = GI ? GI->GetSubsystem<UAshInventorySubsystem>() : nullptr;
	UAshCharacterSubsystem* Ch = GI ? GI->GetSubsystem<UAshCharacterSubsystem>() : nullptr;
	const ash::esm::BaseObject* Hammer = WearItem(GI, HammerId);
	if (!State || !Inv || !Ch || !Hammer || !Hammer->item) return false;
	FString Worst;
	const float Best = MendsTo(GI);
	float WorstCondition = Target.IsEmpty() ? 1.f : Best;
	for (const ash::items::ItemStack& S : Inv->PlayerInventory().stacks())
	{
		const FString Id = UTF8_TO_TCHAR(S.id.c_str());
		if (const float C = Mends(GI, Id) ? Condition(GI, Id) : 1.f; C < WorstCondition && (Target.IsEmpty() || Id.Equals(Target, ESearchCase::IgnoreCase))) { Worst = Id; WorstCondition = C; }
	}
	if (Worst.IsEmpty()) { WearSay(GI, TEXT("Nothing needs repair.")); return false; }
	UAshCombatSubsystem* Cb = GI->GetSubsystem<UAshCombatSubsystem>();
	const FString Name = Inv->DisplayName(Worst), Kind = HammerId;
	const int32 Skill = Cb ? Cb->PlayerStats().skills[kArmorer] : Ch->Pc().skills[kArmorer];
	const int32 Chance = Cb ? ash::items::mendChance(Skill, Cb->PlayerStats().attributes[ash::character::Strength], Cb->PlayerStats().attributes[ash::character::Luck],
		Cb->PlayerStats().maxFatigue > 0.f ? Cb->PlayerStats().fatigue / Cb->PlayerStats().maxFatigue : 1.f) : 50;
	const bool bFailed = !AshChance::Comes(Chance);
	if (!bFailed)
	{
		float& Lost = State->ItemWear.FindOrAdd(Worst.ToLower());
		Lost = FMath::Max((1.f - Best) * MaxCondition(WearItem(GI, Worst)), Lost - Hammer->item->quality * (10.f + Skill));
		if (Lost == 0.f) State->ItemWear.Remove(Worst.ToLower());
		WearSay(GI, FString::Printf(TEXT("You repair the %s: %d%%."), *Name, FMath::RoundToInt(100.f * Condition(GI, Worst))));
		AshTone::PlayAlways(GI, TEXT("Repair"));
		Ch->Practice(kArmorer, 0);
		if (UAshScriptSubsystem* Sc = GI->GetSubsystem<UAshScriptSubsystem>()) Sc->TellCarried(Worst, "onpcrepair");
	}
	else
	{
		WearSay(GI, FString::Printf(TEXT("You fail to repair the %s."), *Name));
		AshTone::PlayAlways(GI, TEXT("repair fail"));
	}
	// One use of the hammer either way. When it breaks the next of its kind is taken up, if there is one.
	const bool bSpared = bFailed ? AshPerks::Has(GI, AshPerks::Armorer, 25) : AshPerks::Has(GI, AshPerks::Armorer, 75) && FMath::RandBool();
	if (bSpared) return true;
	const FString Now = Spend(GI, HammerId);
	HammerId = Now.IsEmpty() ? FString(UTF8_TO_TCHAR(std::string(ash::items::kindOf(TCHAR_TO_UTF8(*Kind))).c_str())) : Now;
	return true;
}

// Ash.Wear <amount> <item id>, Ash.UseItem <item id> (tests).
static FAutoConsoleCommandWithWorldAndArgs GAshWearCmd(TEXT("Ash.Wear"), TEXT("Ash.Wear <amount> <item id>: damage an item"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		if (!W || A.Num() < 2) return;
		const FString Id = FString::Join(TArray<FString>(A.GetData() + 1, A.Num() - 1), TEXT(" "));
		AshWear::Damage(W->GetGameInstance(), Id, FCString::Atof(*A[0]));
		UE_LOG(LogAshWear, Display, TEXT("%s is at %.0f%%"), *Id, 100.f * AshWear::Condition(W->GetGameInstance(), Id));
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshUseItemCmd(TEXT("Ash.UseItem"), TEXT("Ash.UseItem <item id>: use it as a click in the inventory does"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		if (UAshInventorySubsystem* I = UAshInventorySubsystem::Get(W); I && A.Num()) I->UseItem(FString::Join(A, TEXT(" ")));
	}));
