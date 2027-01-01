#include "AshHandy.h"
#include "AshCharacter.h"
#include "AshData.h"
#include "AshGamepad.h"
#include "AshInventory.h"
#include "AshMagic.h"
#include "AshMessages.h"
#include "AshPlayer.h"
#include "AshScripts.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "ash/combat/Combat.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/items/Items.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshHandy, Log, All);

namespace
{
bool GHidden = false;

void HandySay(UGameInstance* GI, const FString& Text) { if (UAshMessageSubsystem* M = GI->GetSubsystem<UAshMessageSubsystem>()) M->Show(Text); }
bool HandyFree(const UGameInstance* GI)
{
	const UAshScriptSubsystem* Sc = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	return Sc && !Sc->IsMenuMode();
}
using FHandy = TPair<FString, FString>;  // name, id
void HandySort(TArray<FHandy>& A) { A.Sort([](const FHandy& X, const FHandy& Y) { const int32 C = X.Key.Compare(Y.Key, ESearchCase::IgnoreCase); return C ? C < 0 : X.Value < Y.Value; }); }
int32 HandyNext(const TArray<FHandy>& All, const FString& Now, int32 By)
{
	const int32 At = All.IndexOfByPredicate([&](const FHandy& H) { return H.Value.Equals(Now, ESearchCase::IgnoreCase); });
	return At == INDEX_NONE ? (By > 0 ? 0 : All.Num() - 1) : (At + By + All.Num()) % All.Num();
}
}  // namespace

FString AshHandy::NextWeapon(UGameInstance* GI, int32 By)
{
	UAshInventorySubsystem* Inv = GI ? GI->GetSubsystem<UAshInventorySubsystem>() : nullptr;
	const UAshScriptSubsystem* Sc = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	const UAshCharacterSubsystem* Ch = GI ? GI->GetSubsystem<UAshCharacterSubsystem>() : nullptr;
	if (!Inv || !HandyFree(GI) || !Sc->World() || (Ch && !Ch->Controls.bInventoryMenu)) return FString();
	TArray<FHandy> All;
	for (const ash::items::ItemStack& S : Inv->PlayerInventory().stacks())
		if (const ash::esm::BaseObject* B = Sc->World()->findItem(S.id); B && B->weapon && B->weapon->type < 12)  // arrows and bolts are no weapons by themselves
			All.Emplace(Inv->DisplayName(UTF8_TO_TCHAR(S.id.c_str())), UTF8_TO_TCHAR(S.id.c_str()));
	if (All.IsEmpty()) { HandySay(GI, TEXT("You have no weapon.")); return FString(); }
	HandySort(All);
	const FHandy To = All[HandyNext(All, Inv->EquippedWeapon(), By)];
	if (!Inv->IsEquipped(To.Value)) Inv->UseItem(To.Value);
	HandySay(GI, To.Key);
	return To.Value;
}

FString AshHandy::NextSpell(UGameInstance* GI, int32 By)
{
	UAshMagicSubsystem* Mg = GI ? GI->GetSubsystem<UAshMagicSubsystem>() : nullptr;
	const UAshInventorySubsystem* Inv = GI ? GI->GetSubsystem<UAshInventorySubsystem>() : nullptr;
	const UAshScriptSubsystem* Sc = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	const UAshCharacterSubsystem* Ch = GI ? GI->GetSubsystem<UAshCharacterSubsystem>() : nullptr;
	if (!Mg || !Inv || !HandyFree(GI) || !Sc->World() || (Ch && !Ch->Controls.bMagicMenu)) return FString();
	TArray<FHandy> All, Things;
	for (const FString& Id : Mg->KnownSpells())
		if (const ash::esm::SpellData* Sp = Sc->World()->findSpell(TCHAR_TO_UTF8(*Id)); Sp && (Sp->type == ash::magic::kSpell || Sp->type == ash::magic::kPower))
			All.Emplace(Sp->name.empty() ? Id : FString(UTF8_TO_TCHAR(Sp->name.c_str())), Id);
	for (const FString& Id : Mg->CastableItems()) Things.Emplace(Inv->DisplayName(Id), TEXT("item:") + Id.ToLower());
	HandySort(All);
	HandySort(Things);
	All.Append(Things);
	if (All.IsEmpty()) { HandySay(GI, TEXT("You know no spell.")); return FString(); }
	const FHandy To = All[HandyNext(All, Mg->GetSelected(), By)];
	Mg->Select(To.Value);
	HandySay(GI, FString::Printf(TEXT("%s ready."), *To.Key));
	return To.Value;
}

bool AshHandy::DisplayHidden() { return GHidden; }
void AshHandy::ToggleDisplay(UGameInstance* GI)
{
	GHidden = !GHidden;
	if (!GHidden && GI) HandySay(GI, TEXT("The display is back."));
	UE_LOG(LogAshHandy, Display, TEXT("Display %s"), GHidden ? TEXT("hidden") : TEXT("shown"));
}

FString AshHandy::PictureDir()
{
	FString Test;  // a test run leaves the player's folders alone
	if (FParse::Value(FCommandLine::Get(), TEXT("AshSaves="), Test)) return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Pictures"));
	return FPaths::Combine(FPlatformProcess::UserDir(), TEXT("Ashlands"));
}

void AshHandy::TakePicture(UGameInstance* GI)
{
	if (!GI) return;
	if (!FApp::CanEverRender()) { HandySay(GI, TEXT("There is no picture to take.")); return; }
	const FString Dir = PictureDir();
	if (!IFileManager::Get().MakeDirectory(*Dir, true)) { HandySay(GI, FString::Printf(TEXT("The picture could not be kept: %s cannot be written to."), *Dir)); return; }
	const FString File = Dir / FString::Printf(TEXT("Ashlands %s.png"), *FDateTime::Now().ToString(TEXT("%Y-%m-%d %H-%M-%S-%s")));
	// Told once it is there, or the words would be in it.
	TSharedRef<FDelegateHandle> Handle = MakeShared<FDelegateHandle>();
	*Handle = FScreenshotRequest::OnScreenshotRequestProcessed().AddLambda([Weak = TWeakObjectPtr<UGameInstance>(GI), Handle, File]()
	{
		const FDelegateHandle Mine = *Handle;  // what follows takes this function away
		const FString Kept = File;
		if (Weak.IsValid()) HandySay(Weak.Get(), FString::Printf(TEXT("Picture kept: %s"), *Kept));
		UE_LOG(LogAshHandy, Display, TEXT("Picture: %s"), *Kept);
		FScreenshotRequest::OnScreenshotRequestProcessed().Remove(Mine);
	});
	FScreenshotRequest::RequestScreenshot(File, /*bShowUI*/ true, /*bAddFilenameSuffix*/ false);
}

uint8 AshHandy::BestBlow(const ash::esm::BaseObject* Weapon)
{
	using ash::combat::AttackType;
	if (!Weapon || !Weapon->weapon) return uint8(AttackType::Chop);
	const auto& W = *Weapon->weapon;
	const int32 Chop = W.chop[0] + W.chop[1], Slash = W.slash[0] + W.slash[1], Thrust = W.thrust[0] + W.thrust[1];
	return uint8(Chop >= Slash && Chop >= Thrust ? AttackType::Chop : Slash >= Thrust ? AttackType::Slash : AttackType::Thrust);
}

bool AshHandy::WithTrigger(APlayerController* PC, const FKey& Key)
{
	if (!PC || !AshPad::TriggerHeld()) return false;
	UGameInstance* GI = PC->GetGameInstance();
	AAshPlayerCharacter* P = Cast<AAshPlayerCharacter>(PC->GetPawn());
	if (Key == EKeys::Gamepad_DPad_Right || Key == EKeys::Gamepad_DPad_Left) NextWeapon(GI, Key == EKeys::Gamepad_DPad_Right ? 1 : -1);
	else if (Key == EKeys::Gamepad_DPad_Up || Key == EKeys::Gamepad_DPad_Down) NextSpell(GI, Key == EKeys::Gamepad_DPad_Down ? 1 : -1);
	else if (Key == EKeys::Gamepad_Special_Left) ToggleDisplay(GI);
	else if (Key == EKeys::Gamepad_Special_Right) TakePicture(GI);
	else if (Key == EKeys::Gamepad_LeftShoulder && P) P->QuickSave();
	else if (Key == EKeys::Gamepad_LeftThumbstick && P) P->ToggleAutoMove();
	else if (Key == EKeys::Gamepad_RightThumbstick && P) P->CallMount();
	else return false;
	return true;
}

static FAutoConsoleCommandWithWorldAndArgs GAshHandyCmd(TEXT("Ash.Handy"), TEXT("Ash.Handy <weapon|spell> [-1] | display | picture: the next (or previous) weapon or spell, hide or show the display, keep a picture"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
		if (!GI || A.IsEmpty()) return;
		const int32 By = A.Num() > 1 && FCString::Atoi(*A[1]) < 0 ? -1 : 1;
		if (A[0] == TEXT("weapon")) AshHandy::NextWeapon(GI, By);
		else if (A[0] == TEXT("spell")) AshHandy::NextSpell(GI, By);
		else if (A[0] == TEXT("display")) AshHandy::ToggleDisplay(GI);
		else if (A[0] == TEXT("picture")) AshHandy::TakePicture(GI);
	}));
