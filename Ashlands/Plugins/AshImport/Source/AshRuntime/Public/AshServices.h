// The services NPCs offer (barter, persuasion, training, travel), and resting and levelling up. The rules are in
// ash::social; this moves the items, gold and time.
#pragma once

#include "CoreMinimal.h"
#include <vector>
#include "ash/esm/WorldDatabase.h"
#include "Subsystems/GameInstanceSubsystem.h"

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
	bool IsOpen() const { return Window.IsValid(); }
	SAshListWindow* Widget() const { return Window.Get(); }
	void Rest(int32 Hours, bool bUntilHealed);
	int32 Haggle = 0;  // percent better than the asking price the player is holding out for
	bool Accepts() const;  // whether the merchant takes this deal at that margin
	bool bInBed = false;  // the rest menu was opened from a bed, so sleeping is allowed anywhere
	bool MaySleep() const;  // false where the cell forbids it: time can only be waited out

private:
	void Show(const FString& Title, const FString& Status, const TArray<FString>& Headings, TArray<FAshRow> Rows);
	void Refresh();
	void ShowBarter();
	void ShowPersuade();
	void ShowTraining();
	void ShowTravel();
	void ShowRest();
	// Sleeping in the wilds: the region's sleep creature may find the player (REGN BNAM).
	bool WakeToCreature(int32& Hours);
	void ShowMagic();
	void ShowAlchemy();
	void Brew();
	TArray<FString> Ingredients;  // picked for the next potion (ids)
	void ShowSpells();  // spells for sale
	// Spellmaking and enchanting share one workbench: effects from known spells, each with its own settings.
	struct FDraft { int32 Effect = -1, Skill = -1, Attribute = -1, Magnitude = 1, Duration = 1, Range = 0; };
	TArray<FDraft> Draft;
	FString DraftGem, DraftItem;  // enchanting: the soul (creature id) and the item
	int32 DraftType = -1;         // ENCH type: 1 on strike, 2 when used, 3 constant
	void ShowMaking();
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

	FString Current;                        // the open service
	FString Message;                        // the last outcome, shown in the status line
	TSharedPtr<SAshListWindow> Window;
	TWeakObjectPtr<UAshReferenceComponent> With;
	TMap<FString, int32> Gold;              // merchant gold, by reference key
	TMap<FString, float> GoldAt;            // game hours when it was last changed
};
