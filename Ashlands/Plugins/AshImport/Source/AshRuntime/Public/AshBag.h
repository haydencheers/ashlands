// The inventory (remaster presentation, I; the owner's design of 28 December): kinds of things along the top, a list or
// pictures that can be sorted, what the marked thing does and how it compares with what is worn, and the player's own
// figure. With a container open both lists show, side by side. Made for the controller first; every action has a key and
// a place to click as well. UAshInventorySubsystem fills it and does what it asks.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class SBorder;
class SBox;
class SHorizontalBox;
class SScrollBox;
class STextBlock;
class UGameInstance;
struct FSlateBrush;
namespace ash::esm { struct BaseObject; }

enum class EAshBagKind : uint8 { All, Weapons, Armour, Clothing, Magic, Ingredients, Books, Other, Count };
enum class EAshBagSort : uint8 { Name, Power, Weight, Value, Count };

// What is known of an item, line by line, so that two can be put side by side.
struct FAshItemFacts
{
	struct FLine
	{
		FString Label, Text;
		float Amount = 0.f;
		int32 Better = 0;  // 1: more is better, -1: less is, 0: neither
	};
	FString Id, Name, Kind;
	FString Action;       // what using it is called
	TArray<FLine> Lines;
	TArray<FString> Notes;  // enchantment and effects
	float Condition = -1.f;  // 0 to 1; below zero: does not wear
	FString ConditionText;
};

struct FAshBagRow
{
	FString Id;      // lower-case item id
	FString Name;
	int32 Count = 0;
	float Weight = 0.f;  // each
	int32 Value = 0;     // each
	int32 Power = 0;     // most damage, or armour rating
	EAshBagKind Kind = EAshBagKind::Other;
	bool bWorn = false, bNew = false;
	float Condition = 1.f;
};

namespace AshBag
{
ASHRUNTIME_API EAshBagKind KindOf(const ash::esm::BaseObject* B);
ASHRUNTIME_API FAshBagRow Row(UGameInstance* GI, const FString& Id);  // all but the count and what the player's side adds
ASHRUNTIME_API FAshItemFacts Facts(UGameInstance* GI, const FString& Id);
// What is worn or wielded in the same place (two for rings); none if the item is itself in use.
ASHRUNTIME_API TArray<FString> Rivals(UGameInstance* GI, const FString& Id);
ASHRUNTIME_API FString Effects(UGameInstance* GI, const FString& Id);  // what its magic does, a line for each; empty if it has none
ASHRUNTIME_API const TCHAR* Name(EAshBagKind Kind);
ASHRUNTIME_API const TCHAR* Name(EAshBagSort Sort);
// The difference a line makes against the same line of what is worn: above zero is better, below is worse.
ASHRUNTIME_API float Gain(const FAshItemFacts::FLine& Line, const FAshItemFacts& Against, float& Difference);
}

class ASHRUNTIME_API SAshBagWindow : public SCompoundWidget
{
public:
	DECLARE_DELEGATE_OneParam(FOnRow, const FString& /*id*/);
	DECLARE_DELEGATE_TwoParams(FOnDrop, const FString& /*id*/, bool /*all*/);
	DECLARE_DELEGATE_TwoParams(FOnBind, int32 /*key 1-9*/, const FString& /*id*/);
	DECLARE_DELEGATE_OneParam(FOnTurn, float /*degrees*/);

	SLATE_BEGIN_ARGS(SAshBagWindow) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UGameInstance>, Game)
		SLATE_ARGUMENT(FString, ContainerName)  // empty: the player's things alone
		SLATE_ATTRIBUTE(FText, ContainerNote)   // a line over the container's things: what a hired companion has gained
		SLATE_ARGUMENT(bool, Corpse)
		SLATE_ARGUMENT(TSharedPtr<FSlateBrush>, Portrait)
		SLATE_EVENT(FOnTurn, OnTurn)
		SLATE_EVENT(FOnRow, OnTake)
		SLATE_EVENT(FOnRow, OnGive)  // one of the player's: with a container put it in, alone use or wear it
		SLATE_EVENT(FOnDrop, OnDrop)
		SLATE_EVENT(FOnRow, OnFavourite)
		SLATE_EVENT(FOnBind, OnBind)
		SLATE_EVENT(FSimpleDelegate, OnTakeAll)
		SLATE_EVENT(FSimpleDelegate, OnDispose)
		SLATE_EVENT(FSimpleDelegate, OnClose)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	void SetRows(const TArray<FAshBagRow>& Container, const TArray<FAshBagRow>& Player, int32 Gold, float Weight, float Limit, int32 Armour);
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override;
	bool HasContainer() const { return bContainer; }
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override;
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& E) override;
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& E) override;
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& E) override;
	virtual void Tick(const FGeometry& Geometry, const double Now, const float DeltaTime) override;

	void NextKind(int32 Step);
	void SetKind(EAshBagKind To);
	void SortBy(EAshBagSort To);  // again: the other way round
	void TogglePictures();
	void ToggleCompare();
	// For tests: what is marked, and what is shown.
	const FString& Marked() const { return MarkedId; }
	bool MarkedIsPlayers() const { return bMarkedPlayers; }
	EAshBagKind Kind() const { return ShownKind; }
	TArray<FString> Shown(bool bPlayers) const;
	bool Comparing() const { return bCompareShown; }

private:
	struct FSide
	{
		TArray<FAshBagRow> All;
		TArray<TPair<TWeakPtr<SWidget>, FString>> Rows;
		TSharedPtr<SScrollBox> Box;
	};
	FSide Theirs, Mine;
	TWeakObjectPtr<UGameInstance> Game;
	FOnTurn OnTurn;
	FOnRow OnTake, OnGive;
	FOnDrop OnDrop;
	FOnRow OnFavourite;
	FOnBind OnBind;
	FSimpleDelegate OnTakeAll, OnDispose, OnClose;
	bool bContainer = false, bTurning = false;
	bool bPictures = false, bCompare = true, bCompareShown = false;
	EAshBagKind ShownKind = EAshBagKind::All;
	FString MarkedId;
	bool bMarkedPlayers = true;
	TMap<FString, TSharedPtr<FSlateBrush>> Icons;
	TSharedPtr<SHorizontalBox> Tabs;
	TSharedPtr<SBox> DetailBox, RivalBox, FooterBox, PortraitBox;

	void Rebuild(bool bKeepPlace);
	void Fill(FSide& Side, bool bPlayers);
	void ShowDetails();
	void Mark(const FString& Id, bool bPlayers);
	void Step(int32 Across, int32 Down);  // the highlight, from row to row and from list to list
	void BuildTabs();
	bool HasKind(EAshBagKind K) const;
	const FSlateBrush* Icon(const FString& Id);
	TSharedRef<SWidget> Card(const FAshItemFacts& F, const TArray<FAshItemFacts>& Against, const FString& Under);
	TSharedRef<SWidget> Pane(const FString& Title, FSide& Side);
	const FAshBagRow* Find(const FSide& Side, const FString& Id) const { return Side.All.FindByPredicate([&](const FAshBagRow& R) { return R.Id == Id; }); }
};
