#include "AshWear.h"
#include "AshTone.h"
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
	const UAshReferenceState* State = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
	const float* Lost = State ? State->ItemWear.Find(ItemId.ToLower()) : nullptr;
	if (!Lost) return 1.f;
	const int32 Max = MaxCondition(WearItem(GI, ItemId));
	return Max > 0 ? FMath::Clamp(1.f - *Lost / Max, 0.f, 1.f) : 1.f;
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

bool AshWear::Repair(UGameInstance* GI, const FString& HammerId, const FString& Target)
{
	UAshReferenceState* State = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
	UAshInventorySubsystem* Inv = GI ? GI->GetSubsystem<UAshInventorySubsystem>() : nullptr;
	UAshCharacterSubsystem* Ch = GI ? GI->GetSubsystem<UAshCharacterSubsystem>() : nullptr;
	const ash::esm::BaseObject* Hammer = WearItem(GI, HammerId);
	if (!State || !Inv || !Ch || !Hammer || !Hammer->item) return false;
	FString Worst;
	float WorstCondition = 1.f;
	for (const ash::items::ItemStack& S : Inv->PlayerInventory().stacks())
	{
		const FString Id = UTF8_TO_TCHAR(S.id.c_str());
		if (const float C = Condition(GI, Id); C < WorstCondition && (Target.IsEmpty() || Id.Equals(Target, ESearchCase::IgnoreCase))) { Worst = Id; WorstCondition = C; }
	}
	if (Worst.IsEmpty()) { WearSay(GI, TEXT("Nothing needs repair.")); return false; }
	float& Lost = State->ItemWear.FindOrAdd(Worst.ToLower());
	Lost = FMath::Max(0.f, Lost - Hammer->item->quality * (10.f + Ch->Pc().skills[kArmorer]));
	const FString Name = Inv->DisplayName(Worst);
	if (Lost <= 0.f) State->ItemWear.Remove(Worst.ToLower());
	WearSay(GI, FString::Printf(TEXT("You repair the %s: %d%%."), *Name, FMath::RoundToInt(100.f * Condition(GI, Worst))));
	AshTone::PlayAlways(GI, TEXT("Repair"));
	Ch->Practice(kArmorer, 0);
	// One use of the hammer; the last breaks it.
	int32& Used = State->ToolWear.FindOrAdd(HammerId.ToLower());
	if (Hammer->item->uses > 0 && ++Used >= Hammer->item->uses)
	{
		Used = 0;
		Inv->PlayerInventory().remove(TCHAR_TO_UTF8(*HammerId.ToLower()), 1);
		WearSay(GI, TEXT("Your repair tool has broken."));
	}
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
