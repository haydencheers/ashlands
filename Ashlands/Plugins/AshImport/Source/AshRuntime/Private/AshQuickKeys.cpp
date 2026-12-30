#include "AshQuickKeys.h"
#include "AshInventory.h"
#include "AshMagic.h"
#include "AshMessages.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "ash/esm/WorldDatabase.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshQuick, Log, All);

namespace
{
FString QuickName(UGameInstance* GI, const FString& What)
{
	FString Id = What;
	if (Id.RemoveFromStart(TEXT("spell:")))
	{
		const UAshScriptSubsystem* Sc = GI->GetSubsystem<UAshScriptSubsystem>();
		const ash::esm::SpellData* Sp = Sc && Sc->World() ? Sc->World()->findSpell(TCHAR_TO_UTF8(*Id)) : nullptr;
		return Sp && !Sp->name.empty() ? FString(UTF8_TO_TCHAR(Sp->name.c_str())) : Id;
	}
	Id.RemoveFromStart(TEXT("item:"));
	const UAshInventorySubsystem* Inv = GI->GetSubsystem<UAshInventorySubsystem>();
	return Inv ? Inv->DisplayName(Id) : Id;
}

void QuickSay(UGameInstance* GI, const FString& Text)
{
	UE_LOG(LogAshQuick, Display, TEXT("%s"), *Text);
	if (UAshMessageSubsystem* M = GI->GetSubsystem<UAshMessageSubsystem>()) M->Show(Text);
}
// What was in hand before the last change, of weapons and of spells alike. Not saved.
struct FQuickBefore { FString What; };
TMap<TWeakObjectPtr<UGameInstance>, FQuickBefore> QuickBefore;
}  // namespace
static void UseThing(UGameInstance* GI, const FString& What);

void AshQuickKeys::Bind(UGameInstance* GI, int32 Number, const FString& What)
{
	UAshReferenceState* State = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
	if (!State || Number < 1 || Number > 9 || What.StartsWith(TEXT("forget:"))) return;  // that row is no spell
	// One key per thing.
	for (auto It = State->QuickKeys.CreateIterator(); It; ++It)
		if (It->Value == What) It.RemoveCurrent();
	State->QuickKeys.Add(Number, What);
	QuickSay(GI, FString::Printf(TEXT("%s is on key %d."), *QuickName(GI, What), Number));
}

int32 AshQuickKeys::NumberOf(const UGameInstance* GI, const FString& Id)
{
	if (const UAshReferenceState* State = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr)
		for (const auto& [Number, What] : State->QuickKeys)
			if (What.Equals(Id, ESearchCase::IgnoreCase) || What.Equals(TEXT("item:") + Id, ESearchCase::IgnoreCase)) return Number;
	return 0;
}

void AshQuickKeys::Toggle(UGameInstance* GI, const FString& What)
{
	UAshReferenceState* State = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
	if (!State) return;
	if (const int32 Had = NumberOf(GI, What))
	{
		State->QuickKeys.Remove(Had);
		QuickSay(GI, FString::Printf(TEXT("%s is no favourite any more."), *QuickName(GI, What)));
		return;
	}
	for (int32 N = 1; N <= 9; ++N) if (!State->QuickKeys.Contains(N)) { Bind(GI, N, What); return; }
	QuickSay(GI, TEXT("All nine places are taken. Hold LT over it to choose which it takes, or press a number."));
}

FString AshQuickKeys::NameOf(UGameInstance* GI, const FString& What) { return GI ? QuickName(GI, What) : What; }

void AshQuickKeys::Use(UGameInstance* GI, int32 Number)
{
	const UAshReferenceState* State = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
	if (const FString* What = State ? State->QuickKeys.Find(Number) : nullptr) UseThing(GI, FString(*What));
}

void AshQuickKeys::Back(UGameInstance* GI)
{
	if (!GI) return;
	const FQuickBefore& B = QuickBefore.FindOrAdd(GI);
	if (B.What.IsEmpty()) { QuickSay(GI, TEXT("Nothing to go back to yet.")); return; }
	UseThing(GI, FString(B.What));
}

static void UseThing(UGameInstance* GI, const FString& What_)
{
	const FString* What = &What_;
	const UAshReferenceState* State = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
	const UAshScriptSubsystem* Sc = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	UAshInventorySubsystem* Inv = GI ? GI->GetSubsystem<UAshInventorySubsystem>() : nullptr;
	UAshMagicSubsystem* Mg = GI ? GI->GetSubsystem<UAshMagicSubsystem>() : nullptr;
	if (!State || !Sc || Sc->IsMenuMode() || !Inv || !Mg) return;
	FString Id = *What;
	const FString Spell = Mg->GetSelected(), Weapon = Inv->EquippedWeapon();
	const auto Remember = [GI](const FString& Was, const FString& Now) { if (!Was.IsEmpty() && !Was.Equals(Now, ESearchCase::IgnoreCase)) QuickBefore.FindOrAdd(GI).What = Was; };
	if (Id.RemoveFromStart(TEXT("spell:")))
	{
		if (!Mg->Knows(Id)) return;
		Mg->Select(Id);
		Remember(Spell.IsEmpty() || Spell.StartsWith(TEXT("item:")) ? Spell : TEXT("spell:") + Spell, *What);
		QuickSay(GI, FString::Printf(TEXT("%s ready."), *QuickName(GI, *What)));
		return;
	}
	const bool bCast = Id.RemoveFromStart(TEXT("item:"));
	if (Inv->PlayerInventory().count(TCHAR_TO_UTF8(*Id.ToLower())) <= 0)
	{
		QuickSay(GI, FString::Printf(TEXT("You have no %s."), *QuickName(GI, *What)));
		return;
	}
	if (bCast)
	{
		Mg->Select(*What);
		Remember(Spell.IsEmpty() || Spell.StartsWith(TEXT("item:")) ? Spell : TEXT("spell:") + Spell, *What);
		QuickSay(GI, FString::Printf(TEXT("%s ready."), *QuickName(GI, *What)));
	}
	else if (!Inv->IsEquipped(Id) && Inv->UseItem(Id))  // pressing again leaves it worn
	{
		if (Inv->EquippedWeapon().Equals(Id, ESearchCase::IgnoreCase)) Remember(Weapon, Id);
		QuickSay(GI, QuickName(GI, *What));
	}
}

static FAutoConsoleCommandWithWorldAndArgs GAshQuickCmd(TEXT("Ash.Quick"), TEXT("Ash.Quick <1-9> [item id | spell:<spell id> | item:<item id>]: use a quick key, or put a thing, a spell or a thing's magic on it"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		if (!W || A.IsEmpty()) return;
		if (A.Num() > 1) AshQuickKeys::Bind(W->GetGameInstance(), FCString::Atoi(*A[0]), FString::Join(TArray<FString>(A.GetData() + 1, A.Num() - 1), TEXT(" ")));
		else AshQuickKeys::Use(W->GetGameInstance(), FCString::Atoi(*A[0]));
	}));
