// The services NPCs offer (barter, persuasion, training, travel), and resting and levelling up. The rules are in
// ash::social; this moves the items, gold and time.
#pragma once

#include "CoreMinimal.h"
#include <set>
#include <string>
#include <vector>
#include "ash/esm/WorldDatabase.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include "ash/items/Items.h"
#include "ash/social/Social.h"

#include "AshServices.generated.h"

class SAshListWindow;
class UAshReferenceComponent;
struct FAshRow;

UCLASS()
class ASHRUNTIME_API UAshServicesSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
	friend class UAshSaveSubsystem;
public:
	static UAshServicesSubsystem* Get(const UObject* WorldContext);

	// "Persuade", "Barter", "Training", "Travel": with the NPC being talked to. "Rest": on the player's own.
	bool Open(const FString& Service);
	void Close();
	bool IsOpen() const { return Window.IsValid() || MagicMenu.IsValid() || bResting; }
	TSharedPtr<class SAshPagesWindow> MagicMenu;
	TSharedRef<class SAshPagesWindow> MakeMagicMenu();
	SAshListWindow* Widget() const { return Window.Get(); }
	void Sleep(int32 Hours);  // or wait, where one may not: out of sight, behind a fade
	int32 HoursToRest() const;  // of sleep, until health and magicka are full; 0 when they are
	int32 Haggle = 0;  // percent better than the asking price the player is holding out for
	bool Accepts() const;  // whether the merchant takes this deal at that margin
	bool bOthersBed = false;  // and the bed is somebody else's
	bool bInBed = false;  // the rest menu was opened from a bed, so sleeping is allowed anywhere
	// Bought straight off the shelf (the owner's wish, 1 January 2027). Who sells that thing, if they are here, deal in it and are at peace; what all of it
	// costs; and the purchase. False: it is not for sale, or it was not paid for.
	UAshReferenceComponent* SellerOf(const UAshReferenceComponent* Thing) const;
	int32 ShelfPrice(const UAshReferenceComponent* Thing);
	bool BuyHere(UAshReferenceComponent* Thing);
	TWeakPtr<class SAshTravelMap> TravelMap;  // while journeys are chosen
	bool MaySleep() const;  // false where the cell forbids it: time can only be waited out

private:
	void Show(const FString& Title, const FString& Status, const TArray<FString>& Headings, TArray<FAshRow> Rows);
	void Refresh();
	void ShowBarter();
	void Buy(TWeakObjectPtr<UAshReferenceComponent> From, const std::string& Id, const ash::items::StackState& State, bool bRestocks, int32 Cost, int32 N);
	void Sell(const std::string& Id, const ash::items::StackState& State, int32 N);
	bool Theirs(const ash::items::StackState& State) const;  // stolen from the one traded with
	int32 BuyPrice(const ash::esm::BaseObject& Item, const std::string& Id, const std::string& Soul = {});
	// One offer for several kinds of goods: what is picked goes into it, or out again, and one total is agreed on.
	struct FOffered
	{
		bool bBuy = false;
		TWeakObjectPtr<UAshReferenceComponent> From;  // of what is bought: who or what holds it
		std::string Id;
		ash::items::StackState State;
		bool bRestocks = false;
		int32 N = 0;
	};
	TArray<FOffered> Offer;
	bool bTogether = false;
	int32 BarterKind = 0;  // which kind of goods is shown (EAshBagKind); 0: all
	void PutIn(const FOffered& What, int32 Most);
	// What lies about that is theirs, alike with this one; and so many of it bought: they go from the shelf to the player.
	TArray<UAshReferenceComponent*> OnShow(const UAshReferenceComponent* Like) const;
	int32 TakeSold(UAshReferenceComponent* From, const std::string& Id, const ash::items::StackState& State, int32 N);
	int64 OfferTotal();  // gold for the player; below nothing: to pay
	void StrikeDeal();
	int32 Struck = 0, Refused = 0;  // deals and refusals of this visit
	int32 SellPrice(const ash::esm::BaseObject& Item, const std::string& Id, const std::string& Soul = {});
	// Selling everything: what this merchant takes and can pay for, never what is in use. What a quest may still want
	// is left out unless bQuestToo; Wanted hears its names.
	struct FLot { std::string Id; ash::items::StackState State; int32 N = 0, Each = 0; };
	TArray<FLot> Saleable(bool bQuestToo, TArray<FString>* Wanted = nullptr);
	void AskSellAll();
	void SellLots(bool bQuestToo);
	TSharedPtr<std::set<std::string>> QuestIds;  // worked out once, when first needed
	void ShowPersuade();
	void ShowTraining();
	void ShowTravel();
	void ShowRest();
	bool bResting = false;  // from the rest box to the end of the hours
	bool Rest(int32 Hours);  // the hours themselves; true if something woke the player
	// Sleeping in the wilds: the region's sleep creature may find the player (REGN BNAM).
	bool WakeToCreature(int32& Hours);
	bool WakeToDweller(int32& Hours);  // indoors: one of those who live there
	bool OnFirmGround() const;  // neither in the air nor in the water
public:
	FString WokenBy;  // the last visitor of a night outdoors (tests)
private:
	void ShowAlchemy();
	void Brew();
	TArray<FString> Ingredients;  // picked for the next potion (ids)
	FString PotionName;
	void ShowSpells();  // spells for sale
	// Spellmaking and enchanting share one workbench: effects from known spells, each with its own settings.
	struct FDraft { int32 Effect = -1, Skill = -1, Attribute = -1, Least = 10, Most = 10, Seconds = 5, Area = 0, Range = 0; };
	FString DraftName;
	TArray<FDraft> Draft;
	FString DraftGem, DraftItem;  // enchanting: the soul (creature id) and the item
	int32 DraftType = -1;         // ENCH type: 1 on strike, 2 when used, 3 constant
	void ShowMaking();
	void ShowMounts();
	void ShowRepair();  // a smith mends what the player carries
	void ShowMend();    // the player mends with their own hammer
public:
	FString Hammer;     // the one being used (set before Open("Mend"))
private:
	void DraftRows(TArray<struct FAshRow>& Rows);
	std::vector<ash::esm::MagicEffect> DraftEffects(bool bEnchanting) const;
	void MakeSpell();
	void Enchant();
	bool UseGem(class UAshInventorySubsystem& Inv);

	const ash::esm::WorldDatabase* Db() const;
	const ash::esm::BaseObject* MerchantBase() const;
	int32 PlayerGold() const;
	void Pay(int32 Amount);                 // from the player to the speaker
	int32 MerchantGold();                   // restocked a day after it was last used
	void SetMerchantGold(int32 Gold);
	int32 Price(int32 Value, bool bBuying);
	ash::social::Persuader PlayerPersuader() const;
	ash::social::Persuader NpcPersuader() const;
	void TryPersuade(ash::social::Persuasion How);
	TMap<FString, int32> SoldFor;           // what they gave for a thing, to have it back at that (AshPerks); until the game is left
	void ShowTalk();
	void SayIt(int32 What);                 // ash::social::Manner
	struct FTalk { FString With; int32 Turns = 0; int32 Said[5] = {}; bool bMended = false; } Chat;  // the one going on

	FString Current;                        // the open service
	FString Message;                        // the last outcome, shown in the status line
	TSharedPtr<SAshListWindow> Window;
	TWeakObjectPtr<UAshReferenceComponent> With;
	TMap<FString, int32> Gold;              // merchant gold, by reference key
	TMap<FString, float> GoldAt;            // game hours when it was last changed
};
