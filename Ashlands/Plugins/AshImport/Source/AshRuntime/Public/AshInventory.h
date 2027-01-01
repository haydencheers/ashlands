// Items in game (PLAN.md M3; docs/importer.md §10.9): the player's inventory, the contents of containers and
// actors, picking items up, and the inventory / container window. The rules live in ash::items (Items.h).
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include "ash/items/Items.h"

#include "AshInventory.generated.h"

class UAshReferenceComponent;
class SAshBagWindow;
class AAshPortrait;
class UTextureRenderTarget2D;
struct FSlateBrush;
namespace ash::esm { struct BaseObject; class WorldDatabase; }

UCLASS()
class ASHRUNTIME_API UAshInventorySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
	friend class UAshSaveSubsystem;
public:
	static UAshInventorySubsystem* Get(const UObject* WorldContext);

	// The inventory of a holder: the player for null, else a container, NPC or creature reference. A holder's
	// first use builds its contents from its record (NPCO, leveled entries rolled with a seed from its key).
	ash::items::Inventory& InventoryOf(const UAshReferenceComponent* Holder);
	ash::items::Inventory& HolderByKey(const FString& Key);  // for one that is not loaded
	ash::items::Inventory& PlayerInventory() { return Player; }

	// What activation does with a reference that has no script of its own (or whose script calls Activate).
	bool IsItem(const UAshReferenceComponent* R) const;        // carriable: picked up
	bool IsContainer(const UAshReferenceComponent* R) const;   // opened
	bool IsPlant(const UAshReferenceComponent* R) const;       // an organic container: picked, not opened
	// Whether a container or body has anything in it (a respawning one is filled first if it is due).
	bool HoldsSomething(const UAshReferenceComponent* R);
	// Take all a plant holds at once, under the usual rules of theft.
	void Harvest(UAshReferenceComponent* R);
	// Contents already built for a reference key, or null.
	const ash::items::Inventory* InventoryIfBuilt(const FString& Key) const { return Holders.Find(Key); }
	// Pick an item reference up: added to the player, the reference disabled for good.
	bool PickUp(UAshReferenceComponent* R, bool bBought = false);
	bool TakeOrBuy(UAshReferenceComponent* R);  // in a shop, standing: bought
	// Who a reference belongs to, if using it would be theft; empty if it is free to take.
	FString TheftOwner(const UAshReferenceComponent* R) const;
	// Go through a living NPC's pockets (sneaking).
	void OpenPockets(UAshReferenceComponent* R);
	// What E does with an item: books and scrolls open for reading (Take picks them up), anything else is picked up.
	bool ActivateItem(UAshReferenceComponent* R);
	void OpenBook(UAshReferenceComponent* R);
	// A book from the inventory (no reference): read only.
	void OpenBookById(const FString& Id);
	void ShowBook(const FString& Id, UAshReferenceComponent* R);
	// Equipment (M5): what the player wields and wears, by slot: "weapon", "armor<type>", "cloth<type>" (spec/esm.md §4.4).
	// UseItem is a click on an inventory row: weapons, armour and clothing are equipped (again: taken off), books read.
	bool UseItem(const FString& Id);
	// One (or all, up to twenty at a time) onto the ground at the player's feet.
	void DropFromPlayer(const FString& Id, bool bAll);
	void Drop(const FString& Id, int32 Count);
	// The windows' way: a stack asks how many first (AshCount.h). Gold is taken whole.
	void AskMove(bool bToPlayer, const FString& Id);
	void AskDrop(const FString& Id);
	// Worn, wielded or lit.
	bool InUse(const FString& Id) const { return IsEquipped(Id) || (!Lit.IsEmpty() && Lit.Equals(Id, ESearchCase::IgnoreCase)); }
	// How a weapon or piece of armour compares with what is used in its place. False if it is neither, or in use itself.
	// Better is above zero when it is; Words say it in full.
	bool Compare(const FString& Id, int32& Better, FString& Words) const;
	bool Equip(const FString& Id);
	void Unequip(const FString& Id);
	bool IsEquipped(const FString& Id) const;
	// What the data gives a new player, put on.
	void DressNew();
	void TakeOffMisfits();  // shoes on an Argonian
	bool IsKindEquipped(const FString& Id) const;  // as scripts ask: this one, or any of the kind
	// Makes one of these a thing of its own (worn, partly used), wherever it is held; what the player has it in use for follows.
	// Returns its ID; Id itself where it already is one, or is not held.
	void Stolen(const FString& Id, int32 Count, const FString& Whose);  // report the theft
	FString Single(ash::items::Inventory& Of, const FString& Id);
	// What remains of its history: nothing? Then it is like the others of its kind again.
	void Tidy();
	// The ID of what an order for Id would take: a plain one, else the newest single thing of the kind.
	FString Held(const FString& Id) const;
	// Takes one out of a holder, for the world: its ID, with the soul in it noted under that. Empty if none is held.
	FString TakeOut(ash::items::Inventory& Of, const FString& Id);
	FString EquippedWeapon() const;
	// The torch or lantern in hand (empty: none); using one lights it or puts it out.
	const FString& LitLight() const { return Lit; }
	void Burn(float Seconds);  // spends the lit one, which is gone when burnt out
	TArray<FString> EquippedArmor() const;
	int32 WornWorth() const;  // what the clothes and armour the player wears are worth together: how they are seen to be dressed
	FString Lit;
	TMap<FString, float> Burnt;  // seconds used, by light id
	TMap<FString, FString> Equipped;
	const class SAshBookWindow* OpenBookWindow() const { return BookWindow.Get(); }  // tests
	void TakeOpenBook() { if (UAshReferenceComponent* R = OpenBookRef.Get()) { CloseWindow(); TakeOrBuy(R); } }
	// Open a container (or a dead actor, later): the container window. Without one, the player's inventory.
	void OpenContainer(UAshReferenceComponent* R);
	bool HasLid(const UAshReferenceComponent* R) const;
	// What an item does, for hovering over it: damage, protection, enchantment, weight and worth.
	FString ItemTip(const FString& Id) const;
	void ToggleInventory();
	bool IsWindowOpen() const { return Window.IsValid() || BookWindow.IsValid(); }
	void CloseWindow();
	const TSharedPtr<SAshBagWindow>& Bag() const { return Window; }
	bool BodyIsOpen() const { return Window.IsValid() && bBody; }
	void KnowAll();  // nothing the player has is new
	void Take(const FString& Id) { Move(true, Id); }  // one row of the open container
	void Stow(const FString& Id) { Move(false, Id, 1); }
	void TakeAll();  // everything from the open container to the player (Take All, E in the window)

	// Item ids as the data spells them ("Gold_001" -> "gold_001"): display name, weight, value.
	FString DisplayName(const FString& Id) const;
	const ash::esm::BaseObject* ItemRecord(const FString& Id) const;

	// The name of what the player looks at, under the crosshair (items with weight and value, doors with their
	// destination). Called from the player tick; hidden while a window has the mouse.
	void UpdateFocus(APlayerController* PC);
	const FString& Focused() const { return FocusText; }

	int32 PlayerLevel = 1;  // until M4: leveled lists roll for level 1
	// Scripted items the player picked up: their scripts keep running while the reference is loaded.
	bool IsCarried(const UAshReferenceComponent* R) const;
	void MarkCarried(const FString& Key) { Carried.Add(Key); }
	const std::vector<ash::items::ItemStack>& PlayerStacks() const { return Player.stacks(); }
	// Tells carried copies of an item's script something happened (OnPCEquip). True if one asks not to be equipped.
	bool NotifyEquip(const FString& Id);
	// A respawned body carries afresh what its record says.
	void ForgetHolder(const FString& Key);  // with what was known of each of their things

private:
	const ash::esm::WorldDatabase* Db() const;
public:
	void Refresh();  // what is carried or worn has changed from outside
private:
	void Refill(const UAshReferenceComponent* R);
	void Move(bool bToPlayer, const FString& Id, int32 Most = MAX_int32);
	void LearnFrom(const FString& Id);  // the topic a thing makes known
	bool bPickpocket = false, bBody = false;

	ash::items::Inventory Player;
	bool bFitting = false;
	void FollowUse(const FString& From, const FString& To);
	FString CannotWear(const ash::esm::BaseObject& B) const;  // why not, or nothing
	void MakeRoom(const ash::esm::BaseObject& B);
	TMap<FString, ash::items::Inventory> Holders;  // reference key -> contents (built on first use)
	TSharedPtr<SAshBagWindow> Window;
	// The figure in the window, and its picture (kept: Slate may still show it for a frame after the window goes).
	UPROPERTY() TObjectPtr<UTextureRenderTarget2D> PortraitPicture;
	TSharedPtr<FSlateBrush> PortraitBrush;
	TWeakObjectPtr<AAshPortrait> Portrait;
	TSet<FString> Known;  // what the player had when the window last closed: the rest is new
	TSharedPtr<class SAshBookWindow> BookWindow;
	TWeakObjectPtr<UAshReferenceComponent> OpenBookRef;
	void ShowModal(const TSharedRef<SWidget>& W, const FString& Hint = FString());
	TWeakObjectPtr<UAshReferenceComponent> OpenHolder;  // the container shown on the left; null: none
	FString OpenHolderName;
	TSet<FString> Carried;
	TSharedPtr<class STextBlock> FocusLabel;
	TSharedPtr<class SWidget> FocusWidget;
	FString FocusText;
};
