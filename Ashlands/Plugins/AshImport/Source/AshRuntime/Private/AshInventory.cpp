#include "AshInventory.h"
#include "AshRide.h"
#include "AshActors.h"
#include "AshBag.h"
#include "AshPortrait.h"
#include "AshHandy.h"
#include "AshOptions.h"
#include "AshCombatComponent.h"
#include "AshCompanions.h"
#include "ash/magic/Magic.h"
#include "AshWerewolf.h"
#include "AshSky.h"
#include "UObject/UObjectIterator.h"
#include "ash/script/Vm.h"
#include "AshGamepad.h"
#include "AshTone.h"
#include "AshWear.h"
#include "AshServices.h"
#include "AshQuickKeys.h"
#include "AshLocks.h"
#include "AshLua.h"
#include "AshHold.h"
#include "AshQuests.h"
#include "AshPick.h"
#include "AshPerks.h"
#include "ash/character/Character.h"
#include "ash/combat/Crime.h"
#include "AshCharacter.h"
#include "AshCombat.h"
#include "ash/combat/Combat.h"
#include "AshMagic.h"

#include "AshInventoryWindow.h"
#include "AshCount.h"
#include "AshDialogue.h"
#include "AshDoors.h"
#include "AshMessages.h"
#include "AshReference.h"
#include "Internationalization/Regex.h"
#include "AshScripts.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/Crc.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/esm/WorldRecords.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshInventory, Log, All);

namespace
{
std::string InvUtf8(const FString& S) { return std::string(TCHAR_TO_UTF8(*S)); }
FString InvFromUtf8(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
constexpr uint32_t kLightCanCarry = 0x2;  // LHDT flags (I: public modding knowledge; torches and lanterns set it)
}

UAshInventorySubsystem* UAshInventorySubsystem::Get(const UObject* WorldContext)
{
	const UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UAshInventorySubsystem>() : nullptr;
}

const ash::esm::WorldDatabase* UAshInventorySubsystem::Db() const
{
	const UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	return S ? S->World() : nullptr;
}

const ash::esm::BaseObject* UAshInventorySubsystem::ItemRecord(const FString& Id) const
{
	const ash::esm::WorldDatabase* D = Db();
	return D ? D->findBase(InvUtf8(Id)) : nullptr;
}

FString UAshInventorySubsystem::DisplayName(const FString& Id) const
{
	if (Id == TEXT("gold_001")) return TEXT("Gold");
	const ash::esm::BaseObject* B = ItemRecord(Id);
	return B && !B->name.empty() ? InvFromUtf8(B->name) : Id;
}

// The same for one who is not here, by key: "cell#number#id".
ash::items::Inventory& UAshInventorySubsystem::HolderByKey(const FString& Key)
{
	if (ash::items::Inventory* Found = Holders.Find(Key)) return *Found;
	ash::items::Inventory Contents;
	FString Rest, Id;
	if (const ash::esm::WorldDatabase* D = Db(); D && Key.Split(TEXT("#"), &Rest, &Id, ESearchCase::CaseSensitive, ESearchDir::FromEnd))
		if (const ash::esm::BaseObject* B = D->findBase(InvUtf8(Id)))
		{
			ash::items::Rng Rng(FCrc::StrCrc32(*Key));
			Contents = ash::items::buildInventory(*D, *B, PlayerLevel, Rng);
		}
	return Holders.Add(Key, MoveTemp(Contents));
}

ash::items::Inventory& UAshInventorySubsystem::InventoryOf(const UAshReferenceComponent* Holder)
{
	if (!Holder) return Player;
	const FString Key = Holder->Key();
	if (ash::items::Inventory* Found = Holders.Find(Key)) return *Found;
	ash::items::Inventory Contents;
	if (const ash::esm::WorldDatabase* D = Db())
		if (const ash::esm::BaseObject* B = D->findBase(InvUtf8(Holder->BaseId.ToString())))
		{
			// The same roll every time for this reference; one that has grown again rolls afresh.
			uint32 Seed = FCrc::StrCrc32(*Key);
			if (const UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>(); State && B->container)
				if (const float* Since = State->DiedAt.Find(Key)) Seed += uint32(*Since);
			ash::items::Rng Rng(Seed);
			Contents = ash::items::buildInventory(*D, *B, PlayerLevel, Rng);
		}
	return Holders.Add(Key, MoveTemp(Contents));
}

bool UAshInventorySubsystem::IsItem(const UAshReferenceComponent* R) const
{
	const ash::esm::BaseObject* B = R ? ItemRecord(R->BaseId.ToString()) : nullptr;
	if (!B || !ash::esm::isItemType(B->type)) return false;
	if (B->type == ash::esm::BaseType::Light) return B->light && (B->light->flags & kLightCanCarry);
	return true;
}

bool UAshInventorySubsystem::IsContainer(const UAshReferenceComponent* R) const
{
	const ash::esm::BaseObject* B = R ? ItemRecord(R->BaseId.ToString()) : nullptr;
	return B && B->type == ash::esm::BaseType::Container;
}

FString UAshInventorySubsystem::TheftOwner(const UAshReferenceComponent* R) const
{
	if (!R) return FString();
	const UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (S && !R->OwnerGlobal.IsNone())
	{
		const auto It = S->GlobalValues().find(InvUtf8(R->OwnerGlobal.ToString().ToLower()));
		if (It != S->GlobalValues().end() && It->second != 0) return FString();  // a bed that has been rented, say
	}
	if (!R->Owner.IsNone()) return R->Owner == FName(TEXT("player")) ? FString() : R->Owner.ToString().ToLower();
	if (R->Faction.IsNone()) return FString();
	const UAshDialogueSubsystem* D = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>();
	const FString Faction = R->Faction.ToString().ToLower();
	return D && D->FactionRank(Faction) >= R->FactionRank ? FString() : Faction;
}

void UAshInventorySubsystem::Stolen(const FString& Id, int32 Count, const FString& Whose)
{
	int32 Value = 0;
	if (const int32 Coins = ash::items::goldDenomination(InvUtf8(Id))) Value = Coins;
	else if (const ash::esm::BaseObject* B = ItemRecord(Id))
		Value = B->item ? B->item->value : B->light ? B->light->value : 0;
	if (UAshCombatSubsystem* C = UAshCombatSubsystem::Get(GetGameInstance()->GetWorld()))
		C->CommitCrime(uint8(ash::combat::Crime::Theft), nullptr, Value * Count, Whose);
}

static FAutoConsoleCommandWithWorldAndArgs GAshTheftCmd(TEXT("Ash.Theft"), TEXT("Ash.Theft <item> [count] [owner]: as if that had been taken from its owner just now (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		UAshInventorySubsystem* I = UAshInventorySubsystem::Get(W);
		if (I && Args.Num()) I->Stolen(Args[0], Args.Num() > 1 ? FCString::Atoi(*Args[1]) : 1, Args.Num() > 2 ? FString::Join(TArrayView<const FString>(Args).RightChop(2), TEXT(" ")) : FString());
	}));

bool UAshInventorySubsystem::PickUp(UAshReferenceComponent* R, bool bBought)
{
	if (!IsItem(R) || R->IsDisabled()) return false;
	if (!bBought) if (UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>()) Mg->Reveal();
	const FString Id = R->BaseId.ToString();
	ash::items::StackState State;
	if (!bBought) State.owner = InvUtf8(TheftOwner(R));
	if (UAshReferenceState* Kept = GetGameInstance()->GetSubsystem<UAshReferenceState>())
		if (FString Soul; Kept->ItemSoul.RemoveAndCopyValue(Id.ToLower(), Soul)) State.soul = InvUtf8(Soul);
	Player.add(InvUtf8(Id), R->Count, State);
	if (!bBought) AshTone::Item(GetGameInstance(), Id, true);
	R->SetDisabled(true);
	if (!State.owner.empty()) Stolen(Id, R->Count, InvFromUtf8(State.owner));
	// A scripted item keeps running from the inventory (while its reference is loaded), and the engine tells it it
	// arrived through its OnPCAdd variable (I: public scripting knowledge; scripts reset it themselves).
	if (!R->Script.IsNone())
	{
		Carried.Add(R->Key());
		if (UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>())
			S->CarriedLocals(Id, R);
	}
	UE_LOG(LogAshInventory, Display, TEXT("Picked up %s (%s); now %d"), *DisplayName(Id), *Id, Player.count(InvUtf8(Id)));
	if (bBought) return true;
	if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>())
		M->Show(FString::Printf(TEXT("%s added"), *DisplayName(ash::items::goldDenomination(InvUtf8(Id)) ? FString(TEXT("gold_001")) : Id)));
	if (Window.IsValid()) Refresh();
	return true;
}

bool UAshInventorySubsystem::IsPlant(const UAshReferenceComponent* R) const
{
	const ash::esm::BaseObject* B = R ? ItemRecord(R->BaseId.ToString()) : nullptr;
	// One of the pods of the bittergreen is not marked as a plant in the data, stands within the others and opened as a chest does.
	return B && B->container && ((B->container->flags & ash::esm::kContainerOrganic) || R->BaseId.ToString().StartsWith(TEXT("flora_bittergreen"), ESearchCase::IgnoreCase));
}

bool UAshInventorySubsystem::HoldsSomething(const UAshReferenceComponent* R)
{
	Refill(R);
	return !InventoryOf(R).empty();
}

// Containers that respawn fill again: plants some days after they were emptied (a remaster rule), the rest some
// months after they were first gone through (I: the original's four).
void UAshInventorySubsystem::Refill(const UAshReferenceComponent* R)
{
	UAshReferenceState* State = R ? GetGameInstance()->GetSubsystem<UAshReferenceState>() : nullptr;
	const UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>();
	const ash::esm::BaseObject* B = R ? ItemRecord(R->BaseId.ToString()) : nullptr;
	if (!State || !Clock || !B || !B->container || !(B->container->flags & ash::esm::kContainerRespawns)) return;
	const bool bPlant = IsPlant(R);
	if (bPlant && !InventoryOf(R).empty()) return;
	// Kept with the death times: a container's key is never an actor's.
	const FString Key = R->Key();
	const float Now = Clock->GetDay() * 24.f + Clock->GetHour();
	float* Since = State->DiedAt.Find(Key);
	if (!Since) { State->DiedAt.Add(Key, Now); return; }
	if (Now - *Since < (bPlant ? 3.f : 120.f) * 24.f) return;
	*Since = Now;
	Holders.Remove(Key);
	UE_LOG(LogAshInventory, Display, TEXT("Refilled %s: %d stacks"), *Key, int32(InventoryOf(R).stacks().size()));  // rolled again, by the time it grew
	if (bPlant) State->DiedAt.Remove(Key);      // timed again from when it is next emptied
}

void UAshInventorySubsystem::Harvest(UAshReferenceComponent* R)
{
	UAshReferenceState* State = R ? GetGameInstance()->GetSubsystem<UAshReferenceState>() : nullptr;
	if (!State) return;
	const int32* Now = State->Locks.Find(R->Key());
	if ((Now ? *Now : R->LockLevel) > 0 || !R->TrapSpell.IsEmpty()) { OpenContainer(R); return; }  // the window's way
	CloseWindow();
	Refill(R);
	bPickpocket = false;
	OpenHolder = R;
	TArray<FString> Ids, Names;
	for (const ash::items::ItemStack& S : InventoryOf(R).stacks()) Ids.AddUnique(InvFromUtf8(S.id));
	for (const FString& Id : Ids)
	{
		Names.Add(DisplayName(Id));
		if (IsPlant(R) && AshPerks::Has(GetGameInstance(), AshPerks::Alchemy, 25))
			if (const int32 Had = InventoryOf(R).count(InvUtf8(Id)); Had > 0) PlayerInventory().add(InvUtf8(Id), Had);
		Move(true, Id);
	}
	OpenHolder.Reset();
	if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>())
		M->Show(Names.Num() ? FString::Printf(TEXT("%s added"), *FString::Join(Names, TEXT(", "))) : FString(TEXT("There is nothing there.")));
}

static ash::script::Locals* Hired(const UAshInventorySubsystem* Inv, UAshReferenceComponent* R, ash::script::LocalSlot& Profit);
// Whether it opens and shuts with the sound of a chest: chests and what is made of boards. Sacks, urns and bodies do not (I).
bool UAshInventorySubsystem::HasLid(const UAshReferenceComponent* R) const
{
	const ash::esm::BaseObject* B = R ? ItemRecord(R->BaseId.ToString()) : nullptr;
	if (!B || !B->container) return false;
	const FString Model = InvFromUtf8(B->model).ToLower();
	for (const TCHAR* Word : {TEXT("chest"), TEXT("crate"), TEXT("barrel"), TEXT("closet"), TEXT("cupboard"), TEXT("drawers"), TEXT("desk"), TEXT("table"), TEXT("hutch")})
		if (Model.Contains(Word)) return true;
	return false;
}

void UAshInventorySubsystem::OpenContainer(UAshReferenceComponent* R)
{
	CloseWindow();
	// A locked container stays shut until a key or a pick opens it; a trapped one bites first.
	if (R)
		if (UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>())
		{
			const int32* Now = State->Locks.Find(R->Key());
			if (const int32 Level = Now ? *Now : R->LockLevel; Level > 0)
			{
				const AshLocks::EResult Got = AshLocks::TryUnlock(this->GetGameInstance()->GetFirstLocalPlayerController(), Level, R->KeyId, !TheftOwner(R).IsEmpty(), R, [GI = GetGameInstance(), Key = R->Key()]()
				{
					if (UAshReferenceState* St = GI->GetSubsystem<UAshReferenceState>()) St->Locks.Add(Key, 0);
					AshTone::Play(GI, TEXT("Open Lock"));
				});
				if (Got == AshLocks::EResult::Begun) return;
				const bool bOpened = Got == AshLocks::EResult::Yes;
				if (bOpened) State->Locks.Add(R->Key(), 0);
				AshTone::Play(GetGameInstance(), bOpened ? TEXT("Open Lock") : TEXT("LockedChest"));
				return;
			}
			if (AshLocks::SpringTrap(GetGameInstance()->GetFirstLocalPlayerController(), R, R->TrapSpell)) return;  // a probe has cleared it: the next press opens
		}
	Refill(R);
	bPickpocket = false;
	OpenHolder = R;
	OpenHolderName = R ? DisplayName(R->BaseId.ToString()) : FString();
	if (R && OpenHolderName.IsEmpty()) OpenHolderName = TEXT("Container");
	if (!GEngine || !GEngine->GameViewport) return;
	const UAshCombatComponent* Fighter = R && R->GetOwner() ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
	bBody = Fighter && Fighter->IsDead();
	if (!PortraitPicture && FApp::CanEverRender())
	{
		PortraitPicture = NewObject<UTextureRenderTarget2D>(this);
		PortraitPicture->RenderTargetFormat = RTF_RGBA8;
		PortraitPicture->TargetGamma = 2.2f;
		PortraitPicture->ClearColor = FLinearColor::Black;
		PortraitPicture->InitAutoFormat(AAshPortrait::Width, AAshPortrait::Height);
		PortraitBrush = MakeShared<FSlateBrush>();
		PortraitBrush->SetResourceObject(PortraitPicture);
		PortraitBrush->ImageSize = FVector2D(AAshPortrait::Width / 2, AAshPortrait::Height / 2);
	}
	Portrait = R ? nullptr : AAshPortrait::Make(GetWorld(), PortraitPicture);
	TAttribute<FText> Note;
	if (AshRide::IsMine(R))
		Note = TAttribute<FText>::CreateLambda([Weak = TWeakObjectPtr<UAshReferenceComponent>(R)]() { return FText::FromString(FString::Printf(TEXT("Carries %.0f of %.0f"), AshRide::Carries(Weak.Get()), AshRide::Room(Weak.Get()))); });
	if (ash::script::LocalSlot Slot; Hired(this, R, Slot))
		Note = TAttribute<FText>::CreateLambda([this, Weak = TWeakObjectPtr<UAshReferenceComponent>(R)]()
		{
			ash::script::LocalSlot Profit;
			const ash::script::Locals* L = Hired(this, Weak.Get(), Profit);
			return L && Db() ? FText::FromString(FString::Printf(TEXT("%s: %.0f"), *InvFromUtf8(Db()->gameString("sProfitValue", "Profit")), L->get(Profit))) : FText();
		});
	TSharedRef<SAshBagWindow> W = SNew(SAshBagWindow)
		.Game(GetGameInstance())
		.Portrait(Portrait.IsValid() ? PortraitBrush : nullptr)
		.OnTurn(SAshBagWindow::FOnTurn::CreateLambda([this](float By) { if (Portrait.IsValid()) Portrait->Turn(By); }))
		.ContainerName(OpenHolderName)
		.ContainerNote(Note)
		.OnDrop(SAshBagWindow::FOnDrop::CreateLambda([this](const FString& Id, bool bAll) { if (bAll) DropFromPlayer(Id, true); else AskDrop(Id); }))
		.OnBind(SAshBagWindow::FOnBind::CreateLambda([this](int32 Number, const FString& Id) { AshQuickKeys::Bind(GetGameInstance(), Number, Id); }))
		.OnFavourite(SAshBagWindow::FOnRow::CreateLambda([this](const FString& Id) { AshQuickKeys::Toggle(GetGameInstance(), Id); Refresh(); }))
		.OnTake(SAshBagWindow::FOnRow::CreateLambda([this](const FString& Id) { AskMove(true, Id); }))
		.OnGive(SAshBagWindow::FOnRow::CreateLambda([this](const FString& Id) { if (OpenHolder.IsValid()) AskMove(false, Id); else { UseItem(Id); Refresh(); } }))
		.OnTakeAll(FSimpleDelegate::CreateUObject(this, &UAshInventorySubsystem::TakeAll))
		.Corpse(bBody)
		.OnDispose(FSimpleDelegate::CreateLambda([this]()
		{
			UAshReferenceComponent* Body = OpenHolder.Get();
			CloseWindow();
			if (Body) Body->SetDisabled(true);
		}))
		.OnClose(FSimpleDelegate::CreateUObject(this, &UAshInventorySubsystem::CloseWindow));
	Window = W;
	if (HasLid(R)) AshTone::Play(GetGameInstance(), TEXT("chest open"));
	GEngine->GameViewport->AddViewportWidgetContent(W, 72);
	AshPad::Menu(W, 72, R ? TEXT("A: move    X: take all    Y: drop    RT: compare    LB / RB: kind    Left stick click: pictures    Right stick click: sort    Hold LT: quick wheel    B: close")
		: TEXT("A: use or wear    X: drop    Y: favourite    RT: compare    LB / RB: kind    Left stick click: pictures    Right stick: turn, click to sort    Hold LT: quick wheel    B: close"));
	if (APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController())
	{
		PC->SetShowMouseCursor(true);
		FInputModeUIOnly Mode;
		Mode.SetWidgetToFocus(W);
		PC->SetInputMode(Mode);
	}
	FSlateApplication::Get().SetKeyboardFocus(W);
	Refresh();
	UE_LOG(LogAshInventory, Display, TEXT("Opened %s: %d stacks"), R ? *OpenHolderName : TEXT("inventory"), R ? int32(InventoryOf(R).stacks().size()) : int32(Player.stacks().size()));
}

// A hired companion keeps count of what they have gained or lost by sharing, in the script variable minimumProfit; the script makes them quit when
// it is below nothing.
static ash::script::Locals* Hired(const UAshInventorySubsystem* Inv, UAshReferenceComponent* R, ash::script::LocalSlot& Profit)
{
	UAshScriptSubsystem* S = Inv->GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	const UAshCombatComponent* C = R && R->GetOwner() ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
	ash::script::Locals* L = S && C && !C->IsDead() ? S->LocalsFor(R) : nullptr;
	ash::script::LocalSlot With;
	return L && L->find("companion", With) && L->get(With) == 1.0 && L->find("minimumprofit", Profit) ? L : nullptr;
}

void UAshInventorySubsystem::ToggleInventory()
{
	if (Window.IsValid()) CloseWindow();
	else if (!AshWerewolf::Refuses(GetGameInstance())) OpenContainer(nullptr);
}

void UAshInventorySubsystem::CloseWindow()
{
	if (Window.IsValid()) AshCount::Close();
	if (BookWindow.IsValid() && GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(BookWindow.ToSharedRef());
	const bool bHadBook = BookWindow.IsValid();
	BookWindow.Reset();
	OpenBookRef.Reset();
	if (bHadBook) AshTone::Play(GetGameInstance(), TEXT("book close"));
	if (Window.IsValid() && HasLid(OpenHolder.Get())) AshTone::Play(GetGameInstance(), TEXT("chest close"));
	if (bHadBook && !Window.IsValid())
		if (APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController()) { AshPad::Restore(PC->GetGameInstance()); }
	if (Window.IsValid() && GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(Window.ToSharedRef());
	const bool bWasOpen = Window.IsValid();
	if (bWasOpen) KnowAll();
	if (Portrait.IsValid()) Portrait->Destroy();
	Portrait.Reset();
	bBody = false;
	Window.Reset();
	const TWeakObjectPtr<UAshReferenceComponent> Left = OpenHolder;
	OpenHolder.Reset();
	if (bWasOpen)
		if (APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController())
		{
			AshPad::Restore(PC->GetGameInstance());
		}
	// A companion left poorer than when hired: one is warned, and may go back to sharing.
	ash::script::LocalSlot Profit;
	const ash::script::Locals* L = bWasOpen ? Hired(this, Left.Get(), Profit) : nullptr;
	UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>();
	if (const ash::esm::WorldDatabase* D = Db(); D && M && L && L->get(Profit) < 0.0)
	{
		auto Word = [D](const char* Key, const char* Else) { return InvFromUtf8(D->gameString(Key, Else)); };
		M->ShowWithCallback(Word("sCompanionWarningMessage", "Your companion is poorer than when hired, and will leave you."),
			{Word("sCompanionWarningButtonOne", "Let them go."), Word("sCompanionWarningButtonTwo", "Go back to sharing.")},
			[Weak = TWeakObjectPtr<UAshInventorySubsystem>(this), Left](int32 Button)
			{
				if (!Weak.IsValid() || !Left.IsValid()) return;
				if (Button == 1) Weak->OpenContainer(Left.Get());
				else AshCompanions::Quit(Left.Get());  // whether or not their own script sees to it
			});
	}
}

void UAshInventorySubsystem::AskMove(bool bToPlayer, const FString& Id)
{
	if (!OpenHolder.IsValid()) return;
	const int32 Have = (bToPlayer ? InventoryOf(OpenHolder.Get()) : Player).have(InvUtf8(Id));
	if (Have <= 1 || (bToPlayer && Id == TEXT("gold_001"))) { Move(bToPlayer, Id); return; }
	// The whole stack is offered, less the one in use.
	const int32 Start = !bToPlayer && InUse(Id) ? Have - 1 : Have;
	AshCount::Ask(GetGameInstance(), FString::Printf(TEXT("%s how many?  %s"), bToPlayer ? TEXT("Take") : TEXT("Put in"), *DisplayName(Id)), Have, Start, {},
		[Weak = TWeakObjectPtr<UAshInventorySubsystem>(this), bToPlayer, Id](int32 N) { if (Weak.IsValid()) Weak->Move(bToPlayer, Id, N); });
}

void UAshInventorySubsystem::AskDrop(const FString& Id)
{
	const int32 Have = Player.have(InvUtf8(Id));
	if (Have <= 1) { Drop(Id, Have); return; }
	// The script function that places them takes twenty at a time.
	AshCount::Ask(GetGameInstance(), FString::Printf(TEXT("Drop how many?  %s"), *DisplayName(Id)), FMath::Min(Have, 20), 1,
		[Have](int32) { return Have > 20 ? FString::Printf(TEXT("You have %d; up to twenty at a time."), Have) : FString(); },
		[Weak = TWeakObjectPtr<UAshInventorySubsystem>(this), Id](int32 N) { if (Weak.IsValid()) Weak->Drop(Id, N); });
}

void UAshInventorySubsystem::Move(bool bToPlayer, const FString& Id, int32 Most)
{
	if (!OpenHolder.IsValid()) return;
	if (UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>()) Mg->Reveal();
	ash::items::Inventory& From = bToPlayer ? InventoryOf(OpenHolder.Get()) : Player;
	ash::items::Inventory& To = bToPlayer ? Player : InventoryOf(OpenHolder.Get());
	// Each keeps its state (condition, charge, owner). In the order Inventory::remove takes them, so that what arrives is
	// what left: those without a state first, then the newest.
	const std::string Key = InvUtf8(Id);
	std::vector<ash::items::ItemStack> Moving;
	int32 Left = FMath::Min(Most, From.have(Key));
	for (int32 Pass = 0; Pass < 2; ++Pass)
		for (auto S = From.stacks().rbegin(); S != From.stacks().rend() && Left > 0; ++S)
		{
			if (S->id != Key || (S->state == ash::items::StackState{}) != (Pass == 0)) continue;
			Moving.push_back(*S);
			Moving.back().count = FMath::Min(S->count, Left);
			Left -= Moving.back().count;
		}
	// A container holds only so much, and plants are not for storing things in.
	if (!bToPlayer && !bPickpocket)
		if (const ash::esm::BaseObject* Box = ItemRecord(OpenHolder->BaseId.ToString()); Box && Box->container)
		{
			auto Weigh = [this](const std::string& Id) { const ash::esm::BaseObject* B = ItemRecord(InvFromUtf8(Id)); return B && B->item ? B->item->weight : B && B->light ? B->light->weight : 0.f; };
			float Weight = 0.f;
			for (const ash::items::ItemStack& S : To.stacks()) Weight += Weigh(S.id) * S.count;
			for (const ash::items::ItemStack& S : Moving) Weight += Weigh(S.id) * S.count;
			const bool bPlant = (Box->container->flags & ash::esm::kContainerOrganic) != 0;
			if (bPlant || Weight > Box->container->capacity)
			{
				if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>()) M->Show(bPlant ? TEXT("You cannot put things there.") : TEXT("It will not fit."));
				return;
			}
		}
	if (!bToPlayer && AshRide::IsMine(OpenHolder.Get()))
	{
		float Weight = AshRide::Carries(OpenHolder.Get());
		for (const ash::items::ItemStack& S : Moving) if (const ash::esm::BaseObject* B = ItemRecord(InvFromUtf8(S.id))) Weight += (B->item ? B->item->weight : B->light ? B->light->weight : 0.f) * S.count;
		if (Weight > AshRide::Room(OpenHolder.Get())) { if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>()) M->Show(TEXT("That is too much for it.")); return; }
	}
	if (bPickpocket)
	{
		if (!bToPlayer) return;  // nothing is slipped into pockets
		UAshReferenceComponent* Victim = OpenHolder.Get();
		const ash::esm::BaseObject* B = ItemRecord(Id);
		// What they wear and wield stays on them (I).
		if (B && (B->type == ash::esm::BaseType::Weapon || B->type == ash::esm::BaseType::Armor || B->type == ash::esm::BaseType::Clothing)) return;
		UAshCombatSubsystem* C = UAshCombatSubsystem::Get(GetGameInstance()->GetWorld());
		UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
		if (!C || !Ch || !Victim || !Victim->GetOwner()) return;
		int32 Count = 0;
		for (const ash::items::ItemStack& S : Moving) Count += S.count;
		const int32 Coins = ash::items::goldDenomination(Key);
		const int32 Value = Coins ? Coins * Count : (B && B->item ? B->item->value : 0) * Count;
		const float Weight = B && B->item ? B->item->weight * Count : 0.f;
		if (!C->CanPickPocket(Victim->GetOwner(), Value, Weight))
		{
			CloseWindow();
			C->CommitCrime(uint8(ash::combat::Crime::Pickpocket), Victim->GetOwner());
			if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>()) M->Show(TEXT("You were caught."));
			return;
		}
		C->PracticeSneak(1);
	}
	const FString Owner = bToPlayer ? (bPickpocket ? OpenHolder->BaseId.ToString().ToLower() : TheftOwner(OpenHolder.Get())) : FString();
	int32 Taken = 0;
	for (const ash::items::ItemStack& S : Moving)
	{
		ash::items::StackState State = S.state;
		if (!Owner.IsEmpty()) State.owner = InvUtf8(Owner);
		To.add(S.id, S.count, State, S.restocks);
		Taken += S.count;
	}
	for (const ash::items::ItemStack& S : Moving) From.removeExact(S.id, S.count, S.state);
	if (ash::script::LocalSlot Profit; ash::script::Locals* L = bPickpocket ? nullptr : Hired(this, OpenHolder.Get(), Profit))
	{
		const ash::esm::BaseObject* B = ItemRecord(Id);
		const int32 Coins = ash::items::goldDenomination(Key);
		const double Worth = double(Coins ? Coins : B && B->item ? B->item->value : B && B->light ? B->light->value : 0) * Taken;
		L->set(Profit, L->get(Profit) + (bToPlayer ? -Worth : Worth));
	}
	AshTone::Item(GetGameInstance(), Id, bToPlayer);
	// What someone no longer has comes off their body.
	if (AActor* Body = OpenHolder->GetOwner())
	{
		AshDress(Body);
		if (UAshCombatComponent* C = Body->FindComponentByClass<UAshCombatComponent>()) { C->DropLostWeapon(); C->Rearm(); }  // a better one is taken up as well
	}
	if (IsPlant(OpenHolder.Get())) Refill(OpenHolder.Get());  // notes when it was emptied
	if (bToPlayer) LearnFrom(Id);
	if (!Owner.IsEmpty() && !bPickpocket) Stolen(Id, Taken, Owner);
	UE_LOG(LogAshInventory, Display, TEXT("%s %s"), bToPlayer ? TEXT("Took") : TEXT("Put"), *DisplayName(Id));
	Refresh();
}

void UAshInventorySubsystem::KnowAll()
{
	Known.Reset();
	for (const ash::items::ItemStack& S : Player.stacks()) Known.Add(InvFromUtf8(S.id));
}

void UAshInventorySubsystem::Refresh()
{
	if (!Window.IsValid()) return;
	Tidy();
	auto Rows = [this](const ash::items::Inventory& Inv)
	{
		TMap<FString, FAshBagRow> ById;
		for (const ash::items::ItemStack& S : Inv.stacks())
		{
			const FString Id = InvFromUtf8(S.id);
			FAshBagRow& R = ById.FindOrAdd(Id);
			if (R.Id.IsEmpty())
			{
				R = AshBag::Row(GetGameInstance(), Id);
				R.Condition = AshWear::Condition(GetGameInstance(), Id);
				if (&Inv == &Player)
				{
					R.bWorn = IsEquipped(Id) || (!Lit.IsEmpty() && Lit.Equals(Id, ESearchCase::IgnoreCase));
					R.bNew = !Known.Contains(Id) && Id != TEXT("gold_001");
				}
			}
			R.Count += S.count;
			if (!S.state.soul.empty())  // whose soul it holds
				if (const FString Whose = DisplayName(InvFromUtf8(S.state.soul)); !R.Name.Contains(Whose)) R.Name += FString::Printf(TEXT(" (%s)"), *Whose);
		}
		TArray<FAshBagRow> Out;
		ById.GenerateValueArray(Out);
		return Out;
	};
	const ash::esm::WorldDatabase* D = Db();
	const TArray<FAshBagRow> Left = OpenHolder.IsValid() ? Rows(InventoryOf(OpenHolder.Get())) : TArray<FAshBagRow>();
	// The same figures movement goes by: current Strength, and Burden and Feather on the load.
	float Weight = D ? FMath::Max(0.f, Player.totalWeight(*D) - AshPerks::WornEase(GetGameInstance())) : 0.f;
	if (const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>())
		Weight = FMath::Max(0.f, Weight + Mg->Total(ash::magic::fx::Burden) - Mg->Total(ash::magic::fx::Feather));
	UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
	const float Limit = Cb ? 5.f * Cb->PlayerStats().attributes[ash::character::Strength] : 0.f;
	std::vector<std::string> Worn;
	for (const FString& Id : EquippedArmor()) Worn.push_back(InvUtf8(Id));
	const int32 Armour = D && Cb ? FMath::RoundToInt(ash::combat::armorRating(*D, Cb->PlayerStats(), Worn)) : 0;
	Window->SetRows(Left, Rows(Player), Player.gold(), Weight, Limit, Armour);
}

// Ash.Inventory: open the player's inventory. Ash.Give <id> [count]: add items to the player. Ash.Open <id>: open
// the nearest loaded container with this id (tests).
static FAutoConsoleCommandWithWorldAndArgs GAshInventoryCmd(TEXT("Ash.Inventory"), TEXT("Ash.Inventory: open or close the inventory"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* W)
	{
		if (UAshInventorySubsystem* I = UAshInventorySubsystem::Get(W)) I->ToggleInventory();
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshGiveCmd(TEXT("Ash.Give"), TEXT("Ash.Give <item id> [count]: put things into the player's inventory (1); the id is not checked"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		UAshInventorySubsystem* I = UAshInventorySubsystem::Get(W);
		if (!I || !A.Num()) return;
		TArray<FString> Words = A;
		int32 Count = 1;
		if (Words.Num() > 1 && Words.Last().IsNumeric()) Count = FCString::Atoi(*Words.Pop());
		const FString Id = FString::Join(Words, TEXT(" ")).ToLower();
		I->PlayerInventory().add(TCHAR_TO_UTF8(*Id), Count);
		UE_LOG(LogAshInventory, Display, TEXT("Gave %d %s"), Count, *Id);
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshReadCmd(TEXT("Ash.Read"), TEXT("Ash.Read <book id>: open a book (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		if (UAshInventorySubsystem* I = UAshInventorySubsystem::Get(W); I && A.Num()) I->OpenBookById(A[0]);
	}));

static FAutoConsoleCommandWithWorldAndArgs GAshOpenCmd(TEXT("Ash.Open"), TEXT("Ash.Open <id>: open a loaded container"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		UAshInventorySubsystem* I = UAshInventorySubsystem::Get(W);
		UAshReferenceSubsystem* R = UAshReferenceSubsystem::Get(W);
		if (!I || !R || !A.Num()) return;
		const TArray<UAshReferenceComponent*> Found = R->Find(FName(*FString::Join(A, TEXT(" ")).ToLower()));
		if (Found.Num()) I->OpenContainer(Found[0]);
	}));

void UAshInventorySubsystem::OpenPockets(UAshReferenceComponent* R)
{
	OpenContainer(R);
	bPickpocket = true;
}

void UAshInventorySubsystem::TakeAll()
{
	if (!OpenHolder.IsValid() || bPickpocket) return;
	TArray<FString> Ids;
	for (const ash::items::ItemStack& S : InventoryOf(OpenHolder.Get()).stacks()) Ids.AddUnique(InvFromUtf8(S.id));
	for (const FString& Id : Ids) Move(true, Id);
	CloseWindow();
}

// Ash.Take <item>: take one kind of item from the open container or pocket, as a click would (tests).
static FAutoConsoleCommandWithWorldAndArgs GAshTakeCmd(TEXT("Ash.Take"), TEXT("Ash.Take <item id>: take this kind of thing from the open container or pocket"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		if (UAshInventorySubsystem* I = UAshInventorySubsystem::Get(W); I && A.Num()) I->Take(FString::Join(A, TEXT(" ")).ToLower());
	}));

// Ash.Stow <item>: put one into the open container, as a click would (tests).
static FAutoConsoleCommandWithWorldAndArgs GAshStowCmd(TEXT("Ash.Stow"), TEXT("Ash.Stow <item>: put one into the open container (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		if (UAshInventorySubsystem* I = UAshInventorySubsystem::Get(W); I && A.Num()) I->Stow(FString::Join(A, TEXT(" ")).ToLower());
	}));

static FAutoConsoleCommandWithWorld GAshTakeAllCmd(TEXT("Ash.TakeAll"), TEXT("Take everything from the open container"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W)
	{
		if (UAshInventorySubsystem* I = UAshInventorySubsystem::Get(W)) I->TakeAll();
	}));

// How far off the name of something that does nothing but have one can be read, cm (I).
static constexpr float kReadReach = 900.f;

void UAshInventorySubsystem::UpdateFocus(APlayerController* PC)
{
	FString Text;
	bool bLifts = false, bDrags = false;
	FString Does;  // what a tap would do, where that is not plain
	bool bPrompt = true, bFoe = false;  // a foe's name stands over their health already
	if (PC && !PC->ShouldShowMouseCursor() && !Window.IsValid())
	{
		UAshScriptSubsystem* Scripts = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
		UAshTravelSubsystem* Travel = GetGameInstance()->GetSubsystem<UAshTravelSubsystem>();
		const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
		const float Arm = Mg ? Mg->Total(ash::magic::fx::Telekinesis) * 30.48f : 0.f;  // as when it is used
		const float Reach = (Travel ? Travel->Reach : 300.f) + Arm;
		UAshReferenceComponent* R = Scripts ? Scripts->FindActivationTarget(PC, Reach) : nullptr;
		if (!R && Scripts)  // a sign is read from the road, not from under it (D3)
			R = Scripts->FindActivationTarget(PC, kReadReach, true);
		if (R)
		{
			const FString Id = R->BaseId.ToString();
			const ash::esm::BaseObject* Named = ItemRecord(Id);
			// What has no name in the data says nothing: its id was never meant to be read. Nor does what is not to be seen.
			const bool bMute = (Named && Named->name.empty() && !IsItem(R)) || (R->GetOwner() && R->GetOwner()->IsHidden());
			Text = DisplayName(Id);
			// A signpost only says its name, and someone attacking is not for talking to.
			bPrompt = !UAshScriptSubsystem::FightsPlayer(R) && (Scripts->HandlesActivation(R) || Scripts->CanTalk(R) || Scripts->IsTakeable(R) || UAshScriptSubsystem::IsDeadActor(R));
			bFoe = UAshScriptSubsystem::FightsPlayer(R) && !UAshScriptSubsystem::IsDeadActor(R);
			if (IsItem(R))
				if (const ash::esm::BaseObject* B = ItemRecord(Id))
				{
					const float Wt = B->item ? B->item->weight : B->light ? B->light->weight : 0.f;
					const int32 Val = B->item ? B->item->value : B->light ? B->light->value : 0;
					if (const int32 Coins = ash::items::goldDenomination(InvUtf8(Id))) Text = FString::Printf(TEXT("%d Gold"), Coins);
					else Text += FString::Printf(TEXT("\nWeight %.1f   Value %d"), Wt, Val);
				}
			if ((IsItem(R) || IsContainer(R) || Scripts->IsBed(R)) && !TheftOwner(R).IsEmpty())
			{
				const UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
				UAshServicesSubsystem* Shop = GetGameInstance()->GetSubsystem<UAshServicesSubsystem>();
				const bool bBook = Named && Named->type == ash::esm::BaseType::Book, bSale = Shop && Shop->SellerOf(R);
				if (bSale && !(Cb && Cb->bSneaking))
				{
					Text += FString::Printf(TEXT("\nFor sale: %d gold"), Shop->ShelfPrice(R));
					Does = bBook ? TEXT(" to read or buy") : TEXT(" to buy");
				}
				else
				{
					Text += TEXT("\n(owned)");
					if (bSale) Does = bBook ? TEXT(" to read or steal") : TEXT(" to steal");
				}
			}
			if (IsContainer(R))
			{
				const UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>();
				const int32* Now = State ? State->Locks.Find(R->Key()) : nullptr;
				if (const FString Lock = AshLocks::LockWords(GetGameInstance(), Now ? *Now : R->LockLevel, R->KeyId); !Lock.IsEmpty()) Text += TEXT("\n") + Lock;
			}
			if (const FString Trap = AshLocks::TrapWords(GetGameInstance(), R, R->TrapSpell); !Trap.IsEmpty()) Text += TEXT("\n") + Trap;
			if (bool bStill = false; AshRide::CanSaddle(R, &bStill)) { bFoe = false; bPrompt = bStill; if (bStill) Does = TEXT(" to saddle"); else Text += TEXT("\n(keep it still to saddle it)"); }
			if (AshRide::IsMine(R)) Does = TEXT(" to ride, held for its bags");
			if (bMute) Text.Reset();
			if (AshHold::CanLift(GetGameInstance(), R)) (IsItem(R) ? bLifts : bDrags) = true;
		}
		else if (Travel)
		{
			TGuardValue<float> Longer(Travel->Reach, Reach);
			if (UAshDoorComponent* D = Travel->FindDoor(PC))
			{
				Text = D->DestCellName.IsEmpty() ? FString(TEXT("Door")) : FString::Printf(TEXT("Door to %s"), *D->DestCellName);
				if (const FString Lock = AshLocks::LockWords(GetGameInstance(), D->LockLevel, D->KeyId); !Lock.IsEmpty()) Text += TEXT("\n") + Lock;
				if (const FString Trap = AshLocks::TrapWords(GetGameInstance(), D->GetOwner()->FindComponentByClass<UAshReferenceComponent>(), D->TrapSpell); !Trap.IsEmpty()) Text += TEXT("\n") + Trap;
			}
		}
	}
	if (!Text.IsEmpty() && bFoe) Text.Reset();
	if (!Text.IsEmpty() && bPrompt) Text += FString::Printf(TEXT("\n(%s%s%s)"), AshPad::Active() ? *AshPad::Button(AshOptions::KeyName(TEXT("Pad use"))) : *AshOptions::KeyName(TEXT("Activate")), *Does, bLifts ? TEXT(", hold to lift") : bDrags ? TEXT(", hold to drag") : TEXT(""));
	if (AshHold::Holding()) Text = AshHold::Words();
	if (AshHandy::DisplayHidden() || AshPick::IsOpen() || AshRide::Riding(this)) Text.Reset();
	if (Text == FocusText) return;
	FocusText = Text;
	if (!GEngine || !GEngine->GameViewport) return;
	if (!FocusWidget.IsValid())
	{
		FocusWidget = SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(FMargin(0.f, 140.f, 0.f, 0.f))
		[
			SAssignNew(FocusLabel, STextBlock)
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", 17))
			.ColorAndOpacity(FLinearColor(0.92f, 0.85f, 0.66f, 1.f))
			.ShadowOffset(FVector2D(1.f, 1.f))
			.ShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.9f))
			.Justification(ETextJustify::Center)
		];
		FocusWidget->SetVisibility(EVisibility::HitTestInvisible);
		GEngine->GameViewport->AddViewportWidgetContent(FocusWidget.ToSharedRef(), 40);
	}
	FocusLabel->SetText(FText::FromString(Text));
	// Red warns that taking it is theft.
	FocusLabel->SetColorAndOpacity(Text.Contains(TEXT("(owned)")) ? FLinearColor(0.95f, 0.16f, 0.12f, 1.f) : FLinearColor(0.92f, 0.85f, 0.66f, 1.f));
}

// Ash.Focus: log what the crosshair is on (tests).
static FAutoConsoleCommandWithWorld GAshFocusCmd(TEXT("Ash.Focus"), TEXT("Ash.Focus: log the text under the crosshair"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W)
	{
		if (UAshInventorySubsystem* I = UAshInventorySubsystem::Get(W)) UE_LOG(LogAshInventory, Display, TEXT("Focus: %s"), *I->Focused().Replace(TEXT("\n"), TEXT(" | ")));
	}));

// Ash.Use <id>: activate the first loaded reference with this id as if the player pressed E on it (tests).
static FAutoConsoleCommandWithWorldAndArgs GAshUseCmd(TEXT("Ash.Use"), TEXT("Ash.Use <id>: activate the first thing or person here with this id, as E does; one that is hidden is shown first"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		UAshReferenceSubsystem* R = UAshReferenceSubsystem::Get(W);
		UAshScriptSubsystem* S = W && W->GetGameInstance() ? W->GetGameInstance()->GetSubsystem<UAshScriptSubsystem>() : nullptr;
		if (!R || !S || !A.Num()) return;
		const TArray<UAshReferenceComponent*> Found = R->Find(FName(*FString::Join(A, TEXT(" ")).ToLower()));
		auto Use = [S, W](UAshReferenceComponent* C)
		{
			if (S->HandleActivation(C)) return;
			// A door without a script of its own: open, swing or travel as E would.
			if (UAshDoorComponent* D = C->GetOwner()->FindComponentByClass<UAshDoorComponent>())
				if (UAshTravelSubsystem* T = W->GetGameInstance()->GetSubsystem<UAshTravelSubsystem>()) T->ActivateDoor(D, W->GetFirstPlayerController());
		};
		for (UAshReferenceComponent* C : Found)
			if (!C->IsDisabled()) { Use(C); return; }
		if (Found.Num()) { Found[0]->SetDisabled(false); Use(Found[0]); return; }  // a test may use one held back
		UE_LOG(LogAshInventory, Display, TEXT("Ash.Use: no enabled %s loaded"), *FString::Join(A, TEXT(" ")));
	}));

bool UAshInventorySubsystem::NotifyEquip(const FString& Id)
{
	UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	ash::script::Locals* L = S ? S->CarriedLocals(Id) : nullptr;
	if (!L) return false;
	ash::script::LocalSlot Slot;
	if (L->find("onpcequip", Slot)) L->set(Slot, 1);
	return L->find("pcskipequip", Slot) && L->get(Slot) != 0;
}

bool UAshInventorySubsystem::IsCarried(const UAshReferenceComponent* R) const
{
	return R && Carried.Contains(R->Key());
}

bool UAshInventorySubsystem::ActivateItem(UAshReferenceComponent* R)
{
	const ash::esm::BaseObject* B = R ? ItemRecord(R->BaseId.ToString()) : nullptr;
	if (B && B->type == ash::esm::BaseType::Book && B->book) { OpenBook(R); return true; }
	return TakeOrBuy(R);
}

// What is for sale is bought by whoever stands up straight; who crouches takes it, as ever, and had better not be seen.
bool UAshInventorySubsystem::TakeOrBuy(UAshReferenceComponent* R)
{
	const UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
	UAshServicesSubsystem* Shop = GetGameInstance()->GetSubsystem<UAshServicesSubsystem>();
	if (Shop && !(Cb && Cb->bSneaking) && Shop->SellerOf(R)) return Shop->BuyHere(R);
	return PickUp(R);
}

void UAshInventorySubsystem::ShowModal(const TSharedRef<SWidget>& W, const FString& Hint)
{
	if (!GEngine || !GEngine->GameViewport) return;
	GEngine->GameViewport->AddViewportWidgetContent(W, 72);
	AshPad::Menu(W, 72, Hint);
	if (APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController())
	{
		PC->SetShowMouseCursor(true);
		FInputModeUIOnly Mode;
		Mode.SetWidgetToFocus(W);
		PC->SetInputMode(Mode);
	}
	FSlateApplication::Get().SetKeyboardFocus(W);
}

void UAshInventorySubsystem::OpenBookById(const FString& Id)
{
	OpenBookRef.Reset();
	ShowBook(Id, nullptr);
}

void UAshInventorySubsystem::OpenBook(UAshReferenceComponent* R)
{
	if (R) ShowBook(R->BaseId.ToString(), R);
}

void UAshInventorySubsystem::ShowBook(const FString& Id, UAshReferenceComponent* R)
{
	const ash::esm::BaseObject* B = ItemRecord(Id);
	if (!B || !B->book) return;
	CloseWindow();
	FString Text = InvFromUtf8(B->book->text);
	// The player's details in the text (the release papers use them; the same names as dialogue text, I).
	if (const UAshDialogueSubsystem* D = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>())
	{
		Text.ReplaceInline(TEXT("%PCName"), *D->Player.Name, ESearchCase::IgnoreCase);
		Text.ReplaceInline(TEXT("%PCRace"), *D->Player.Race, ESearchCase::IgnoreCase);
		Text.ReplaceInline(TEXT("%PCClass"), *D->Player.Class, ESearchCase::IgnoreCase);
	}
	if (UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>(); State && B->book->skill >= 0 && !State->ReadBooks.Contains(Id.ToLower()))
		if (UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>())
		{
			State->ReadBooks.Add(Id.ToLower());
			const int32 Before = Ch->Pc().skills[B->book->skill];
			Ch->RaiseSkill(B->book->skill);
			AshLua::Risen(B->book->skill, TEXT("book"));
			if (const int32 Now = Ch->Pc().skills[B->book->skill]; Now > Before)
				if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>())
					M->Show(FString::Printf(TEXT("Your %s skill increased to %d."), UTF8_TO_TCHAR(ash::character::skillName(B->book->skill)), Now));
		}
	if (UAshQuestSubsystem* Quests = GetGameInstance()->GetSubsystem<UAshQuestSubsystem>()) Quests->ReadBook(Id);
	OpenBookRef = R;
	FString TakeText;
	if (UAshServicesSubsystem* Shop = GetGameInstance()->GetSubsystem<UAshServicesSubsystem>(); Shop && Shop->SellerOf(R))
	{
		const UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
		TakeText = Cb && Cb->bSneaking ? FString(TEXT("Steal")) : FString::Printf(TEXT("Buy for %d gold"), Shop->ShelfPrice(R));
	}
	TSharedRef<SAshBookWindow> W = SNew(SAshBookWindow)
		.Game(GetGameInstance())
		.Title(DisplayName(Id))
		.Markup(Text)
		.Scroll(B->book->scroll)
		.Effects(AshBag::Effects(GetGameInstance(), Id))
		.CanTake(R && !R->IsDisabled())
		.TakeText(TakeText)
		.OnTake(FSimpleDelegate::CreateLambda([this]()
		{
			UAshReferenceComponent* Ref = OpenBookRef.Get();
			CloseWindow();
			if (Ref) TakeOrBuy(Ref);
		}))
		.OnClose(FSimpleDelegate::CreateUObject(this, &UAshInventorySubsystem::CloseWindow));
	BookWindow = W;
	AshTone::Play(GetGameInstance(), B->book->scroll ? TEXT("scroll") : TEXT("book open"));
	ShowModal(W, W->Pages() > 2 ? TEXT("LB / RB: turn the page    X: take or close    B: close") : FString());
	UE_LOG(LogAshInventory, Display, TEXT("Reading %s (%d characters)"), *DisplayName(Id), Text.Len());
}

// Ash.Take: press Take in the open book (tests).
static FAutoConsoleCommandWithWorld GAshTakeBookCmd(TEXT("Ash.TakeBook"), TEXT("Take the book being read"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W)
	{
		UAshInventorySubsystem* I = UAshInventorySubsystem::Get(W);
		if (!I || !I->IsWindowOpen()) return;
		I->TakeOpenBook();
	}));

// ---- Equipment (M5) ------------------------------------------------------------------------------

namespace
{
FString EquipSlot(const ash::esm::BaseObject& B)
{
	if (B.weapon) return B.weapon->type >= 12 ? TEXT("ammo") : TEXT("weapon");  // arrows and bolts
	if (B.wearable) return FString::Printf(TEXT("%s%d"), B.wearable->armor ? TEXT("armor") : TEXT("cloth"), B.wearable->type);
	return FString();
}
}  // namespace

FString UAshInventorySubsystem::ItemTip(const FString& Id) const
{
	const ash::esm::BaseObject* B = const_cast<UAshInventorySubsystem*>(this)->ItemRecord(Id);
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	const ash::esm::WorldDatabase* D = Sc ? Sc->World() : nullptr;
	if (!B || !D) return FString();
	TArray<FString> Lines{const_cast<UAshInventorySubsystem*>(this)->DisplayName(Id)};
	if (B->weapon)
	{
		const auto& W = *B->weapon;
		if (W.type >= 9) Lines.Add(FString::Printf(TEXT("Damage %d - %d"), W.chop[0], W.chop[1]));  // bows, thrown, ammunition
		else Lines.Add(FString::Printf(TEXT("Chop %d - %d,  slash %d - %d,  thrust %d - %d"), W.chop[0], W.chop[1], W.slash[0], W.slash[1], W.thrust[0], W.thrust[1]));
	}
	if (B->wearable && B->wearable->armor) Lines.Add(FString::Printf(TEXT("Armour rating %d"), B->wearable->armorRating));
	auto Describe = [](const ash::esm::MagicEffect& E) {
		FString Line = UTF8_TO_TCHAR(ash::magic::effectName(E.effect));
		if (E.magnitudeMax > 0) Line += E.magnitudeMin == E.magnitudeMax ? FString::Printf(TEXT(" %d"), E.magnitudeMax) : FString::Printf(TEXT(" %d-%d"), E.magnitudeMin, E.magnitudeMax);
		if (E.duration > 1) Line += FString::Printf(TEXT(" for %d s"), E.duration);
		return Line;
	};
	if (B->item && !B->item->enchantment.empty())
		if (const ash::esm::EnchantmentData* En = D->findEnchantment(B->item->enchantment))
		{
			static const TCHAR* When[4] = {TEXT("cast once"), TEXT("on a strike"), TEXT("when used"), TEXT("constant")};
			const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
			FString Head = FString::Printf(TEXT("Enchanted, %s"), When[FMath::Clamp(int32(En->type), 0, 3)]);
			if (Mg && (En->type == 1 || En->type == 2)) Head += FString::Printf(TEXT(":  charge %d of %d"), int32(Mg->ChargeLeft(Id)), int32(En->charge));
			Lines.Add(Head);
			for (const ash::esm::MagicEffect& E : En->effects) Lines.Add(Describe(E));
		}
	if (int32 Left = 0, Most = 0; AshWear::Uses(GetGameInstance(), Id, Left, Most)) Lines.Add(FString::Printf(TEXT("Uses left %d of %d"), Left, Most));
	const float Weight = B->item ? B->item->weight : B->light ? B->light->weight : 0.f;
	const int32 Value = B->item ? B->item->value : B->light ? B->light->value : 0;
	Lines.Add(FString::Printf(TEXT("Weight %.1f,  value %d"), Weight, Value));
	return FString::Join(Lines, TEXT("\n"));
}

bool UAshInventorySubsystem::Compare(const FString& Id, int32& Better, FString& Words) const
{
	const ash::esm::WorldDatabase* D = Db();
	UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
	const ash::esm::BaseObject* B = ItemRecord(Id);
	if (!D || !Cb || !B || InUse(Id)) return false;
	auto Worn = [this](const FString& Slot) -> const ash::esm::BaseObject*
	{
		const FString* W = Equipped.Find(Slot);
		return W && Player.count(InvUtf8(*W)) > 0 ? ItemRecord(*W) : nullptr;
	};
	if (B->weapon)
	{
		// The best of its three attacks, half way between weakest and strongest; those that shoot have one figure.
		auto Hits = [](const ash::esm::BaseObject& O)
		{
			const auto& W = *O.weapon;
			int32 Sum = W.chop[0] + W.chop[1];
			if (W.type < 9) Sum = FMath::Max3(Sum, int32(W.slash[0] + W.slash[1]), int32(W.thrust[0] + W.thrust[1]));
			return Sum * 0.5f;
		};
		const bool bAmmo = B->weapon->type >= 12;
		const ash::esm::BaseObject* Now = Worn(bAmmo ? TEXT("ammo") : TEXT("weapon"));
		const float New = Hits(*B), Old = Now && Now->weapon ? Hits(*Now) : 0.f;
		Better = FMath::RoundToInt(New - Old);
		Words = FString::Printf(TEXT("Damage about %g.  "), New) + (Now ? FString::Printf(TEXT("In use: %s, about %g."), *InvFromUtf8(Now->name), Old) : FString(bAmmo ? TEXT("You have none ready.") : TEXT("You wield nothing.")));
		return true;
	}
	if (!B->wearable || !B->wearable->armor) return false;
	// What it is worth to this wearer: its rating by the skill in its weight.
	const float Base = float(FMath::Max(1, D->gameInt("iBaseArmorSkill", 30)));
	auto Guards = [&](const ash::esm::BaseObject& O)
	{
		const int32 Skill = ash::combat::armorSkill(*D, O);
		return O.wearable->armorRating * (Skill >= 0 ? Cb->PlayerStats().skills[Skill] : 0) / Base;
	};
	const int32 Type = B->wearable->type;
	const ash::esm::BaseObject* Now = Worn(FString::Printf(TEXT("armor%d"), Type));
	// Gauntlets (6, 7) and bracers (9, 10) cover the same arm.
	if (!Now && (Type == 6 || Type == 7)) Now = Worn(FString::Printf(TEXT("armor%d"), Type + 3));
	if (!Now && (Type == 9 || Type == 10)) Now = Worn(FString::Printf(TEXT("armor%d"), Type - 3));
	const int32 New = FMath::RoundToInt(Guards(*B)), Old = Now && Now->wearable ? FMath::RoundToInt(Guards(*Now)) : 0;
	Better = New - Old;
	Words = FString::Printf(TEXT("Protects %d with your skill.  "), New) + (Now ? FString::Printf(TEXT("Worn: %s, %d."), *InvFromUtf8(Now->name), Old) : FString(TEXT("You wear nothing there.")));
	return true;
}

bool UAshInventorySubsystem::UseItem(const FString& Asked)
{
	const FString Id = IsKindEquipped(Asked) && !IsEquipped(Asked) && Player.have(InvUtf8(Asked)) <= 0 ? Held(Asked) : Player.have(InvUtf8(Asked)) > 0 ? Asked : Held(Asked);
	const ash::esm::BaseObject* B = ItemRecord(Id);
	if (!B || !AshLua::MayUse(Id)) return false;
	if (UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>(); Mg && Mg->IsScroll(Id)) return Mg->UseScroll(Id);
	// A book whose script asks for it (PCSkipEquip) is opened by the script, which hears of it by OnPCEquip: sealed orders and the like.
	if (B->book) { if (!NotifyEquip(Id)) OpenBookById(Id); return true; }
	if (AshWerewolf::Refuses(GetGameInstance())) return false;
	if (B->type == ash::esm::BaseType::RepairItem)
	{
		CloseWindow();
		UAshServicesSubsystem* Sv = GetGameInstance()->GetSubsystem<UAshServicesSubsystem>();
		if (!Sv) return false;
		Sv->Hammer = Id;
		return Sv->Open(TEXT("Mend"));
	}
	// A soul gem with something in it is for enchanting.
	for (const ash::items::ItemStack& Stack : Player.stacks())
		if (!Stack.state.soul.empty() && InvFromUtf8(Stack.id).Equals(Id, ESearchCase::IgnoreCase))
		{
			CloseWindow();
			UAshServicesSubsystem* Sv = GetGameInstance()->GetSubsystem<UAshServicesSubsystem>();
			return Sv && Sv->Open(TEXT("Enchant"));
		}
	if (B->apparatusType)
	{
		CloseWindow();
		UAshServicesSubsystem* Sv = GetGameInstance()->GetSubsystem<UAshServicesSubsystem>();
		return Sv && Sv->Open(TEXT("Alchemy"));
	}
	if (B->potion || B->ingredient)
	{
		UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
		if (!Mg || !Mg->Consume(Id)) return false;
		AshTone::Play(GetGameInstance(), B->potion ? TEXT("Drink") : TEXT("Swallow"));
		AshLua::Consumed(Id);
		return true;
	}
	if (B->light && (B->light->flags & kLightCanCarry))
	{
		const bool bOut = Lit.Equals(Id, ESearchCase::IgnoreCase);
		if (!bOut) MakeRoom(*B);
		Lit = bOut ? FString() : Id.ToLower();
		if (Lit.IsEmpty()) AshTone::Play(GetGameInstance(), TEXT("Torch Out")); else AshTone::Item(GetGameInstance(), Id, true);
		return true;
	}
	if (EquipSlot(*B).IsEmpty())
	{
		UE_LOG(LogAshInventory, Display, TEXT("%s: nothing to do with it yet"), *DisplayName(Id));
		return false;
	}
	if (IsEquipped(Id)) { Unequip(Id); AshTone::Item(GetGameInstance(), Id, false); }
	else if (Equip(Id)) AshTone::Item(GetGameInstance(), Id, true);
	return true;
}

// ---- Things with a history of their own ----------------------------------------------------------------------

void UAshInventorySubsystem::FollowUse(const FString& From, const FString& To)
{
	for (auto& [Slot, Item] : Equipped) if (Item == From) { Item = To; break; }
	if (Lit.Equals(From, ESearchCase::IgnoreCase)) Lit = To;
	if (Known.Contains(From)) Known.Add(To);
	if (UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>())
		for (auto& [Number, What] : State->QuickKeys)
			for (const TCHAR* Prefix : {TEXT(""), TEXT("item:")})
				if (What == Prefix + From) What = Prefix + To;
	if (UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>()) Mg->ItemRenamed(From, To);
}

FString UAshInventorySubsystem::Single(ash::items::Inventory& Of, const FString& Id)
{
	const FString Lower = Id.ToLower();
	const std::string Key = InvUtf8(Lower);
	UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>();
	if (!State || ash::items::isSingle(Key) || Of.have(Key) <= 0) return Lower;
	const std::string Name = ash::items::singleId(Key, uint32(State->NextItem++));
	if (!Of.split(Key, Name)) return Lower;
	const FString New = InvFromUtf8(Name);
	if (&Of == &Player)
	{
		if (UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>()) S->CarriedBecomes(Lower, New);
		FollowUse(Lower, New);
	}
	return New;
}

void UAshInventorySubsystem::Tidy()
{
	const UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>();
	const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
	if (!State || !Mg) return;
	TArray<FString> Whole;
	for (const ash::items::ItemStack& S : Player.stacks())
		if (const FString Id = InvFromUtf8(S.id); ash::items::isSingle(S.id) && !State->ItemWear.Contains(Id) && !State->ToolWear.Contains(Id) && !Mg->IsPartlyUsed(Id))
			if (const ash::esm::BaseObject* B = ItemRecord(Id); B && B->script.empty()) Whole.Add(Id);
	for (const FString& Id : Whole)
	{
		const FString Kind = InvFromUtf8(std::string(ash::items::kindOf(InvUtf8(Id))));
		Player.rename(InvUtf8(Id), InvUtf8(Kind));
		FollowUse(Id, Kind);
	}
}

void UAshInventorySubsystem::ForgetHolder(const FString& Key)
{
	if (const ash::items::Inventory* Of = InventoryIfBuilt(Key))
		if (UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>())
			for (const ash::items::ItemStack& S : Of->stacks())
				if (ash::items::isSingle(S.id)) { State->ItemWear.Remove(InvFromUtf8(S.id)); State->ToolWear.Remove(InvFromUtf8(S.id)); }
	Holders.Remove(Key);
}

FString UAshInventorySubsystem::Held(const FString& Id) const
{
	const ash::items::ItemStack* S = Player.next(InvUtf8(Id));
	return S && Player.have(InvUtf8(Id)) <= 0 ? InvFromUtf8(S->id) : Id.ToLower();
}

FString UAshInventorySubsystem::TakeOut(ash::items::Inventory& Of, const FString& Id)
{
	const ash::items::ItemStack* S = Of.next(InvUtf8(Id));
	if (!S) return FString();
	const ash::items::ItemStack One = *S;
	UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>();
	FString Out = InvFromUtf8(One.id);
	if (!One.state.soul.empty() && State)
	{
		if (!ash::items::isSingle(One.id)) Out = InvFromUtf8(ash::items::singleId(One.id, uint32(State->NextItem++)));
		State->ItemSoul.Add(Out, InvFromUtf8(One.state.soul));
	}
	Of.removeExact(One.id, 1, One.state);
	return Out;
}

bool UAshInventorySubsystem::IsKindEquipped(const FString& Id) const
{
	if (IsEquipped(Id)) return true;
	const FString Lower = Id.ToLower();
	for (const auto& [Slot, Item] : Equipped)
		if (InvFromUtf8(std::string(ash::items::kindOf(InvUtf8(Item)))) == Lower && Player.have(InvUtf8(Item)) > 0) return true;
	return false;
}

// Khajiit and Argonians have no feet for boots and shoes, and no head for a closed helmet.
FString UAshInventorySubsystem::CannotWear(const ash::esm::BaseObject& B) const
{
	UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
	const ash::esm::WorldDatabase* D = Db();
	if (!Ch || !D || !B.wearable) return FString();
	const auto Race = D->races().find(ash::esm::toLowerAscii(Ch->Pc().race));
	if (Race == D->races().end() || !(Race->second.flags & 0x2)) return FString();
	const bool bFeet = B.wearable->armor ? B.wearable->type == 5 : B.wearable->type == 1;
	const bool bHead = B.wearable->armor && B.wearable->type == 0 &&
		std::any_of(B.wearable->parts.begin(), B.wearable->parts.end(), [](const ash::esm::WearablePart& P) { return P.slot == 0; });  // it takes the place of the head
	return bFeet ? FString(TEXT("Your feet do not fit into that.")) : bHead ? FString(TEXT("A closed helmet does not fit your head.")) : FString();
}

void UAshInventorySubsystem::DressNew()
{
	const ash::esm::WorldDatabase* D = Db();
	const ash::esm::BaseObject* Me = D ? D->findBase("player") : nullptr;
	if (!Me || !Me->actor || !Player.stacks().empty()) return;
	for (const auto& [Count, Id] : Me->actor->inventory)
	{
		const ash::esm::BaseObject* B = D->findItem(Id);
		if (!B) continue;
		Player.add(Id, FMath::Max(1, FMath::Abs(Count)));
		if (const FString Slot = EquipSlot(*B); !Slot.IsEmpty() && CannotWear(*B).IsEmpty()) Equipped.Add(Slot, InvFromUtf8(Id).ToLower());
	}
	KnowAll();
	UE_LOG(LogAshInventory, Display, TEXT("A new player: %d things, %d worn"), int32(Player.stacks().size()), Equipped.Num());
}

void UAshInventorySubsystem::TakeOffMisfits()
{
	if (Equipped.IsEmpty() || bFitting) return;
	TGuardValue<bool> Once(bFitting, true);  // asking for the race may build the sheet, which asks here
	for (auto It = Equipped.CreateIterator(); It; ++It)
		if (const ash::esm::BaseObject* B = ItemRecord(It->Value); B && !CannotWear(*B).IsEmpty()) It.RemoveCurrent();
}

// Both hands, or one: what cannot be held or worn beside the new thing comes off.
void UAshInventorySubsystem::MakeRoom(const ash::esm::BaseObject& B)
{
	const auto Off = [this](const TCHAR* Slot) { if (const FString* Item = Equipped.Find(Slot)) { UE_LOG(LogAshInventory, Display, TEXT("%s makes room"), **Item); Equipped.Remove(Slot); } };
	const auto BothHands = [](const ash::esm::BaseObject* W) { return W && W->weapon && (ash::combat::isTwoHanded(W) || W->weapon->type == 9 || W->weapon->type == 10); };
	const bool bShield = B.wearable && B.wearable->armor && B.wearable->type == 8, bTorch = bool(B.light);
	if (BothHands(&B)) { Off(TEXT("armor8")); Lit.Reset(); }
	if (bShield || bTorch)
		if (const FString* InHand = Equipped.Find(TEXT("weapon")); InHand && BothHands(ItemRecord(*InHand))) Off(TEXT("weapon"));
	if (bShield) Lit.Reset();
	if (bTorch) Off(TEXT("armor8"));
	if (!B.wearable) return;
	static const TCHAR* const Hands[2][3] = {{TEXT("armor6"), TEXT("armor9"), TEXT("cloth6")}, {TEXT("armor7"), TEXT("armor10"), TEXT("cloth5")}};
	static const TCHAR* const Feet[2] = {TEXT("armor5"), TEXT("cloth1")};
	const FString Slot = EquipSlot(B);
	for (const auto& Hand : Hands)
		if (Slot == Hand[0] || Slot == Hand[1] || Slot == Hand[2])
			for (const TCHAR* Other : Hand) if (Slot != Other) Off(Other);
	if (Slot == Feet[0]) Off(Feet[1]);
	if (Slot == Feet[1]) Off(Feet[0]);
}

bool UAshInventorySubsystem::Equip(const FString& Asked)
{
	const FString Lower = Held(Asked);
	const ash::esm::BaseObject* B = ItemRecord(Lower);
	if (!B || Player.count(InvUtf8(Lower)) <= 0) return false;
	const FString Slot = EquipSlot(*B);
	if (Slot.IsEmpty()) return false;
	if (AshWear::Condition(GetGameInstance(), Lower) <= 0.f)
	{
		if (UAshMessageSubsystem* Say = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>()) Say->Show(FString::Printf(TEXT("Your %s is broken. It has to be repaired first."), *DisplayName(Lower)));
		return false;
	}
	if (const FString Why = CannotWear(*B); !Why.IsEmpty())
	{
		if (UAshMessageSubsystem* Say = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>()) Say->Show(Why);
		return false;
	}
	if (NotifyEquip(Lower)) return false;  // the item's script refuses (PCSkipEquip)
	MakeRoom(*B);
	// Two rings (clothing type 8), one a hand: a third takes the place of the first.
	FString Into = Slot;
	if (Slot == TEXT("cloth8") && Equipped.Contains(Slot) && Equipped[Slot] != Lower)
	{
		const FString Other = TEXT("cloth8b");
		if (!Equipped.Contains(Other)) Into = Other;
		else if (Equipped[Other] == Lower) Into = Other;
	}
	Equipped.Add(Into, Lower);
	UE_LOG(LogAshInventory, Display, TEXT("Equipped %s (%s)"), *DisplayName(Lower), *Slot);
	Refresh();
	return true;
}

void UAshInventorySubsystem::Unequip(const FString& Id)
{
	const FString Lower = Id.ToLower();
	for (auto It = Equipped.CreateIterator(); It; ++It)
		if (It->Value == Lower) { It.RemoveCurrent(); UE_LOG(LogAshInventory, Display, TEXT("Unequipped %s"), *DisplayName(Lower)); }
	Refresh();
}

bool UAshInventorySubsystem::IsEquipped(const FString& Id) const
{
	const FString Lower = Id.ToLower();
	for (const auto& [Slot, Item] : Equipped)
		if (Item == Lower) return Player.have(InvUtf8(Lower)) > 0;  // given away or sold: no longer worn
	return false;
}

FString UAshInventorySubsystem::EquippedWeapon() const
{
	const FString* W = Equipped.Find(TEXT("weapon"));
	return W && Player.have(InvUtf8(*W)) > 0 ? *W : FString();
}

TArray<FString> UAshInventorySubsystem::EquippedArmor() const
{
	TArray<FString> Out;
	for (const auto& [Slot, Item] : Equipped)
		if (Slot.StartsWith(TEXT("armor")) && Player.have(InvUtf8(Item)) > 0) Out.Add(Item);
	return Out;
}

int32 UAshInventorySubsystem::WornWorth() const
{
	int32 Sum = 0;
	for (const auto& [Slot, Item] : Equipped)
		if ((Slot.StartsWith(TEXT("armor")) || Slot.StartsWith(TEXT("cloth"))) && Player.count(InvUtf8(Item)) > 0)
			if (const ash::esm::BaseObject* B = ItemRecord(Item); B && B->item) Sum += B->item->value;
	return Sum;
}

static FAutoConsoleCommandWithWorldAndArgs GAshEquipCmd(TEXT("Ash.Equip"), TEXT("Equip (or take off) an item the player carries: Ash.Equip <id>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		UAshInventorySubsystem* I = UAshInventorySubsystem::Get(W);
		if (I && Args.Num()) I->UseItem(FString::Join(Args, TEXT(" ")));
	}));

void UAshInventorySubsystem::DropFromPlayer(const FString& Id, bool bAll)
{
	Drop(Player.have(InvUtf8(Id)) > 0 ? Id : Held(Id), bAll ? Player.count(InvUtf8(Id)) : 1);
}

// Some things make a topic known when they are picked up: their script waits for it. Out of a crate or a pocket nothing is picked up, and the
// player had five ash statues and could ask nobody about them (the owner, 30 December): whoever has had one in hand knows of it.
void UAshInventorySubsystem::LearnFrom(const FString& Id)
{
	const ash::esm::BaseObject* B = ItemRecord(Id);
	const ash::esm::WorldDatabase* D = Db();
	UAshDialogueSubsystem* Talk = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>();
	if (!B || B->script.empty() || !D || !Talk) return;
	for (const auto& [Name, Script] : D->scripts())
	{
		if (!InvFromUtf8(Name).Equals(InvFromUtf8(B->script), ESearchCase::IgnoreCase)) continue;
		FRegexMatcher Said(FRegexPattern(TEXT("onactivate\\s*==\\s*1\\s*\\)[^\\n]*\\n\\s*addtopic[\\s,]*\"([^\"]+)\""), ERegexPatternFlags::CaseInsensitive), InvFromUtf8(Script.source));
		if (Said.FindNext())
		{
			const FString Topic = Said.GetCaptureGroup(1);
			Talk->KnownTopics.Add(Topic.ToLower());
			Talk->TopicNames.FindOrAdd(Topic.ToLower(), Topic);
		}
		return;
	}
}

void UAshInventorySubsystem::Drop(const FString& Id, int32 Count)
{
	UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	const int32 Have = Player.have(InvUtf8(Id));
	if (!S || !S->GetVm() || Have <= 0) return;
	if (IsEquipped(Id) && Count >= Have) Unequip(Id);
	LearnFrom(Id);
	// The script function places them at the player's feet and remembers them in saves.
	const FString Line = FString::Printf(TEXT("Player->Drop, \"%s\", %d"), *Id, FMath::Min(Count, Have));
	S->GetVm()->runFragment(TCHAR_TO_UTF8(*Line), ash::script::RefHandle{1});
	AshTone::Item(GetGameInstance(), Id, false);
	UE_LOG(LogAshInventory, Display, TEXT("Dropped %s; %d left"), *Id, Player.count(InvUtf8(Id)));
	Refresh();
}

static FAutoConsoleCommandWithWorldAndArgs GAshDropCmd(TEXT("Ash.DropItem"), TEXT("Ash.DropItem <item id>: drop one (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		if (UAshInventorySubsystem* I = UAshInventorySubsystem::Get(W); I && A.Num()) I->DropFromPlayer(FString::Join(A, TEXT(" ")), false);
	}));

void UAshInventorySubsystem::Burn(float Seconds)
{
	if (Lit.IsEmpty()) return;
	const std::string Id = TCHAR_TO_UTF8(*Lit);
	const ash::esm::BaseObject* B = ItemRecord(Lit);
	if (!B || !B->light || Player.count(Id) <= 0) { Lit.Reset(); return; }
	if (B->light->time < 0) return;  // never burns out
	float& Used = Burnt.FindOrAdd(Lit);
	Used += Seconds;
	if (Used < float(B->light->time)) return;
	Player.remove(Id, 1);
	AshTone::Play(GetGameInstance(), TEXT("Torch Out"));
	Burnt.Remove(Lit);
	Lit.Reset();
	Refresh();
}
