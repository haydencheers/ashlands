#include "AshServices.h"
#include "AshCells.h"
#include "AshRide.h"
#include "AshLua.h"
#include "AshRules.h"
#include "AshTravelMap.h"
#include "AshMap.h"
#include "AshQuests.h"
#include "AshTalk.h"
#include "AshPerks.h"
#include "AshJournalWindow.h"
#include "Containers/Ticker.h"
#include "AshWerewolf.h"
#include "AshPages.h"
#include "AshWear.h"
#include "AshGamepad.h"
#include "AshCount.h"
#include "AshChance.h"
#include "AshPlayer.h"
#include "AshWrite.h"
#include "AshCombatComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "AshFade.h"

#include "AshCharacter.h"
#include "AshCombat.h"
#include "AshCells.h"
#include "AshDialogue.h"
#include "AshDoors.h"
#include "AshInventory.h"
#include "AshListWindow.h"
#include "AshBag.h"
#include "Algo/StableSort.h"
#include "Misc/CommandLine.h"
#include "EngineUtils.h"
#include "AshWorld.h"
#include "AshActors.h"
#include "ash/magic/Alchemy.h"
#include "AshQuickKeys.h"
#include "AshMagic.h"
#include "AshMessages.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "AshSky.h"
#include "AshUnits.h"
#include "AshTone.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "UObject/UObjectIterator.h"

#include "ash/combat/Combat.h"
#include "ash/combat/Crime.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/items/Items.h"
#include "ash/quest/QuestItems.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshServices, Log, All);

// Whether they trade in it, or the player has them trade in anything (AshPerks).
static bool Deals(const UGameInstance* GI, uint32 Services, const ash::esm::BaseObject& Item)
{
	return ash::social::dealsIn(Services, Item) || (Item.item && (Services & ash::social::kServiceBarterMask) && AshPerks::Has(GI, AshPerks::Mercantile, 50));
}

namespace
{
FString SvF(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
std::string SvS(const FString& S) { return std::string(TCHAR_TO_UTF8(*S)); }
constexpr int32 kMercantile = 24, kSpeechcraft = 25;
constexpr int32 kStunted = 136;  // the effect Stunted Magicka
// An hour's sleep mends a tenth of Endurance in health and 0.15 of Intelligence in magicka (I).
float HealthPerHour(const ash::combat::Stats& S) { return 0.1f * S.attributes[ash::character::Endurance]; }
float MagickaPerHour(const ash::combat::Stats& S) { return 0.15f * S.attributes[ash::character::Intelligence]; }

FString ItemName(const ash::esm::WorldDatabase& D, const std::string& Id)
{
	const ash::esm::BaseObject* B = D.findItem(Id);
	return B && !B->name.empty() ? SvF(B->name) : SvF(Id);
}
// What one unit is worth: the record's value, less for wear.
int32 ItemValue(UGameInstance* GI, const ash::esm::BaseObject& B, const std::string& Id, const std::string& Soul = {})
{
	if (!B.item) return 0;
	// A filled gem is worth as many times more as the soul is strong.
	const UAshScriptSubsystem* Sc = Soul.empty() ? nullptr : GI->GetSubsystem<UAshScriptSubsystem>();
	const ash::esm::BaseObject* Whose = Sc && Sc->World() ? Sc->World()->findBase(Soul) : nullptr;
	const int32 Strong = Whose && Whose->actor && Whose->actor->creature ? FMath::Max(1, int32(Whose->actor->creature->soul)) : 1;
	return FMath::RoundToInt(float(B.item->value) * Strong * AshWear::Condition(GI, SvF(Id)));
}
}  // namespace

UAshServicesSubsystem* UAshServicesSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* W = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	return W && W->GetGameInstance() ? W->GetGameInstance()->GetSubsystem<UAshServicesSubsystem>() : nullptr;
}

const ash::esm::WorldDatabase* UAshServicesSubsystem::Db() const
{
	const UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	return S ? S->World() : nullptr;
}

const ash::esm::BaseObject* UAshServicesSubsystem::MerchantBase() const
{
	const UAshReferenceComponent* R = With.Get();
	const ash::esm::WorldDatabase* D = Db();
	const ash::esm::BaseObject* B = R && D ? D->findBase(SvS(R->BaseId.ToString())) : nullptr;
	return B && B->actor ? B : nullptr;
}

bool UAshServicesSubsystem::Open(const FString& Service)
{
	UAshDialogueSubsystem* Dl = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>();
	// Rest and the magic menu are the player's own: no one to talk to.
	const bool bMagic = Service.Equals(TEXT("Magic"), ESearchCase::IgnoreCase);
	const bool bAlchemy = Service.Equals(TEXT("Alchemy"), ESearchCase::IgnoreCase);
	const bool bOwnEnchant = Service.Equals(TEXT("Enchant"), ESearchCase::IgnoreCase);  // from a filled soul gem
	const bool bRest = bMagic || bAlchemy || bOwnEnchant || Service.Equals(TEXT("Rest"), ESearchCase::IgnoreCase)
		|| Service.Equals(TEXT("Mend"), ESearchCase::IgnoreCase);
	if (!Db() || !Dl || !GEngine || !GEngine->GameViewport) return false;
	if (Service.Equals(TEXT("Share"), ESearchCase::IgnoreCase))
	{
		UAshReferenceComponent* Carrier = Dl->CurrentSpeaker();
		UAshInventorySubsystem* Pack = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
		if (!Carrier || !Pack) return false;
		Dl->End();
		Pack->OpenContainer(Carrier);
		return true;
	}
	Close();
	Message.Reset();
	With = bRest ? nullptr : Dl->CurrentSpeaker();
	Current = Service.ToLower();
	Ingredients.Reset();
	Draft.Reset();
	Haggle = Struck = Refused = 0;
	bTogether = false;
	BarterKind = 0;
	Offer.Reset();
	PotionName.Reset();
	DraftItem.Reset();
	DraftGem.Reset();
	DraftType = -1;
	if (!bRest)
	{
		if (!MerchantBase()) return false;
		// A speaker who will not deal with the player says why.
		if (Current != TEXT("persuade") && Dl->SayService(TEXT("Service Refusal"), Service)) return false;
		if (Current == TEXT("barter") && !(MerchantBase()->actor->ai.services & ash::social::kServiceBarterMask)) return false;
		if (Current == TEXT("training") && !(MerchantBase()->actor->ai.services & ash::social::kServiceTraining)) return false;
		if (Current == TEXT("spells") && !(MerchantBase()->actor->ai.services & ash::social::kServiceSpells)) return false;
		if (Current == TEXT("travel") && MerchantBase()->actor->travel.empty()) return false;
		if (Current == TEXT("mounts") && !AshRide::Sells(MerchantBase())) return false;
		if (Current == TEXT("repair") && !(MerchantBase()->actor->ai.services & ash::social::kServiceRepair)) return false;
		if (Current == TEXT("spellmaking") && !(MerchantBase()->actor->ai.services & ash::social::kServiceSpellmaking)) return false;
		if (Current == TEXT("enchanting") && !(MerchantBase()->actor->ai.services & ash::social::kServiceEnchanting)) return false;
	}
	else
	{
		if (Dl->IsOpen() || Dl->IsJournalOpen()) return false;
		UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
		UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
		UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>();
		// Once character creation is over (CharGenState -1) resting is the player's right. The originals unlock it from the
		// ship's bed, which someone who never touched it does not run.
		if (const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>(); Ch && Sc)
			if (const auto It = Sc->GlobalValues().find("chargenstate"); It != Sc->GlobalValues().end() && It->second < 0.0) Ch->Controls.bRest = true;
		if (Current == TEXT("rest") && Ch && !Ch->Controls.bRest && !Ch->IsMenuOpen() && M) M->Show(TEXT("You cannot rest yet."));
		if ((Inv && Inv->IsWindowOpen()) || (Ch && (Ch->IsMenuOpen() || !(bMagic ? Ch->Controls.bMagicMenu : bAlchemy || bOwnEnchant ? Ch->Controls.bInventoryMenu : Ch->Controls.bRest)))) return false;
		if (Current == TEXT("rest") && AshWerewolf::Refuses(GetGameInstance(), "sWerewolfRestMessage", "You cannot rest in werewolf form.")) return false;
		if (bMagic || bAlchemy || bOwnEnchant) {}
		else if (const UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>(); Cb && (Cb->AnyoneFighting() || Cb->EnemyNear()))
		{
			if (M) M->Show(TEXT("You cannot rest or wait while enemies are nearby."));
			return false;
		}
	}
	if (Current == TEXT("rest") && !bInBed && !OnFirmGround())
	{
		if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>()) M->Show(SvF(Db()->gameString("sNotifyMessage1", "You can only rest on solid ground.")));
		return false;
	}
	if (Current == TEXT("rest"))
	{
		bResting = true;
		ShowRest();
		return bResting;
	}
	if (Current == TEXT("magic"))
	{
		MagicMenu = MakeMagicMenu();
		GEngine->GameViewport->AddViewportWidgetContent(MagicMenu.ToSharedRef(), 72);
		if (APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController())
		{
			PC->SetShowMouseCursor(true);
			FInputModeUIOnly Mode;
			Mode.SetWidgetToFocus(MagicMenu);
			PC->SetInputMode(Mode);
		}
		AshPad::Menu(MagicMenu.ToSharedRef(), 72, TEXT("A: take in hand    X: favourite    LB / RB: kind    Hold LT: quick wheel    Right stick: scroll    B: close"));
		FSlateApplication::Get().SetKeyboardFocus(MagicMenu);
		MagicMenu->Refresh();
		return true;
	}
	TSharedRef<SAshListWindow> W = SNew(SAshListWindow).OnClose(FSimpleDelegate::CreateUObject(this, &UAshServicesSubsystem::Close))
		.OnBind(SAshListWindow::FOnBind::CreateLambda([this](int32 Number, const FString& What) { AshQuickKeys::Bind(GetGameInstance(), Number, What); }));
	Window = W;
	GEngine->GameViewport->AddViewportWidgetContent(W, 72);
	const TCHAR* Does = Current == TEXT("barter") ? TEXT("A: buy or sell    LB / RB: kind") : TEXT("A: choose");
	AshPad::Menu(W, 72, FString(Does) + TEXT("    Right stick: scroll    B: close"));
	if (APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController())
	{
		PC->SetShowMouseCursor(true);
		FInputModeUIOnly Mode;
		Mode.SetWidgetToFocus(W);
		PC->SetInputMode(Mode);
	}
	FSlateApplication::Get().SetKeyboardFocus(W);
	Refresh();
	return true;
}

void UAshServicesSubsystem::Close()
{
	if (bResting)
	{
		bResting = bInBed = bOthersBed = false;
		AshCount::Close();
		return;
	}
	if (!Window.IsValid() && !MagicMenu.IsValid()) return;
	// What the visit has done to a merchant's opinion of the player: a deal pleases, an offer refused does not (B-060). Only now, or
	// the prices would move under one's hands.
	if (Current == TEXT("barter") && With.IsValid() && (Struck || Refused) && Db())
		if (UAshDialogueSubsystem* Talk = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>())
			Talk->Impress(With.Get(), float((Struck ? Db()->gameInt("iBarterSuccessDisposition", 1) : 0) + Refused * Db()->gameInt("iBarterFailDisposition", -1)), true);
	Struck = Refused = 0;
	AshCount::Close();
	if (GEngine && GEngine->GameViewport)
	{
		if (Window.IsValid()) GEngine->GameViewport->RemoveViewportWidgetContent(Window.ToSharedRef());
		if (MagicMenu.IsValid()) GEngine->GameViewport->RemoveViewportWidgetContent(MagicMenu.ToSharedRef());
	}
	Window.Reset();
	MagicMenu.Reset();
	With.Reset();
	const UAshDialogueSubsystem* Dl = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>();
	if (APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController(); PC && !(Dl && Dl->IsOpen()))
	{
		AshPad::Restore(PC->GetGameInstance());
	}
}

void UAshServicesSubsystem::Show(const FString& Title, const FString& Status, const TArray<FString>& Headings, TArray<FAshRow> Rows)
{
	if (!Window.IsValid()) return;
	Window->bWide = (Current == TEXT("persuade") && AshRules::IsNew(EAshRule::Persuasion)) || (Current == TEXT("travel") && TravelMap.IsValid());
	const FString Line = Message.IsEmpty() ? Status : Message + TEXT("\n") + Status;
	UE_LOG(LogAshServices, Display, TEXT("== %s | %s"), *Title, *Line.Replace(TEXT("\n"), TEXT(" | ")));
	for (int32 I = 0; I < Rows.Num(); ++I)
		UE_LOG(LogAshServices, Display, TEXT("  %d%s %s%s"), I, Rows[I].Column ? TEXT(" [right]") : TEXT(""), *Rows[I].Label, Rows[I].bEnabled ? TEXT("") : TEXT(" (unavailable)"));
	Window->Set(Title, Line, Headings, MoveTemp(Rows));
}

void UAshServicesSubsystem::Refresh()
{
	if (Current == TEXT("barter")) ShowBarter();
	else if (Current == TEXT("persuade")) ShowPersuade();
	else if (Current == TEXT("training")) ShowTraining();
	else if (Current == TEXT("spells")) ShowSpells();
	else if (Current == TEXT("travel")) ShowTravel();
	else if (Current == TEXT("alchemy")) ShowAlchemy();
	else if (Current == TEXT("repair")) ShowRepair();
	else if (Current == TEXT("mounts")) ShowMounts();
	else if (Current == TEXT("mend")) ShowMend();
	else if (Current == TEXT("spellmaking") || Current.StartsWith(TEXT("enchant"))) ShowMaking();
}

// ---- Gold ----

int32 UAshServicesSubsystem::PlayerGold() const
{
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	return Inv ? Inv->PlayerInventory().gold() : 0;
}

void UAshServicesSubsystem::Pay(int32 Amount)
{
	if (UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>(); Inv && Amount > 0)
		{ Inv->PlayerInventory().remove(ash::items::kGoldId, Amount); AshTone::Play(GetGameInstance(), TEXT("Item Gold Down")); }
}

int32 UAshServicesSubsystem::MerchantGold()
{
	const ash::esm::BaseObject* B = MerchantBase();
	if (!B) return 0;
	const int32 Full = B->actor->stats.gold * (AshPerks::Has(GetGameInstance(), AshPerks::Mercantile, 75) ? 3 : 2) / 2;
	const FString Key = With->Key();
	const UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>();
	if (const int32* Have = Gold.Find(Key); Have && Clock && Clock->GetElapsedHours() - GoldAt.FindRef(Key) < 24.f) return *Have;
	return Full;
}

void UAshServicesSubsystem::SetMerchantGold(int32 Amount)
{
	if (!With.IsValid()) return;
	const UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>();
	Gold.Add(With->Key(), FMath::Max(0, Amount));
	GoldAt.Add(With->Key(), Clock ? Clock->GetElapsedHours() : 0.f);
}

int32 UAshServicesSubsystem::Price(int32 Value, bool bBuying)
{
	const ash::esm::BaseObject* B = MerchantBase();
	UAshDialogueSubsystem* Dl = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>();
	UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
	UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
	if (!B || !Dl || !Ch || !Cb) return Value;
	const ash::character::Character& Pc = Ch->Pc();
	const ash::combat::Stats& Mine = Cb->PlayerStats();
	const ash::combat::Stats Theirs = ash::combat::statsFor(*Db(), *B);
	ash::social::Trader Me{Mine.skills[kMercantile], Mine.attributes[ash::character::Luck], Mine.attributes[ash::character::Personality],
		Mine.maxFatigue > 0.f ? Mine.fatigue / Mine.maxFatigue : 1.f};
	ash::social::Trader Them{Theirs.skills[kMercantile], Theirs.attributes[ash::character::Luck], Theirs.attributes[ash::character::Personality], 1.f};
	return ash::social::price(Value, bBuying, Dl->Disposition(With.Get()), Me, Them);
}

// ---- Barter ----

bool UAshServicesSubsystem::Accepts() const
{
	if (Haggle <= 0) return true;
	UAshDialogueSubsystem* Dl = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>();
	UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
	const ash::esm::BaseObject* B = MerchantBase();
	if (!Dl || !Cb || !B || !Db()) return true;
	const ash::combat::Stats Theirs = ash::combat::statsFor(*Db(), *B);
	// Our own odds (I): every point of margin costs, and a better bargainer who is liked gets away with more.
	const float Chance = 100.f - Haggle * 4.f + (Cb->PlayerStats().skills[kMercantile] - Theirs.skills[kMercantile]) * 0.8f
		+ (Dl->Disposition(With.Get()) - 50) * 0.5f;
	return FMath::FRand() * 100.f < FMath::Clamp(Chance + (AshPerks::Has(GetGameInstance(), AshPerks::Mercantile, 25) ? 15.f : 0.f), 3.f, 95.f);
}

bool UAshServicesSubsystem::Theirs(const ash::items::StackState& State) const
{
	return !State.owner.empty() && With.IsValid() && SvF(State.owner).Equals(With->BaseId.ToString(), ESearchCase::IgnoreCase);
}

int32 UAshServicesSubsystem::SellPrice(const ash::esm::BaseObject& Item, const std::string& Id, const std::string& Soul)
{
	return Price(ItemValue(GetGameInstance(), Item, Id, Soul), false) * (100 + Haggle) / 100;
}

TArray<UAshReferenceComponent*> UAshServicesSubsystem::OnShow(const UAshReferenceComponent* Like) const
{
	TArray<UAshReferenceComponent*> Out;
	const UAshInventorySubsystem* I = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	if (!I || !With.IsValid()) return Out;
	for (TObjectIterator<UAshReferenceComponent> It; It; ++It)
		if (It->GetWorld() == With->GetWorld() && It->GetOwner() && It->Owner == With->BaseId && !It->IsDisabled() && I->IsItem(*It) && (!Like || It->BaseId == Like->BaseId)) Out.Add(*It);
	return Out;
}

UAshReferenceComponent* UAshServicesSubsystem::SellerOf(const UAshReferenceComponent* Thing) const
{
	const UAshInventorySubsystem* I = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	const ash::esm::WorldDatabase* D = Db();
	const UAshReferenceSubsystem* Live = Thing ? UAshReferenceSubsystem::Get(Thing) : nullptr;
	if (!I || !D || !Live || !AshRules::IsNew(EAshRule::Objects) || Thing->Owner.IsNone() || Thing->IsDisabled() || !I->IsItem(Thing) || I->TheftOwner(Thing).IsEmpty()) return nullptr;
	const ash::esm::BaseObject* Item = D->findItem(SvS(Thing->BaseId.ToString()));
	if (!Item || ash::items::goldDenomination(SvS(Thing->BaseId.ToString())) || (Item->misc && (Item->misc->flags & ash::esm::kMiscKey))) return nullptr;
	for (UAshReferenceComponent* R : Live->Find(Thing->Owner))
	{
		const ash::esm::BaseObject* B = D->findBase(SvS(R->BaseId.ToString()));
		if (!B || !B->actor || R->IsDisabled() || !R->GetOwner() || !(B->actor->ai.services & ash::social::kServiceBarterMask) || !Deals(GetGameInstance(), B->actor->ai.services, *Item)) continue;
		if (UAshScriptSubsystem::IsDeadActor(R) || UAshScriptSubsystem::FightsPlayer(R)) continue;
		if (FVector::Dist(R->GetOwner()->GetActorLocation(), Thing->GetOwner()->GetActorLocation()) > 4000.0) continue;
		return R;
	}
	return nullptr;
}

int32 UAshServicesSubsystem::ShelfPrice(const UAshReferenceComponent* Thing)
{
	UAshReferenceComponent* Seller = SellerOf(Thing);
	const std::string Id = Thing ? SvS(Thing->BaseId.ToString()) : std::string();
	const ash::esm::BaseObject* Item = Seller ? Db()->findItem(Id) : nullptr;
	if (!Item) return 0;
	TGuardValue<TWeakObjectPtr<UAshReferenceComponent>> Whose(With, Seller);
	TGuardValue<int32> Asked(Haggle, 0);
	return BuyPrice(*Item, Id) * FMath::Max(1, Thing->Count);
}

bool UAshServicesSubsystem::BuyHere(UAshReferenceComponent* Thing)
{
	UAshReferenceComponent* Seller = SellerOf(Thing);
	UAshInventorySubsystem* I = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>();
	if (!Seller || !I || !M) return false;
	const int32 Cost = ShelfPrice(Thing);
	const FString Name = I->DisplayName(Thing->BaseId.ToString());
	if (PlayerGold() < Cost) { M->Show(FString::Printf(TEXT("%s costs %d gold. You have %d."), *Name, Cost, PlayerGold())); return false; }
	if (!I->PickUp(Thing, true)) return false;
	TGuardValue<TWeakObjectPtr<UAshReferenceComponent>> Whose(With, Seller);
	Pay(Cost);
	SetMerchantGold(MerchantGold() + Cost);
	if (UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>()) Ch->Practice(kMercantile, 0);
	M->Show(FString::Printf(TEXT("Bought %s for %d gold."), *Name, Cost));
	return true;
}

int32 UAshServicesSubsystem::TakeSold(UAshReferenceComponent* From, const std::string& Id, const ash::items::StackState& State, int32 N)
{
	UAshInventorySubsystem* I = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	if (!I->IsItem(From))
	{
		const int32 Got = I->InventoryOf(From).removeExact(Id, N, State);
		I->PlayerInventory().add(Id, Got, State);
		return Got;
	}
	int32 Got = 0;
	for (UAshReferenceComponent* R : OnShow(From))
	{
		if (Got >= N) break;
		const int32 Has = R->Count;
		if (!I->PickUp(R, true)) continue;
		Got += Has;
	}
	// What was more of a heap than was paid for stays with the trader.
	if (Got > N) { I->PlayerInventory().removeExact(Id, Got - N, {}); I->InventoryOf(With.Get()).add(Id, Got - N); Got = N; }
	return Got;
}

void UAshServicesSubsystem::Buy(TWeakObjectPtr<UAshReferenceComponent> From, const std::string& Id, const ash::items::StackState& State, bool bRestocks, int32 Cost, int32 N)
{
	UAshInventorySubsystem* I = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	if (!I || !From.IsValid() || N < 1 || PlayerGold() < Cost * N) return;
	if (!Accepts()) { ++Refused; Message = TEXT("\"No. I cannot let it go for that.\""); Refresh(); return; }
	if (bRestocks) I->PlayerInventory().add(Id, N, State);  // restocking stock never runs out
	else if (TakeSold(From.Get(), Id, State, N) < N) return;
	Pay(Cost * N);
	SetMerchantGold(MerchantGold() + Cost * N);
	++Struck;
	Message = N > 1 ? FString::Printf(TEXT("Bought %d of %s for %d gold."), N, *ItemName(*Db(), Id), Cost * N) : FString::Printf(TEXT("Bought %s for %d gold."), *ItemName(*Db(), Id), Cost);
	if (UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>()) Ch->Practice(kMercantile, 0);
	Refresh();
}

void UAshServicesSubsystem::Sell(const std::string& Id, const ash::items::StackState& State, int32 N)
{
	UAshInventorySubsystem* I = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	const ash::esm::BaseObject* Item = Db()->findItem(Id);
	if (!I || !Item || !With.IsValid() || N < 1) return;
	if (Theirs(State))  // they know their own: it goes back, and it is theft
	{
		AActor* Owner = With->GetOwner();
		if (I->PlayerInventory().removeExact(Id, N, State) < N) return;
		ash::items::StackState Back = State;
		Back.owner.clear();
		I->InventoryOf(With.Get()).add(Id, N, Back);
		const int32 Worth = ItemValue(GetGameInstance(), *Item, Id) * N;
		Close();
		if (UAshCombatSubsystem* Cb = UAshCombatSubsystem::Get(GetGameInstance()->GetWorld())) Cb->CommitCrime(uint8(ash::combat::Crime::Theft), Owner, Worth);
		return;
	}
	const int32 Get = int32(FMath::Min(int64(SellPrice(*Item, Id, State.soul)) * N, int64(MerchantGold())));
	if (!Accepts()) { ++Refused; Message = TEXT("\"I will not pay that much.\""); Refresh(); return; }
	if (I->PlayerInventory().removeExact(Id, N, State) < N) return;
	I->InventoryOf(With.Get()).add(Id, N, State);
	if (Get > 0) { I->PlayerInventory().add(ash::items::kGoldId, Get); AshTone::Play(GetGameInstance(), TEXT("Item Gold Up")); }
	SetMerchantGold(MerchantGold() - Get);
	if (Get > 0) SoldFor.Add(With->Key() + TEXT("|") + SvF(Id).ToLower(), FMath::Max(1, Get / N));
	++Struck;
	Message = N > 1 ? FString::Printf(TEXT("Sold %d of %s for %d gold."), N, *ItemName(*Db(), Id), Get) : FString::Printf(TEXT("Sold %s for %d gold."), *ItemName(*Db(), Id), Get);
	if (UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>()) Ch->Practice(kMercantile, 0);
	Refresh();
}

TArray<UAshServicesSubsystem::FLot> UAshServicesSubsystem::Saleable(bool bQuestToo, TArray<FString>* Wanted)
{
	TArray<FLot> Out;
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	const ash::esm::BaseObject* B = MerchantBase();
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (!Inv || !B || !Sc || !Sc->World()) return Out;
	if (!QuestIds && Sc->DialogueData()) QuestIds = MakeShared<std::set<std::string>>(ash::quest::questItems(*Sc->World(), *Sc->DialogueData()));
	int32 Purse = MerchantGold();
	for (const ash::items::ItemStack& S : Inv->PlayerInventory().stacks())
	{
		const ash::esm::BaseObject* Item = Sc->World()->findItem(S.id);
		if (!Item || S.id == ash::items::kGoldId || !Deals(GetGameInstance(), B->actor->ai.services, *Item)) continue;
		if (Inv->InUse(SvF(S.id)) || AshQuickKeys::NumberOf(GetGameInstance(), SvF(S.id)) || Theirs(S.state) || (Item->misc && (Item->misc->flags & ash::esm::kMiscKey))) continue;
		const int32 Each = SellPrice(*Item, S.id, S.state.soul);
		if (Each < 1) continue;
		if (QuestIds && QuestIds->count(S.id))
		{
			if (Wanted) Wanted->AddUnique(ItemName(*Sc->World(), S.id));
			if (!bQuestToo) continue;
		}
		// No more than they can pay for in full.
		const int32 N = FMath::Min(S.count, Purse / Each);
		if (N < 1) continue;
		Out.Add({S.id, S.state, N, Each});
		Purse -= N * Each;
	}
	return Out;
}

void UAshServicesSubsystem::SellLots(bool bQuestToo)
{
	UAshInventorySubsystem* I = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	if (!I || !With.IsValid() || Current != TEXT("barter")) return;
	if (!Accepts()) { ++Refused; Message = TEXT("\"I will not pay that much.\""); Refresh(); return; }
	int32 Things = 0, Get = 0;
	for (const FLot& L : Saleable(bQuestToo))
	{
		const int32 N = I->PlayerInventory().removeExact(L.Id, L.N, L.State);
		if (N < 1) continue;
		I->InventoryOf(With.Get()).add(L.Id, N, L.State);
		Things += N;
		Get += N * L.Each;
	}
	if (Get > 0) { I->PlayerInventory().add(ash::items::kGoldId, Get); AshTone::Play(GetGameInstance(), TEXT("Item Gold Up")); }
	SetMerchantGold(MerchantGold() - Get);
	Struck += Things > 0;
	Message = FString::Printf(TEXT("Sold %d thing%s for %d gold."), Things, Things == 1 ? TEXT("") : TEXT("s"), Get);
	if (UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>(); Ch && Things) Ch->Practice(kMercantile, 0);
	Refresh();
}

void UAshServicesSubsystem::AskSellAll()
{
	UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>();
	if (!M) return;
	auto Sum = [](const TArray<FLot>& Lots) { int32 N = 0, G = 0; for (const FLot& L : Lots) { N += L.N; G += L.N * L.Each; } return FString::Printf(TEXT("%d thing%s for %d gold"), N, N == 1 ? TEXT("") : TEXT("s"), G); };
	TArray<FString> Wanted;
	const TArray<FLot> Plain = Saleable(false, &Wanted), All = Saleable(true);
	FString Text;
	TArray<FString> Buttons;
	TArray<int32> Means;  // of each button: 1 without the quest things, 2 with them, 0 no
	if (Plain.Num()) { Text = FString::Printf(TEXT("Sell %s? What you wear, wield or carry lit is kept."), *Sum(Plain)); Buttons.Add(Wanted.Num() ? TEXT("Sell, but keep those") : TEXT("Sell")); Means.Add(1); }
	if (Wanted.Num())
	{
		const int32 More = Wanted.Num() - 5;
		if (More > 0) Wanted.SetNum(5);
		Text += (Text.IsEmpty() ? TEXT("") : TEXT("\n\n")) + FString::Printf(TEXT("A quest may still want: %s%s."), *FString::Join(Wanted, TEXT(", ")), More > 0 ? *FString::Printf(TEXT(" and %d more"), More) : TEXT(""));
		Buttons.Add(FString::Printf(TEXT("Sell those too: %s"), *Sum(All)));
		Means.Add(2);
	}
	if (!All.Num()) { Message = TEXT("There is nothing they can buy."); Refresh(); return; }
	Buttons.Add(TEXT("Cancel"));
	Means.Add(0);
	M->ShowWithCallback(Text, Buttons, [Weak = TWeakObjectPtr<UAshServicesSubsystem>(this), Means](int32 Answer)
	{
		if (Weak.IsValid() && Means.IsValidIndex(Answer) && Means[Answer]) Weak->SellLots(Means[Answer] == 2);
	});
}

int32 UAshServicesSubsystem::BuyPrice(const ash::esm::BaseObject& Item, const std::string& Id, const std::string& Soul)
{
	if (With.IsValid() && AshPerks::Has(GetGameInstance(), AshPerks::Mercantile, 100))
		if (const int32* Gave = SoldFor.Find(With->Key() + TEXT("|") + SvF(Id).ToLower())) return *Gave;
	return FMath::Max(1, Price(ItemValue(GetGameInstance(), Item, Id, Soul), true) * (100 - Haggle) / 100);
}

// ---- One offer for several kinds of goods (B-071) ----

void UAshServicesSubsystem::PutIn(const FOffered& What, int32 Most)
{
	const int32 At = Offer.IndexOfByPredicate([&](const FOffered& O) { return O.bBuy == What.bBuy && O.Id == What.Id && O.State == What.State && O.From == What.From; });
	Message.Reset();
	if (At != INDEX_NONE) { Offer.RemoveAt(At); Refresh(); return; }
	if (Most <= 1) { Offer.Add(What); Offer.Last().N = 1; Refresh(); return; }
	AshCount::Ask(GetGameInstance(), FString::Printf(TEXT("%s how many?  %s"), What.bBuy ? TEXT("Ask for") : TEXT("Offer"), *ItemName(*Db(), What.Id)), Most, 1, {},
		[this, What](int32 N) { Offer.Add(What); Offer.Last().N = N; Refresh(); });
}

int64 UAshServicesSubsystem::OfferTotal()
{
	int64 Sum = 0;
	for (const FOffered& O : Offer)
		if (const ash::esm::BaseObject* Item = Db()->findItem(O.Id)) Sum += O.bBuy ? -int64(BuyPrice(*Item, O.Id, O.State.soul)) * O.N : int64(SellPrice(*Item, O.Id, O.State.soul)) * O.N;
	return Sum;
}

void UAshServicesSubsystem::StrikeDeal()
{
	UAshInventorySubsystem* I = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	const int64 Total = OfferTotal();
	if (!I || !With.IsValid() || Offer.IsEmpty() || -Total > PlayerGold()) return;
	if (!Accepts()) { ++Refused; Message = TEXT("\"No. Not for that.\""); Refresh(); return; }
	int32 Given = 0, Got = 0;
	for (const FOffered& O : Offer)
	{
		if (!O.bBuy)
		{
			const int32 N = I->PlayerInventory().removeExact(O.Id, O.N, O.State);
			I->InventoryOf(With.Get()).add(O.Id, N, O.State);
			Given += N;
		}
		else if (O.From.IsValid())
		{
			if (O.bRestocks) I->PlayerInventory().add(O.Id, O.N, O.State);
			Got += O.bRestocks ? O.N : TakeSold(O.From.Get(), O.Id, O.State, O.N);
		}
	}
	const int32 Coins = int32(FMath::Min(Total, int64(MerchantGold())));  // below nothing: the player pays
	if (Coins > 0) { I->PlayerInventory().add(ash::items::kGoldId, Coins); AshTone::Play(GetGameInstance(), TEXT("Item Gold Up")); }
	else Pay(-Coins);
	SetMerchantGold(MerchantGold() - Coins);
	++Struck;
	Offer.Reset();
	const FString Money = Coins > 0 ? FString::Printf(TEXT("and got %d gold"), Coins) : Coins < 0 ? FString::Printf(TEXT("and paid %d gold"), -Coins) : FString(TEXT("and no gold changed hands"));
	Message = FString::Printf(TEXT("A deal: you gave %d thing%s for %d, %s."), Given, Given == 1 ? TEXT("") : TEXT("s"), Got, *Money);
	if (UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>()) Ch->Practice(kMercantile, 0);
	Refresh();
}

void UAshServicesSubsystem::ShowBarter()
{
	const ash::esm::BaseObject* B = MerchantBase();
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	UAshReferenceComponent* R = With.Get();
	if (!B || !Inv || !R) { Close(); return; }
	const ash::esm::WorldDatabase& D = *Db();
	const uint32 Services = B->actor->ai.services;

	// The merchant sells what they carry and what lies in the containers that are theirs.
	TArray<UAshReferenceComponent*> Stores{R};
	for (TObjectIterator<UAshReferenceComponent> It; It; ++It)
		if (It->GetWorld() == R->GetWorld() && It->Owner == R->BaseId && Inv->IsContainer(*It)) Stores.Add(*It);

	// What an item is, and beside it how it compares with what is in use.
	auto Describe = [Inv](FAshRow& Row, const FString& Id)
	{
		Row.Tip = Inv->ItemTip(Id);
		int32 Better = 0;
		FString Words;
		if (!Inv->Compare(Id, Better, Words)) return;
		Row.Note = Better ? FString::Printf(TEXT("%+d"), Better) : FString(TEXT("="));
		Row.Tone = FMath::Sign(Better);
		int32 Line = INDEX_NONE;
		if (Row.Tip.FindChar(TEXT('\n'), Line)) Row.Tip.InsertAt(Line, TEXT("\n") + Words);
	};

	const auto Offered = [this](FAshRow& Row, bool bBuy, const UAshReferenceComponent* From, const ash::items::ItemStack& S)
	{
		for (const FOffered& O : Offer)
			if (O.bBuy == bBuy && O.Id == S.id && O.State == S.state && O.From.Get() == From) { Row.Note = FString::Printf(TEXT("in the offer: %d"), O.N); Row.Tone = 1; }
	};

	// By kind, as in the inventory. What is not of the kind shown is left out, but counts for which kinds there are.
	TArray<SAshListWindow::FTab> Kinds;
	for (int32 K = 0; K < int32(EAshBagKind::Count); ++K) Kinds.Add({AshBag::Name(EAshBagKind(K)), K == 0});
	const auto Kept = [&Kinds, this](const ash::esm::BaseObject* Item)
	{
		const int32 K = int32(AshBag::KindOf(Item));
		Kinds[K].bHas = true;
		return BarterKind == 0 || BarterKind == K;
	};
	TArray<FAshRow> Rows;
	const TCHAR* Press = AshPad::Active() ? TEXT("A") : TEXT("click");
	Rows.Add({Haggle ? FString::Printf(TEXT("Haggling for %d%% better (%s to change)"), Haggle, Press) : FString::Printf(TEXT("Paying the asking price (%s to haggle)"), Press), 0, true,
		[this]() { Haggle = Haggle >= 20 ? 0 : Haggle + 5; Refresh(); }});
	TSet<int32> Worn;  // one piece for each place on the merchant's body
	const auto ForSale = [&](UAshReferenceComponent* Store, const ash::items::ItemStack& S)
		{
			const ash::esm::BaseObject* Item = D.findItem(S.id);
			if (!Item || S.id == ash::items::kGoldId || !Deals(GetGameInstance(), Services, *Item)) return;
			// Keys are not for sale, nor the clothes off the merchant's back.
			if (Item->misc && (Item->misc->flags & ash::esm::kMiscKey)) return;
			int32 Held = S.count;
			if (Store == R && !S.restocks && Item->wearable && (Item->type == ash::esm::BaseType::Clothing || Item->type == ash::esm::BaseType::Armor))
			{
				const int32 Place = Item->wearable->type + (Item->type == ash::esm::BaseType::Armor ? 100 : 0);
				if (!Worn.Contains(Place)) { Worn.Add(Place); --Held; }
			}
			if (Held <= 0) return;
			if (!Kept(Item)) return;
			const int32 Cost = BuyPrice(*Item, S.id, S.state.soul);
			Rows.Add({FString::Printf(TEXT("%s x%d  -  %d gold"), *ItemName(D, S.id), Held, Cost), 0, bTogether || PlayerGold() >= Cost,
				[this, Id = S.id, State = S.state, bRestocks = S.restocks, From = TWeakObjectPtr<UAshReferenceComponent>(Store), Cost, Held]()
				{
					if (bTogether) { PutIn({true, From, Id, State, bRestocks}, Held); return; }
					const int32 Most = FMath::Min(Held, PlayerGold() / Cost);
					if (Most <= 1) { Buy(From, Id, State, bRestocks, Cost, 1); return; }
					AshCount::Ask(GetGameInstance(), FString::Printf(TEXT("Buy how many?  %s"), *ItemName(*Db(), Id)), Most, 1,
						[this, Cost](int32 N) { return FString::Printf(TEXT("For %d of your %d gold."), Cost * N, PlayerGold()); },
						[this, From, Id, State, bRestocks, Cost](int32 N) { Buy(From, Id, State, bRestocks, Cost, N); });
				}});
			Describe(Rows.Last(), SvF(S.id));
			Offered(Rows.Last(), true, Store, S);
		};
	for (UAshReferenceComponent* Store : Stores)
		for (const ash::items::ItemStack& S : Inv->InventoryOf(Store).stacks()) ForSale(Store, S);
	// And what lies on their shelves and tables (the owner, 1 January 2027: a book in the bookseller's shop could be stolen, but not bought).
	TMap<FName, TPair<UAshReferenceComponent*, int32>> Shown;
	for (UAshReferenceComponent* Thing : OnShow(nullptr))
	{
		TPair<UAshReferenceComponent*, int32>& Kind = Shown.FindOrAdd(Thing->BaseId, {Thing, 0});
		Kind.Value += FMath::Max(1, Thing->Count);
	}
	for (const auto& [Name, Kind] : Shown)
		if (const ash::esm::BaseObject* Item = D.findItem(TCHAR_TO_UTF8(*Name.ToString())))
		{
			ash::items::ItemStack Lies;
			Lies.id = ash::esm::toLowerAscii(Item->id);
			Lies.count = Kind.Value;
			ForSale(Kind.Key, Lies);
		}
	const int32 TheirGold = MerchantGold();
	const int32 SellAllAt = Rows.Num();
	for (const ash::items::ItemStack& S : Inv->PlayerInventory().stacks())
	{
		const ash::esm::BaseObject* Item = D.findItem(S.id);
		if (!Item || S.id == ash::items::kGoldId || !Deals(GetGameInstance(), Services, *Item)) continue;
		if (!Kept(Item)) continue;
		// The one in use is kept back from sale, and says so.
		// A favourite is not for sale until it is none any more (the owner's wish).
		const bool bUsed = Inv->InUse(SvF(S.id)), bTheirs = Theirs(S.state), bDear = AshQuickKeys::NumberOf(GetGameInstance(), SvF(S.id)) > 0;
		const int32 Most = bDear ? 0 : bUsed ? FMath::Min(S.count, Inv->PlayerInventory().count(S.id) - 1) : S.count;
		const int32 Each = SellPrice(*Item, S.id, S.state.soul);
		Rows.Add({FString::Printf(TEXT("%s x%d  -  %d gold%s"), *ItemName(D, S.id), S.count, FMath::Min(Each, TheirGold), bTheirs ? TEXT("  (stolen from them)") : TEXT("")), 1,
			Most > 0 && (bTogether ? !bTheirs : TheirGold > 0 || bTheirs),
			[this, Id = S.id, State = S.state, Most, Each, bTheirs]()
			{
				if (bTogether) { PutIn({false, nullptr, Id, State, false}, Most); return; }
				if (Most <= 1) { Sell(Id, State, 1); return; }
				AshCount::Ask(GetGameInstance(), FString::Printf(TEXT("%s how many?  %s"), bTheirs ? TEXT("Give back") : TEXT("Sell"), *ItemName(*Db(), Id)), Most, 1,
					[this, Each, bTheirs](int32 N)
					{
						const int32 Purse = MerchantGold();
						if (bTheirs) return FString(TEXT("They will know them for their own."));
						return int64(Each) * N > Purse ? FString::Printf(TEXT("For %d gold, all they have (worth %lld)."), Purse, int64(Each) * N) : FString::Printf(TEXT("For %d gold."), Each * N);
					},
					[this, Id, State](int32 N) { Sell(Id, State, N); });
			}});
		Describe(Rows.Last(), SvF(S.id));
		if (bUsed) { Rows.Last().Note = Inv->IsEquipped(SvF(S.id)) ? TEXT("equipped") : TEXT("lit"); Rows.Last().Tone = 0; }
		if (bDear) { Rows.Last().Note = bUsed ? TEXT("equipped, favourite") : TEXT("favourite"); Rows.Last().Tone = 0; }
		Offered(Rows.Last(), false, nullptr, S);
	}
	if (BarterKind != 0 && !Kinds[BarterKind].bHas) { BarterKind = 0; ShowBarter(); return; }  // the last of its kind has gone
	// Both sides by name; what is no thing stands before them.
	const auto Named = [](const FAshRow& R) { return R.Label.Left(R.Label.Find(TEXT(" x"), ESearchCase::CaseSensitive, ESearchDir::FromEnd)); };
	const auto ByName = [&Named](const FAshRow& A, const FAshRow& B) { return Named(A).Compare(Named(B), ESearchCase::IgnoreCase) < 0; };
	Algo::StableSort(MakeArrayView(Rows.GetData() + 1, SellAllAt - 1), ByName);
	Algo::StableSort(MakeArrayView(Rows.GetData() + SellAllAt, Rows.Num() - SellAllAt), ByName);
	TArray<FAshRow> Top;
	if (bTogether)
	{
		const int64 Total = OfferTotal();
		const int64 Paid = FMath::Min(Total, int64(TheirGold));
		const FString Money = Offer.IsEmpty() ? FString(TEXT("choose what to give and to take")) : Total < 0 ? FString::Printf(TEXT("you pay %lld gold"), -Total) : Paid < Total
			? FString::Printf(TEXT("worth %lld, they have only %lld gold"), Total, Paid) : Total > 0 ? FString::Printf(TEXT("you get %lld gold"), Total) : FString(TEXT("nobody pays"));
		Top.Add({FString::Printf(TEXT("Strike the deal: %s"), *Money), 1, !Offer.IsEmpty() && -Total <= PlayerGold(), [this]() { StrikeDeal(); }});
		Top.Add({TEXT("No offer after all: one thing at a time"), 1, true, [this]() { bTogether = false; Offer.Reset(); Message.Reset(); Refresh(); }});
	}
	else
	{
		Top.Add({TEXT("Several things in one offer..."), 1, true, [this]() { bTogether = true; Message.Reset(); Refresh(); }});
		Top.Add({TEXT("Sell everything they buy..."), 1, Saleable(true).Num() > 0, [this]() { AskSellAll(); }});
	}
	Rows.Insert(Top, SellAllAt);
	Window->SetTabs(MoveTemp(Kinds), BarterKind, [this](int32 K) { BarterKind = K; Refresh(); });
	Show(FString::Printf(TEXT("Barter with %s"), *SvF(B->name)),
		FString::Printf(TEXT("Your gold: %d     Their gold: %d     %s     +/-: against what you use now"), PlayerGold(), TheirGold,
			bTogether ? TEXT("Pick what goes into the offer; again to take it out.") : TEXT("Pick an item to buy or sell.")),
		{TEXT("For sale"), TEXT("Your goods")}, MoveTemp(Rows));
}

// ---- Persuasion ----

ash::social::Persuader UAshServicesSubsystem::PlayerPersuader() const
{
	UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
	if (!Cb) return {};
	const ash::combat::Stats& Pc = Cb->PlayerStats();  // as magic has them
	return {Pc.skills[kSpeechcraft], Pc.skills[kMercantile], Pc.attributes[ash::character::Personality], Pc.attributes[ash::character::Luck], Pc.level};
}

ash::social::Persuader UAshServicesSubsystem::NpcPersuader() const
{
	const ash::esm::BaseObject* B = MerchantBase();
	if (!B) return {};
	const ash::combat::Stats S = ash::combat::statsFor(*Db(), *B);
	return {S.skills[kSpeechcraft], S.skills[kMercantile], S.attributes[ash::character::Personality], S.attributes[ash::character::Luck], S.level};
}

void UAshServicesSubsystem::TryPersuade(ash::social::Persuasion How)
{
	using ash::social::Persuasion;
	UAshDialogueSubsystem* Dl = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>();
	if (!Dl || !With.IsValid()) return;
	const ash::social::PersuasionResult Out = ash::social::persuade(How, PlayerPersuader(), NpcPersuader(), FMath::RandRange(0, 99));
	Pay(Out.gold);
	const FString Key = With->Key();
	const int32 Before = Dl->Disposition(With.Get());
	const ash::social::OpinionParts Won = ash::social::opinionParts(How, Out.disposition);
	Dl->DispositionChange.FindOrAdd(Key) += Won.lasting;
	Dl->Impress(With.Get(), float(Won.passing), false);
	Dl->FightChange.FindOrAdd(Key) += Out.fight;
	const TCHAR* Kind = How == Persuasion::Admire ? TEXT("Admire") : How == Persuasion::Intimidate ? TEXT("Intimidate") : How == Persuasion::Taunt ? TEXT("Taunt") : TEXT("Bribe");
	Message = FString::Printf(TEXT("%s %s. Disposition %d -> %d."), Kind, Out.success ? TEXT("succeeded") : TEXT("failed"), Before, Dl->Disposition(With.Get()));
	UE_LOG(LogAshServices, Display, TEXT("%s"), *Message);
	if (UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>(); Ch) Ch->Practice(kSpeechcraft, Out.success ? 0 : 1);
	Dl->SayService(FString::Printf(TEXT("%s %s"), Kind, Out.success ? TEXT("Success") : TEXT("Fail")), Kind);
	// An NPC taunted far enough attacks, and that fight is their doing.
	const ash::esm::BaseObject* B = MerchantBase();
	if (B && How == Persuasion::Taunt && Out.success && B->actor->ai.fight + Dl->FightChange.FindRef(Key) >= 80)
	{
		UAshReferenceComponent* R = With.Get();
		Dl->End();
		if (UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>()) Cb->Provoke(R->GetOwner());
		return;
	}
	Refresh();
}

void UAshServicesSubsystem::ShowPersuade()
{
	using ash::social::Persuasion;
	UAshDialogueSubsystem* Dl = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>();
	const ash::esm::BaseObject* B = MerchantBase();
	if (!B || !Dl) { Close(); return; }
	if (AshRules::IsNew(EAshRule::Persuasion)) { ShowTalk(); return; }
	const struct { const TCHAR* Label; Persuasion How; int32 Cost; } Options[] = {
		{TEXT("Admire"), Persuasion::Admire, 0}, {TEXT("Intimidate"), Persuasion::Intimidate, 0}, {TEXT("Taunt"), Persuasion::Taunt, 0},
		{TEXT("Bribe 10 gold"), Persuasion::Bribe10, 10}, {TEXT("Bribe 100 gold"), Persuasion::Bribe100, 100}, {TEXT("Bribe 1000 gold"), Persuasion::Bribe1000, 1000}};
	TArray<FAshRow> Rows;
	for (const auto& O : Options)
		Rows.Add({O.Label, 0, PlayerGold() >= O.Cost, [this, How = O.How]() { TryPersuade(How); }});
	Show(FString::Printf(TEXT("Persuade %s"), *SvF(B->name)),
		FString::Printf(TEXT("Disposition: %d     Your gold: %d"), Dl->Disposition(With.Get()), PlayerGold()), {}, MoveTemp(Rows));
}

// A short talk in plain words: what one sees of them, a few things to say, and how it was taken. Three turns, once a day.
void UAshServicesSubsystem::ShowTalk()
{
	using namespace ash::social;
	UAshDialogueSubsystem* Dl = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>();
	const ash::esm::BaseObject* B = MerchantBase();
	const UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>();
	const FString Key = With->Key(), Mark = TEXT("talk:") + Key;  // kept with the other times of dealings
	if (Chat.With != Key) { Chat = {}; Chat.With = Key; }
	const float Now = Clock ? Clock->GetElapsedHours() : 0.f;
	const float* Last = GoldAt.Find(Mark);
	if (Last && Now - *Last >= 24.f) { Chat = {}; Chat.With = Key; }  // another day
	const bool bSpent = Chat.Turns >= 3 || (!Chat.Turns && Last && Now - *Last < 24.f);
	const Persuader Me = PlayerPersuader(), Them = NpcPersuader();
	const Temper T = temperOf(*B->actor);
	const bool bShe = B->actor->flags & ash::esm::kNpcFemale;
	const int32 Seed = int32(GetTypeHash(Key) & 0xffff), Coin = coinFor(T, Them.level);
	TArray<FAshRow> Rows;
	if (!bSpent)
	{
		// The more they know of speaking, the fewer ways to go wrong.
		int32 Worst = -1, Least = 9;
		for (int32 M = 0; M < kManners; ++M)
			if (const int32 How = taken(T, Manner(M), Me.level - Them.level, Chat.Said[M]); How < Least) { Least = How; Worst = M; }
		for (int32 M = 0; M < kManners; ++M)
		{
			if (M == Worst && Me.speechcraft >= 50) continue;
			FString Line = AshTalk::Say(Manner(M), Seed + Chat.Turns);
			if (Manner(M) == Manner::Coin) Line += FString::Printf(TEXT("  (%d gold)"), Coin);
			Rows.Add({Line, 0, Manner(M) != Manner::Coin || PlayerGold() >= Coin, [this, M]() { SayIt(M); }});
		}
		if (!Chat.Turns) Rows.Add({TEXT("Say whatever comes to mind (your skill decides)"), 0, true, [this, Mark, Now]() { Chat.Turns = 3; GoldAt.Add(Mark, Now); TryPersuade(Persuasion::Admire); }});
	}
	Rows.Add({TEXT("Provoke ") + FString(bShe ? TEXT("her") : TEXT("him")), 0, true, [this]() { TryPersuade(Persuasion::Taunt); }});
	FString Head = bSpent ? FString(TEXT("You have said what there is to say for today.")) : Chat.Turns ? FString() : AshTalk::Look(T, bShe, Seed);
	if (!bSpent && !Chat.Turns && Me.speechcraft >= 25) Head += TEXT(" ") + AshTalk::Hint(T, bShe);
	if (!Head.IsEmpty()) Head += TEXT("\n");
	Show(FString::Printf(TEXT("Talk with %s"), *SvF(B->name)), Head + FString::Printf(TEXT("Disposition: %d     Your gold: %d"), Dl->Disposition(With.Get()), PlayerGold()), {}, MoveTemp(Rows));
}

void UAshServicesSubsystem::SayIt(int32 What)
{
	using namespace ash::social;
	UAshDialogueSubsystem* Dl = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>();
	const ash::esm::BaseObject* B = MerchantBase();
	if (!Dl || !B || What < 0 || What >= kManners || Chat.Turns >= 3) return;
	const Persuader Me = PlayerPersuader(), Them = NpcPersuader();
	const Temper T = temperOf(*B->actor);
	const FString Key = With->Key();
	int32 How = taken(T, Manner(What), Me.level - Them.level, Chat.Said[What]++);
	const int32 Seed = int32(GetTypeHash(Key) & 0xffff) + Chat.Turns;
	const bool bMended = How < 0 && Me.speechcraft >= 75 && !Chat.bMended;  // a master takes one wrong word back
	if (bMended) Chat.bMended = true;
	const int32 By = bMended ? 0 : opinionOf(How, Me, Them);
	if (Manner(What) == Manner::Coin && How >= 0) Pay(coinFor(T, Them.level));  // what offends is not taken
	const int32 Before = Dl->Disposition(With.Get());
	OpinionParts Won = opinionParts(Manner(What) == Manner::Threat ? Persuasion::Intimidate : Persuasion::Admire, By);
	if (By > 0 && AshPerks::Has(GetGameInstance(), AshPerks::Speechcraft, 100)) Won = {By, 0};
	Dl->DispositionChange.FindOrAdd(Key) += Won.lasting;
	Dl->Impress(With.Get(), float(Won.passing), false);
	++Chat.Turns;
	const UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>();
	GoldAt.Add(TEXT("talk:") + Key, Clock ? Clock->GetElapsedHours() : 0.f);
	if (UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>()) Ch->Practice(kSpeechcraft, How > 0 ? 0 : 1);
	Message = AshTalk::Answer(T, How, Seed) + (bMended ? TEXT("\nYou mend it before it is quite out.") : TEXT("")) + FString::Printf(TEXT("\n%s Disposition %d -> %d."),
		How >= 2 ? TEXT("That went down very well.") : How == 1 ? TEXT("That did some good.") : How == 0 ? TEXT("That made little difference.") : How == -1 ? TEXT("That was not well taken.") : TEXT("That was the wrong thing to say."), Before, Dl->Disposition(With.Get()));
	UE_LOG(LogAshServices, Display, TEXT("%s"), *Message);
	// Whoever is quick with their fists does not take threats from everybody.
	if (Manner(What) == Manner::Threat && How == -2 && (Dl->FightChange.FindOrAdd(Key) += 15) + B->actor->ai.fight >= 80)
	{
		UAshReferenceComponent* R = With.Get();
		Dl->End();
		if (UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>()) Cb->Provoke(R->GetOwner());
		return;
	}
	Refresh();
}

// ---- Training ----

void UAshServicesSubsystem::ShowTraining()

{
	const ash::esm::BaseObject* B = MerchantBase();
	UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
	if (!B || !Ch) { Close(); return; }
	const ash::esm::WorldDatabase& D = *Db();
	const ash::combat::Stats Theirs = ash::combat::statsFor(D, *B);
	const ash::character::Character& Pc = Ch->Pc();
	TArray<FAshRow> Rows;
	for (const int32 Skill : ash::social::trainingSkills(Theirs.skills))
	{
		const int32 Mine = Pc.skills[Skill];
		const int32 Attribute = Skill < int32(D.skills().size()) ? D.skills()[Skill].attribute : -1;
		const int32 Cost = Price(ash::social::trainingCost(D, Mine), true);
		FString Why;
		if (Mine >= Theirs.skills[Skill]) Why = TEXT("  (they can teach you no more)");
		else if (Attribute >= 0 && Attribute < ash::character::AttributeCount && Mine >= Pc.attributes[Attribute])
			Why = FString::Printf(TEXT("  (your %s is too low)"), UTF8_TO_TCHAR(ash::character::attributeName(Attribute)));
		Rows.Add({FString::Printf(TEXT("%s %d (teaches to %d)  -  %d gold%s"), UTF8_TO_TCHAR(ash::character::skillName(Skill)), Mine, Theirs.skills[Skill], Cost, *Why), 0,
			Why.IsEmpty() && PlayerGold() >= Cost,
			[this, Skill, Cost]()
			{
				AshFade::Through(GetGameInstance(), [Weak = TWeakObjectPtr<UAshServicesSubsystem>(this), Skill, Cost]()
				{
					UAshServicesSubsystem* Me = Weak.Get();
					UAshCharacterSubsystem* C = Me ? Me->GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>() : nullptr;
					if (!C || !Me->IsOpen() || Me->Current != TEXT("training") || Me->PlayerGold() < Cost) return FString();
					Me->Pay(Cost);
					Me->SetMerchantGold(Me->MerchantGold() + Cost);
					C->RaiseSkill(Skill);
					AshLua::Risen(Skill, TEXT("trainer"));
					if (UAshClockSubsystem* Clock = Me->GetGameInstance()->GetSubsystem<UAshClockSubsystem>()) Clock->AdvanceHours(2.f);
					Me->Message = FString::Printf(TEXT("After two hours, your %s is %d."), UTF8_TO_TCHAR(ash::character::skillName(Skill)), C->Pc().skills[Skill]);
					Me->Refresh();
					return FString(TEXT("2 hours pass"));
				});
			}});
	}
	Show(FString::Printf(TEXT("Training with %s"), *SvF(B->name)), FString::Printf(TEXT("Your gold: %d     A session takes two hours."), PlayerGold()), {}, MoveTemp(Rows));
}

// ---- Spells for sale ----

void UAshServicesSubsystem::ShowSpells()
{
	const ash::esm::BaseObject* B = MerchantBase();
	UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
	UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
	if (!B || !Mg || !Ch) { Close(); return; }
	const ash::esm::WorldDatabase& D = *Db();
	const float Mult = D.gameFloat("fSpellValueMult", 10.f);
	TArray<FAshRow> Rows;
	for (const std::string& Id : AshSpellsOf(D, *B))
	{
		const ash::esm::SpellData* Sp = D.findSpell(Id);
		const FString Spell = SvF(Id).ToLower();
		if (!Sp || Sp->type != ash::magic::kSpell || Mg->Knows(Spell)) continue;
		FString What;
		for (const ash::esm::MagicEffect& E : Sp->effects) What += (What.IsEmpty() ? TEXT("") : TEXT(", ")) + SvF(ash::magic::describe(E));
		const int32 Cost = Price(FMath::Max(1, FMath::RoundToInt(ash::magic::baseCost(D, *Sp) * Mult)), true);
		const int32 Magicka = ash::magic::castCost(D, *Sp, Ch->Pc().skills[ash::magic::schoolSkill(ash::magic::schoolOf(D, Sp->effects))]);
		const FString Name = SvF(Sp->name.empty() ? Sp->id : Sp->name);
		const bool bWorks = UAshMagicSubsystem::Works(Sp->effects);
		if (!bWorks) What += TEXT("  (not working yet)");
		Rows.Add({FString::Printf(TEXT("%s  -  %d gold (%d magicka)  %s"), *Name, Cost, Magicka, *What), 0, bWorks && PlayerGold() >= Cost,
			[this, Spell, Name, Cost]()
			{
				UAshMagicSubsystem* M = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
				if (!M || PlayerGold() < Cost) return;
				Pay(Cost);
				SetMerchantGold(MerchantGold() + Cost);
				M->Learn(Spell);
				Message = FString::Printf(TEXT("You learn %s."), *Name);
				Refresh();
			}});
	}
	Show(FString::Printf(TEXT("Spells from %s"), *SvF(B->name)), FString::Printf(TEXT("Your gold: %d"), PlayerGold()), {}, MoveTemp(Rows));
}

// ---- Travel ----

void UAshServicesSubsystem::ShowTravel()
{
	const ash::esm::BaseObject* B = MerchantBase();
	APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController();
	if (!B || !PC || !PC->GetPawn()) { Close(); return; }
	const ash::esm::WorldDatabase& D = *Db();
	const FVector Here = PC->GetPawn()->GetActorLocation();
	const std::array<float, 3> From{float(Here.X / AshConvert::DefaultUnitScale), float(-Here.Y / AshConvert::DefaultUnitScale), float(Here.Z / AshConvert::DefaultUnitScale)};
	TArray<FAshRow> Rows;
	TArray<FAshStop> Stops;
	const UAshQuestSubsystem* Ways = GetGameInstance()->GetSubsystem<UAshQuestSubsystem>();
	for (const ash::esm::DoorDestination& To : B->actor->travel)
	{
		const bool bInterior = !To.cell.empty();
		const ash::social::Journey J = ash::social::journey(D, From, To.pos, bInterior);
		const int32 Cost = Price(J.cost, true);
		FString Where = SvF(To.cell);
		if (!bInterior)
		{
			const ash::esm::MergedCell* Cell = D.findExterior(FMath::FloorToInt(To.pos[0] / ash::esm::kCellSize), FMath::FloorToInt(To.pos[1] / ash::esm::kCellSize));
			Where = Cell && !Cell->header.name.empty() ? SvF(Cell->header.name) : TEXT("the wilderness");
		}
		// On the map: there, or at the door of the house.
		FVector2D At(To.pos[0], To.pos[1]);
		if (!bInterior || (Ways && Ways->DoorOf(Where, At))) Stops.Add({Where, At, Rows.Num(), PlayerGold() >= Cost});
		Rows.Add({FString::Printf(TEXT("%s  -  %d gold"), *Where, Cost), 0, PlayerGold() >= Cost,
			[this, To, Cost, Hours = J.hours, Where]()
			{
				APlayerController* Who = GetGameInstance()->GetFirstLocalPlayerController();
				UAshTravelSubsystem* T = GetGameInstance()->GetSubsystem<UAshTravelSubsystem>();
				if (!Who || !T || PlayerGold() < Cost) return;
				Pay(Cost);
				if (UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>()) Clock->AdvanceHours(float(Hours));
				UE_LOG(LogAshServices, Display, TEXT("Travel to %s: %d gold, %d hours"), *Where, Cost, Hours);
				if (UAshDialogueSubsystem* Dl = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>()) Dl->End();
				T->Journey(Who, To.cell.empty() ? FAshCellBuilder::ExteriorMap() : FAshCellBuilder::InteriorMap(SvF(To.cell)),
					FAshCellBuilder::DoorArrival(To), Where);
			}});
	}
	if (UAshMapSubsystem* Maps = GetGameInstance()->GetSubsystem<UAshMapSubsystem>(); Maps && Window.IsValid())
	{
		const TSharedPtr<SAshTravelMap> Map = Maps->TravelMap(MoveTemp(Stops), SAshListWindow::SideSize());
		if (Map)
		{
			const TWeakPtr<SAshListWindow> List = Window;
			Map->InHand = [List]() { const TSharedPtr<SAshListWindow> W = List.Pin(); return W ? W->InHand() : INDEX_NONE; };
			Map->Choose = [List](int32 Row) { if (const TSharedPtr<SAshListWindow> W = List.Pin()) W->Pick(Row); };
		}
		TravelMap = Map;
		Window->SetSide(Map);
	}
	Show(FString::Printf(TEXT("Travel with %s"), *SvF(B->name)), FString::Printf(TEXT("Your gold: %d"), PlayerGold()), {}, MoveTemp(Rows));
}

// ---- The player's spells ----

// ---- Alchemy ----

namespace
{
struct FBrewing
{
	ash::magic::Alchemist Who;
	std::vector<const ash::esm::IngredientData*> Parts;
	std::vector<ash::esm::MagicEffect> Result;
};

FBrewing BrewingWith(UGameInstance* GI, const ash::esm::WorldDatabase& D, const TArray<FString>& Picked)
{
	FBrewing B;
	UAshCharacterSubsystem* Ch = GI->GetSubsystem<UAshCharacterSubsystem>();
	UAshInventorySubsystem* Inv = GI->GetSubsystem<UAshInventorySubsystem>();
	if (!Ch || !Inv) return B;
	B.Who.skill = Ch->Pc().skills[16];
	B.Who.intelligence = Ch->Pc().attributes[ash::character::Intelligence];
	B.Who.luck = Ch->Pc().attributes[ash::character::Luck];
	// The best of each piece of apparatus carried.
	for (const ash::items::ItemStack& S : Inv->PlayerInventory().stacks())
		if (const ash::esm::BaseObject* O = D.findItem(S.id); O && O->apparatusType && O->item)
		{
			float* Slot = *O->apparatusType == 0 ? &B.Who.mortar : *O->apparatusType == 1 ? &B.Who.alembic : *O->apparatusType == 2 ? &B.Who.calcinator : &B.Who.retort;
			*Slot = FMath::Max(*Slot, O->item->quality);
		}
	for (const FString& Id : Picked)
		if (const ash::esm::BaseObject* O = D.findItem(SvS(Id)); O && O->ingredient) B.Parts.push_back(&*O->ingredient);
	B.Result = ash::magic::brew(B.Parts, B.Who, [&D](int32 Effect)
	{
		return Effect >= 0 && Effect < int32(D.magicEffects().size()) ? D.magicEffects()[Effect].baseCost : 1.f;
	});
	return B;
}
}  // namespace

void UAshServicesSubsystem::ShowAlchemy()
{
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	if (!Inv) { Close(); return; }
	const ash::esm::WorldDatabase& D = *Db();
	const FBrewing B = BrewingWith(GetGameInstance(), D, Ingredients);
	const int32 Known = ash::magic::knownEffects(B.Who.skill);
	TArray<FAshRow> Rows;
	TSet<FString> Listed;
	for (const ash::items::ItemStack& S : Inv->PlayerInventory().stacks())
	{
		const ash::esm::BaseObject* O = D.findItem(S.id);
		const FString Id = SvF(S.id).ToLower();
		if (!O || !O->ingredient || Listed.Contains(Id)) continue;
		Listed.Add(Id);
		FString What;
		for (int32 I = 0; I < Known; ++I)
			if (O->ingredient->effects[I] >= 0)
				What += (What.IsEmpty() ? TEXT("") : TEXT(", ")) + FString(UTF8_TO_TCHAR(ash::magic::effectName(O->ingredient->effects[I])));
		const bool bPicked = Ingredients.Contains(Id);
		Rows.Add({FString::Printf(TEXT("%s%s (%d)  %s"), bPicked ? TEXT("> ") : TEXT(""), *Inv->DisplayName(Id), Inv->PlayerInventory().count(S.id), *What), 0,
			bPicked || Ingredients.Num() < 4, [this, Id]()
			{
				if (!Ingredients.Remove(Id)) Ingredients.Add(Id);
				PotionName.Reset();  // another potion
				Message.Reset();
				Refresh();
			}});
	}
	for (const ash::esm::MagicEffect& E : B.Result) Rows.Add({SvF(ash::magic::describe(E)), 1, false, nullptr});
	if (B.Result.empty())
		Rows.Add({Ingredients.Num() < 2 ? FString(TEXT("Pick two to four ingredients.")) : FString(TEXT("These share no effect.")), 1, false, nullptr});
	if (!B.Result.empty())
		Rows.Add({PotionName.IsEmpty() ? FString(TEXT("Give it a name")) : FString::Printf(TEXT("Name: %s"), *PotionName), 1, true, [this]()
		{
			AshWrite::FQuestion Q;
			Q.Title = TEXT("What shall it be called?");
			Q.Text = PotionName;
			Q.Max = 31;
			Q.Yes = TEXT("OK");
			Q.Done = [this](const FString& Words) { PotionName = Words; Refresh(); };
			AshWrite::Ask(GetGameInstance(), MoveTemp(Q));
		}});
	Rows.Add({TEXT("Make the potion"), 1, !B.Result.empty(), [this]() { Brew(); }});
	Show(TEXT("Alchemy"), B.Who.mortar <= 0.f ? FString(TEXT("You need a mortar and pestle.")) : Message.IsEmpty() ? FString(TEXT("Ingredients that share an effect make a potion of it.")) : Message,
		{TEXT("Your ingredients"), TEXT("The potion")}, MoveTemp(Rows));
}

void UAshServicesSubsystem::Brew()
{
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
	if (!Inv || !Ch) return;
	const FBrewing B = BrewingWith(GetGameInstance(), *Db(), Ingredients);
	if (B.Result.empty()) return;
	for (const FString& Id : Ingredients)
		if (!Inv->PlayerInventory().remove(SvS(Id), 1)) return;
	const std::string Potion = ash::magic::potionId(B.Result, SvS(PotionName));
	Inv->PlayerInventory().add(Potion, AshPerks::Has(GetGameInstance(), AshPerks::Alchemy, 50) ? 2 : 1); AshTone::Play(GetGameInstance(), TEXT("potion success"));
	Message = FString::Printf(TEXT("You make %s%s."), PotionName.IsEmpty() ? TEXT("a ") : TEXT(""), *Inv->DisplayName(SvF(Potion)));
	UE_LOG(LogAshServices, Display, TEXT("%s (%s)"), *Message, *SvF(Potion));
	Ch->Practice(16, 0);
	// What has run out leaves the pot.
	Ingredients.RemoveAll([Inv](const FString& Id) { return Inv->PlayerInventory().count(SvS(Id)) <= 0; });
	Refresh();
}

// ---- Mounts ----

void UAshServicesSubsystem::ShowMounts()
{
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	if (!Inv) { Close(); return; }
	TArray<FAshRow> Rows;
	const int32 Guar = Price(900, true), Saddle = Price(150, true);
	Rows.Add({FString::Printf(TEXT("A guar, broken in and saddled  -  %d gold"), Guar), 0, PlayerGold() >= Guar, [this, Guar]()
	{
		if (PlayerGold() < Guar) return;
		Pay(Guar);
		SetMerchantGold(MerchantGold() + Guar);
		AshRide::Give(this, TEXT("guar"));
		const bool bOut = FAshCellBuilder::IsExteriorUrl(GetGameInstance()->GetWorld());
		if (bOut) AshRide::Call(this);
		Message = bOut ? TEXT("It is being brought. It runs as fast as you do, and carries for you. ") + AshRide::HowToCall() : TEXT("It waits outside. ") + AshRide::HowToCall();
		Refresh();
	}});
	Rows.Add({FString::Printf(TEXT("A saddle  -  %d gold"), Saddle), 0, PlayerGold() >= Saddle, [this, Inv, Saddle]()
	{
		if (PlayerGold() < Saddle) return;
		Pay(Saddle);
		SetMerchantGold(MerchantGold() + Saddle);
		Inv->PlayerInventory().add(SvS(AshRide::kSaddle), 1);
		Message = TEXT("For a wild one. Keep it still, by a spell or your fists, and put it on. An alit is fast, a kagouti faster.");
		Refresh();
	}});
	// What keeps a wild one still, for who has no spell for it (the owner, 2 January 2027). The original has no scroll that calms beasts.
	for (const auto& [Id, What] : {TPair<const TCHAR*, const TCHAR*>(TEXT("sc_psychicprison"), TEXT("It holds a beast where it is for half a minute. Read it, go there and put the saddle on.")),
			TPair<const TCHAR*, const TCHAR*>(TEXT("sc_lesserdomination"), TEXT("It makes a beast obey for a while, and it lets you put the saddle on."))})
	{
		const ash::esm::BaseObject* Scroll = Db()->findItem(SvS(Id));
		if (!Scroll || !Scroll->item) continue;
		const int32 Cost = Price(Scroll->item->value, true);
		Rows.Add({FString::Printf(TEXT("%s  -  %d gold"), *SvF(Scroll->name), Cost), 0, PlayerGold() >= Cost, [this, Inv, Cost, Id = FString(Id), What = FString(What)]()
		{
			if (PlayerGold() < Cost) return;
			Pay(Cost);
			SetMerchantGold(MerchantGold() + Cost);
			Inv->PlayerInventory().add(SvS(Id), 1);
			Message = What;
			Refresh();
		}});
	}
	Show(TEXT("Mounts"), FString::Printf(TEXT("Your gold: %d"), PlayerGold()), {TEXT("For sale")}, MoveTemp(Rows));
}

// ---- Repair ----

void UAshServicesSubsystem::ShowRepair()
{
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>();
	if (!Inv || !State) { Close(); return; }
	const ash::esm::WorldDatabase& D = *Db();
	TArray<FAshRow> Rows;
	TSet<FString> Listed;
	int32 Total = 0;
	for (const ash::items::ItemStack& S : Inv->PlayerInventory().stacks())
	{
		const FString Id = SvF(S.id).ToLower();
		const float Condition = AshWear::Mends(GetGameInstance(), Id) ? AshWear::Condition(GetGameInstance(), Id) : 1.f;
		const ash::esm::BaseObject* Item = D.findItem(S.id);
		if (!Item || Condition >= 1.f || Listed.Contains(Id)) continue;
		Listed.Add(Id);
		// The whole of a ruined thing costs half what it is worth (I).
		const int32 Fee = Price(FMath::Max(1, FMath::CeilToInt(Item->item->value * 0.5f * (1.f - Condition))), true);
		Rows.Add({FString::Printf(TEXT("%s  %d%%  -  %d gold"), *ItemName(D, S.id), FMath::RoundToInt(Condition * 100.f), Fee), 0, PlayerGold() >= Fee,
			[this, Id, Fee]()
			{
				UAshReferenceState* RS = GetGameInstance()->GetSubsystem<UAshReferenceState>();
				if (!RS || PlayerGold() < Fee) return;
				Pay(Fee);
				SetMerchantGold(MerchantGold() + Fee);
				RS->ItemWear.Remove(Id);
				Message = FString::Printf(TEXT("%s is as good as new."), *ItemName(*Db(), SvS(Id)));
				Refresh();
			}});
		if (Inv->IsEquipped(SvF(S.id))) Rows.Last().Note = TEXT("equipped");
		Total += Fee;
	}
	// All of it at once (the owner's wish, 1 January 2027).
	if (Rows.Num() > 1)
		Rows.Insert({FString::Printf(TEXT("Repair everything  -  %d gold"), Total), 0, PlayerGold() >= Total,
			[this, All = Listed.Array(), Total]()
			{
				UAshReferenceState* RS = GetGameInstance()->GetSubsystem<UAshReferenceState>();
				if (!RS || PlayerGold() < Total) return;
				Pay(Total);
				SetMerchantGold(MerchantGold() + Total);
				for (const FString& Id : All) RS->ItemWear.Remove(Id);
				Message = FString::Printf(TEXT("All %d things are as good as new."), All.Num());
				Refresh();
			}}, 0);
	const FString Status = FString::Printf(TEXT("Your gold: %d%s"), PlayerGold(), Rows.IsEmpty() ? TEXT("     Nothing needs repair.") : TEXT(""));
	Show(TEXT("Repair"), Status,
		{TEXT("Damaged")}, MoveTemp(Rows));
}

void UAshServicesSubsystem::ShowMend()
{
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	if (!Inv || Inv->PlayerInventory().count(SvS(Hammer)) <= 0) { Close(); return; }  // the hammer broke
	TArray<FAshRow> Rows;
	TSet<FString> Listed;
	for (const ash::items::ItemStack& S : Inv->PlayerInventory().stacks())
	{
		const FString Id = SvF(S.id).ToLower();
		const float Condition = AshWear::Mends(GetGameInstance(), Id) ? AshWear::Condition(GetGameInstance(), Id) : 1.f;
		if (!AshWear::Mends(GetGameInstance(), Id) || Condition >= AshWear::MendsTo(GetGameInstance()) - 0.005f || Listed.Contains(Id)) continue;
		Listed.Add(Id);
		Rows.Add({FString::Printf(TEXT("%s  %d%%"), *ItemName(*Db(), S.id), FMath::RoundToInt(Condition * 100.f)), 0, true,
			[this, Id]() { AshWear::Repair(GetGameInstance(), Hammer, Id); Refresh(); }});
		if (Inv->IsEquipped(SvF(S.id))) Rows.Last().Note = TEXT("equipped");
	}
	int32 Left = 0, Most = 0;
	AshWear::Uses(GetGameInstance(), Inv->Held(Hammer), Left, Most);
	// (before the rows are handed over: in the call itself they were gone already)
	const FString Status = Rows.IsEmpty() ? FString(TEXT("Nothing needs repair.")) : FString::Printf(TEXT("Choose what to work on. Your %s has %d of %d uses left."), *ItemName(*Db(), SvS(Hammer)), Left, Most);
	Show(TEXT("Repair"), Status, {TEXT("Damaged")}, MoveTemp(Rows));
}

// ---- Rest and level-up ----

bool UAshServicesSubsystem::OnFirmGround() const
{
	UWorld* W = GetGameInstance()->GetWorld();
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	const AAshPlayerCharacter* P = PC ? Cast<AAshPlayerCharacter>(PC->GetPawn()) : nullptr;
	if (!P) return true;
	if (P->IsSwimming()) return false;
	if (P->GetCharacterMovement()->IsMovingOnGround()) return true;
	// Between two steps, or a hand's breadth above the floor: near enough.
	FHitResult Floor;
	const FCollisionQueryParams Q(NAME_None, false, P);
	const FVector At = P->GetActorLocation();
	// Who has just come into a place may still be settling on its floor.
	const float Near = P->GetCharacterMovement()->IsFalling() ? 220.f : 60.f;
	return W->LineTraceSingleByChannel(Floor, At, At - FVector(0, 0, P->GetSimpleCollisionHalfHeight() + Near), ECC_Pawn, Q);
}

bool UAshServicesSubsystem::MaySleep() const
{
	UWorld* W = GetGameInstance()->GetWorld();
	const APawn* P = W && W->GetFirstPlayerController() ? W->GetFirstPlayerController()->GetPawn() : nullptr;
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	const ash::esm::WorldDatabase* D = Db();
	if (!P || !Sc || !D || bInBed) return true;
	const float Size = 8192.f * AshConvert::DefaultUnitScale;
	const ash::esm::MergedCell* Cell = FAshCellBuilder::UrlCell(W).IsEmpty()
		? D->findExterior(FMath::FloorToInt(P->GetActorLocation().X / Size), FMath::FloorToInt(-P->GetActorLocation().Y / Size))
		: D->findInterior(TCHAR_TO_UTF8(*Sc->CurrentCellName()));
	return !Cell || !(Cell->header.flags & 0x4);
}

int32 UAshServicesSubsystem::HoursToRest() const
{
	UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
	const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
	if (!Cb) return 0;
	const ash::combat::Stats& S = Cb->PlayerStats();
	float Hours = S.fatigue < S.maxFatigue * 0.99f ? 1.f : 0.f;  // any sleep mends that
	if (const float Heal = HealthPerHour(S); Heal > 0.f) Hours = FMath::Max(Hours, (S.maxHealth - S.health) / Heal);
	if (const float Focus = MagickaPerHour(S); Focus > 0.f && !(Mg && Mg->Total(kStunted) > 0.f)) Hours = FMath::Max(Hours, (S.maxMagicka - S.magicka) / Focus);
	return FMath::Clamp(FMath::CeilToInt(Hours - 0.01f), 0, 24 * 60);
}

void UAshServicesSubsystem::Sleep(int32 Hours)
{
	if (AshFade::HoldsInput()) { Close(); return; }  // hours are passing already
	// Another's bed: trespass, if anybody sees (B-073). Then there is no sleep in it either.
	if (bOthersBed)
		if (UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>())
		{
			const int32 Before = Cb->Bounty;
			Cb->CommitCrime(uint8(ash::combat::Crime::Trespass), nullptr);
			if (Cb->Bounty > Before) { Close(); return; }
		}
	// What came of it, from the black to the light again.
	struct FNight { bool bSlept = false, bWoken = false; };
	const TSharedRef<FNight> Night = MakeShared<FNight>();
	const TWeakObjectPtr<UAshServicesSubsystem> Weak(this);
	AshFade::Through(GetGameInstance(), [Weak, Night, Hours]()
	{
		if (!Weak.IsValid() || !Weak->bResting) return FString();
		Night->bSlept = Weak->MaySleep();  // asked before the bed is left
		Night->bWoken = Weak->Rest(Hours);
		Weak->Close();
		return Weak->Message;
	},
	[Weak, Night]()
	{
		if (!Weak.IsValid()) return;
		UGameInstance* GI = Weak->GetGameInstance();
		if (Night->bWoken) { if (UAshMessageSubsystem* M = GI->GetSubsystem<UAshMessageSubsystem>()) M->Show(TEXT("Something has found you. You wake with a start.")); }
		// Levels earned are taken on waking.
		else if (UAshCharacterSubsystem* Ch = GI->GetSubsystem<UAshCharacterSubsystem>(); Ch && Night->bSlept) Ch->OpenLevelUp();
	});
}

bool UAshServicesSubsystem::Rest(int32 Hours)
{
	const bool bSleep = MaySleep();
	if (UAshReferenceState* RS = GetGameInstance()->GetSubsystem<UAshReferenceState>(); RS && bSleep) RS->SleptFrame = GFrameCounter;  // waiting is not sleeping: no vampire comes of it
	UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
	UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>();
	if (!Cb || !Clock) return false;
	ash::combat::Stats& S = Cb->PlayerStats();
	const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
	// Poison and the like go on at work. Before it is too late one wakes, or stops waiting.
	const float May = Mg ? Mg->HoursOfRest(float(Hours), bSleep ? HealthPerHour(S) : 0.f) : float(Hours);
	const bool bPain = May < float(Hours) - 0.01f;
	const bool bWoken = !bPain && WakeToCreature(Hours);
	const float Passed = bPain ? May : float(Hours);
	const bool bStunted = Mg && Mg->Total(kStunted) > 0.f;
	Clock->AdvanceHours(Passed);
	if (bSleep) S.health = FMath::Min(S.maxHealth, S.health + HealthPerHour(S) * Passed);
	if (bSleep && !bStunted) S.magicka = FMath::Min(S.maxMagicka, S.magicka + MagickaPerHour(S) * Passed);
	// What comes back by itself does so in hours that pass as well: 120 seconds of play each.
	if (Mg) S.magicka = FMath::Min(FMath::Max(S.maxMagicka, S.magicka), S.magicka + Mg->MagickaReturn() * 120.f * Passed);
	if (bPain)
	{
		Message = bSleep ? TEXT("Pain wakes you: something is eating at your health.") : TEXT("You cannot wait: something is eating at your health.");
		UE_LOG(LogAshServices, Display, TEXT("Rest broken off after %.2f h of %d: health %d/%d"), Passed, Hours, int32(S.health), int32(S.maxHealth));
		return false;
	}
	S.fatigue = S.maxFatigue;
	Message = FString::Printf(TEXT("%d hour%s"), Hours, Hours > 1 ? TEXT("s pass") : TEXT(" passes"));
	UE_LOG(LogAshServices, Display, TEXT("%s: %s, health %d/%d"), bSleep ? TEXT("Slept") : TEXT("Waited"), *Message, int32(S.health), int32(S.maxHealth));
	return bWoken;
}

bool UAshServicesSubsystem::WakeToCreature(int32& Hours)
{
	UWorld* W = GetGameInstance()->GetWorld();
	APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	const APawn* P = PC ? PC->GetPawn() : nullptr;
	const ash::esm::WorldDatabase* D = Db();
	if (!P || !D || Hours < 1) return false;
	for (TActorIterator<AAshWorldStreamer> It(W); It; ++It)
	{
		const FIntPoint C = It->CellAt(P->GetActorLocation());
		const ash::esm::MergedCell* Cell = D->findExterior(C.X, C.Y);
		if (!Cell || !Cell->header.name.empty()) return false;  // not in a town
		const ash::esm::Region* Region = D->findRegion(Cell->header.region);
		const ash::esm::BaseObject* Beast = Region && !Region->sleepCreature.empty() ? D->findBase(Region->sleepCreature) : nullptr;
		// One night in four (I).
		if (!Beast || (!AshChance::Comes(25) && !FParse::Param(FCommandLine::Get(), TEXT("AshAlwaysWake")))) return false;
		// The region names a list: roll it, so that the visitor is itself, with its own name and belongings (D113).
		if (Beast->type == ash::esm::BaseType::LeveledCreature)
		{
			UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
			ash::items::Rng Rng{uint64(FPlatformTime::Cycles64())};
			Beast = D->findBase(ash::items::pickLeveled(*D, *Beast, Ch ? Ch->Pc().level : 1, Rng));
			if (!Beast) return false;
		}
		ash::esm::CellRef Ref;
		Ref.refNum = 0x7F000000u + uint32(FMath::Rand() & 0xFFFFFF);
		Ref.baseId = Beast->id;
		const float Scale = AshConvert::DefaultUnitScale;
		const FVector At = P->GetActorLocation() - P->GetActorForwardVector() * 350.f;
		Ref.pos = {float(At.X) / Scale, -float(At.Y) / Scale, float(At.Z) / Scale};
		AActor* Spawned = AshSpawnActor(W, Ref, *Beast, Cell->header, UTF8_TO_TCHAR(Region->name.c_str()));
		if (!Spawned) return false;
		Hours = FMath::RandRange(1, Hours);
		UE_LOG(LogAshServices, Display, TEXT("Woken after %d h by %s"), Hours, UTF8_TO_TCHAR(Beast->id.c_str()));
		WokenBy = UTF8_TO_TCHAR(Beast->id.c_str());
		if (UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>()) Cb->Provoke(Spawned);
		return true;
	}
	return WakeToDweller(Hours);
}

// Under a roof there is no region to send anybody: whoever lives there and would attack comes by, one rest in four (I). Where they are
// all dead one sleeps in peace.
bool UAshServicesSubsystem::WakeToDweller(int32& Hours)
{
	UWorld* W = GetGameInstance()->GetWorld();
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	const APawn* P = PC ? PC->GetPawn() : nullptr;
	UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
	const UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>();
	if (!P || !Cb || !State || FAshCellBuilder::UrlCell(W).IsEmpty()) return false;
	UAshCombatComponent* Who = nullptr;
	const UAshReferenceComponent* Whose = nullptr;
	float Near = 0.f;
	for (UAshCombatComponent* C : UAshCombatComponent::All(W))
	{
		const UAshReferenceComponent* R = C->GetOwner() ? C->GetOwner()->FindComponentByClass<UAshReferenceComponent>() : nullptr;
		if (!R || C->IsDead() || C->bSwims || C->IsFighting() || R->IsDisabled() || State->Companions.Contains(R->Key()) || !Cb->WouldAttackPlayer(C->GetStats(), 0.f)) continue;
		const float Far = float(FVector::Dist(C->GetOwner()->GetActorLocation(), P->GetActorLocation()));
		if (!Who || Far < Near) { Who = C; Whose = R; Near = Far; }
	}
	if (!Who || (!AshChance::Comes(25) && !FParse::Param(FCommandLine::Get(), TEXT("AshAlwaysWake")))) return false;
	// They stand a few steps off, behind first, where there is room and a floor; else they come from where they are.
	FCollisionQueryParams Q(NAME_None, false, P);
	Q.AddIgnoredActor(Who->GetOwner());
	const FVector Mid = P->GetActorLocation();
	for (const float Turn : {180.f, 135.f, 225.f, 90.f, 270.f, 45.f, 315.f, 0.f})
	{
		const FVector At = Mid + FRotator(0.f, P->GetActorRotation().Yaw + Turn, 0.f).Vector() * 320.f;
		FHitResult Hit;
		if (W->SweepSingleByChannel(Hit, Mid, At, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(35.f), Q)
			|| !W->LineTraceSingleByChannel(Hit, At, At - FVector(0, 0, 220.f), ECC_Visibility, Q)) continue;
		Who->GetOwner()->SetActorLocation(Hit.ImpactPoint, false, nullptr, ETeleportType::TeleportPhysics);
		break;
	}
	Hours = FMath::RandRange(1, Hours);
	WokenBy = Whose->BaseId.ToString();
	UE_LOG(LogAshServices, Display, TEXT("Woken after %d h by %s, who lives here"), Hours, *WokenBy);
	Cb->Provoke(Who->GetOwner());
	return true;
}

// A slider for the hours and three buttons (the player's choice): until healed, rest, cancel.
void UAshServicesSubsystem::ShowRest()
{
	const UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>();
	UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
	UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
	if (!Clock || !Cb || !Ch) { bResting = false; return; }
	const ash::combat::Stats& S = Cb->PlayerStats();
	const bool bSleep = MaySleep();
	const int32 Need = bSleep ? HoursToRest() : 0, Now = int32(Clock->GetHour());
	AshCount::FQuestion Box;
	Box.Title = bSleep ? TEXT("Rest") : TEXT("Wait (no sleep here)");
	Box.Text = FString::Printf(TEXT("%s\nHealth %d/%d     Magicka %d/%d"), *SAshJournalWindow::WhenText(Clock->GetDay(), float(Clock->GetHour())), int32(S.health), int32(S.maxHealth), int32(S.magicka), int32(S.maxMagicka));
	if (!bSleep)
		Box.Text += FAshCellBuilder::IsUnderSky(GetGameInstance()->GetWorld())
			? TEXT("\nYou may not sleep in the open in a settlement: find a bed. You can wait, but that heals nothing.")
			: TEXT("\nYou may not sleep in this building, unless in a bed that is free. You can wait, but that heals nothing.");
	if (bOthersBed) Box.Text += TEXT("\nThis bed is not yours. If anybody sees you lie down in it, that is a crime.");
	if (Ch->CanLevelUp())
		Box.Text += bSleep ? FString::Printf(TEXT("\nSleeping will bring you to level %d."), Ch->Pc().level + 1)
			: FString::Printf(TEXT("\nYou are ready for level %d: it comes with sleep, not with waiting."), Ch->Pc().level + 1);
	Box.Max = 24;
	Box.Start = 8;
	Box.Big = 6;
	Box.Number = [](int32 N) { return FString::Printf(TEXT("%d hour%s"), N, N > 1 ? TEXT("s") : TEXT("")); };
	Box.Detail = [Now, Need](int32 N)
	{
		return FString::Printf(TEXT("Until %02d:00%s."), (Now + N) % 24, Now + N >= 24 ? TEXT(" tomorrow") : TEXT(""))
			+ (Need ? FString::Printf(TEXT("     Healed after %d hour%s."), Need, Need > 1 ? TEXT("s") : TEXT("")) : FString());
	};
	Box.Yes = bSleep ? TEXT("Rest") : TEXT("Wait");
	Box.Third = bSleep ? TEXT("Until healed") : TEXT("");  // waiting heals nothing
	Box.bThird = Need > 0;
	const TWeakObjectPtr<UAshServicesSubsystem> Weak(this);
	Box.OnThird = [Weak, Need]() { if (Weak.IsValid()) Weak->Sleep(Need); };
	Box.Done = [Weak](int32 N) { if (Weak.IsValid()) Weak->Sleep(N); };
	Box.Refused = [Weak]() { if (Weak.IsValid()) Weak->Close(); };
	UE_LOG(LogAshServices, Display, TEXT("== %s | %s"), *Box.Title, *Box.Text.Replace(TEXT("\n"), TEXT(" | ")));
	AshCount::Ask(GetGameInstance(), MoveTemp(Box));
}

// Ash.Service <persuade|barter|training|travel|rest>, Ash.Pick <row>, Ash.Done; Ash.Skill <index> <times> (practice).
static FAutoConsoleCommandWithWorldAndArgs GAshServiceCmd(TEXT("Ash.Service"), TEXT("Ash.Service <name>: open a service. Talking: persuade barter training travel spells repair spellmaking enchanting share; alone: rest magic alchemy enchant mend"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		if (UAshServicesSubsystem* S = UAshServicesSubsystem::Get(W); S && A.Num())
			if (!S->Open(A[0])) UE_LOG(LogAshServices, Display, TEXT("Service '%s' not offered"), *A[0]);
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshPickCmd(TEXT("Ash.Pick"), TEXT("Ash.Pick <row>: choose a row (from 0) in the open service's list"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		UAshServicesSubsystem* S = UAshServicesSubsystem::Get(W);
		if (!S || !S->Widget() || A.IsEmpty()) return;
		// By number, or by how the row begins.
		const FString What = FString::Join(A, TEXT(" "));
		const int32 I = What.IsNumeric() ? FCString::Atoi(*What) : S->Widget()->GetRows().IndexOfByPredicate([&](const FAshRow& R) { return R.Label.StartsWith(What); });
		if (!S->Widget()->Pick(I)) UE_LOG(LogAshServices, Display, TEXT("Row %s cannot be picked"), *A[0]);
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshDoneCmd(TEXT("Ash.Done"), TEXT("Ash.Done: close the service window"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* W)
	{
		if (UAshServicesSubsystem* S = UAshServicesSubsystem::Get(W)) S->Close();
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshSkillCmd(TEXT("Ash.Skill"), TEXT("Ash.Skill <0-26> <times>: practise a skill so often, 100 points each time, in the order of the data (0 Block, 26 Hand-to-hand)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		if (UAshCharacterSubsystem* C = UAshCharacterSubsystem::Get(W); C && A.Num() > 1)
			for (int32 I = 0; I < FCString::Atoi(*A[1]); ++I) C->UseSkill(FCString::Atoi(*A[0]), 100.f);
	}));

// Ash.Days <n>: that many days go by where one stands, each with a few frames for the scripts that count them. Nobody rests, heals or is woken.
static FAutoConsoleCommandWithWorldAndArgs GAshDaysCmd(TEXT("Ash.Days"), TEXT("Ash.Days <n>: that many days go by, one after another (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
		const int32 Days = A.Num() ? FMath::Clamp(FCString::Atoi(*A[0]), 1, 2000) : 1;
		if (!GI) return;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Weak = TWeakObjectPtr<UGameInstance>(GI), Here = TWeakObjectPtr<UWorld>(W), Left = Days, Frame = 0](float) mutable
		{
			UAshClockSubsystem* Clock = Weak.IsValid() && Here.IsValid() && Weak->GetWorld() == Here.Get() ? Weak->GetSubsystem<UAshClockSubsystem>() : nullptr;
			if (!Clock) return false;
			if (++Frame % 3) return true;
			Clock->AdvanceHours(24.f);
			return --Left > 0;
		}));
	}));
