// The inventory window (remaster presentation, I; PLAN.md §5 "Inventory sorting ... weight/value columns"): the player's
// items on the right; with a container open, its items on the left and Take All. Click a row to move the whole stack
// across. Rows are sorted by name; I, Escape or Close shuts it. Plain Slate, driven by UAshInventorySubsystem.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class SVerticalBox;
class STextBlock;

class ASHRUNTIME_API SAshInventoryWindow : public SCompoundWidget
{
public:
	struct FRow
	{
		FString Id;      // lower-case item id
		FString Name;
		int32 Count = 0;
		float Weight = 0;  // each
		int32 Value = 0;   // each
		FString Tip;     // what hovering says
	};
	DECLARE_DELEGATE_OneParam(FOnRow, const FString& /*id*/);
	DECLARE_DELEGATE_TwoParams(FOnDrop, const FString& /*id*/, bool /*all*/);
	DECLARE_DELEGATE_TwoParams(FOnBind, int32 /*key 1-9*/, const FString& /*id*/);

	SLATE_BEGIN_ARGS(SAshInventoryWindow) {}
		SLATE_ARGUMENT(FString, ContainerName)  // empty: the player's inventory alone
		SLATE_ARGUMENT(bool, Corpse)
		SLATE_EVENT(FSimpleDelegate, OnDispose)
		SLATE_EVENT(FOnDrop, OnDrop)            // R over one of the player's rows (Shift: the stack)
		SLATE_EVENT(FOnBind, OnBind)            // a number key over one of the player's rows
		SLATE_EVENT(FOnRow, OnTake)             // a container row clicked
		SLATE_EVENT(FOnRow, OnGive)             // a player row clicked: with a container, give it; alone, use or equip it
		SLATE_EVENT(FSimpleDelegate, OnTakeAll)
		SLATE_EVENT(FSimpleDelegate, OnClose)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	void SetRows(const TArray<FRow>& Container, const TArray<FRow>& Player, int32 Gold, float Encumbrance, float Limit = 0.f);
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override;

private:
	FOnBind OnBind;
	FOnDrop OnDrop;
	TArray<TPair<TWeakPtr<SWidget>, FString>> PlayerRows, ContainerRows;
	TSharedRef<SWidget> Header() const;
	void Fill(SVerticalBox& Box, const TArray<FRow>& Rows, const FOnRow& OnClick);
	FOnRow OnTake, OnGive;
	FSimpleDelegate OnTakeAll, OnClose;
	FSimpleDelegate OnDispose;  // set when the container is a body
	bool bContainer = false;
	TSharedPtr<SVerticalBox> ContainerBox, PlayerBox;
	TSharedPtr<STextBlock> Footer;
};

// A book or scroll being read (BOOK TEXT with its markup reduced to plain paragraphs; remaster presentation, I).
// Take picks it up (shown only for one in the world); Close, Escape or E shuts it.
class ASHRUNTIME_API SAshBookWindow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshBookWindow) {}
		SLATE_ARGUMENT(FString, Title)
		SLATE_ARGUMENT(FString, Text)
		SLATE_ARGUMENT(bool, Scroll)
		SLATE_ARGUMENT(bool, CanTake)
		SLATE_EVENT(FSimpleDelegate, OnTake)
		SLATE_EVENT(FSimpleDelegate, OnClose)
	SLATE_END_ARGS()
	void Construct(const FArguments& InArgs);
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override;
	virtual void Tick(const FGeometry& Geometry, const double Now, const float Delta) override;
	// BOOK TEXT markup to plain text: <BR> and <P> break lines, other tags (FONT, DIV, IMG) are dropped (I).
	static FString PlainText(const FString& Markup);
private:
	FSimpleDelegate OnTake, OnClose;
	bool bCanTake = false;
	TSharedPtr<class SScrollBox> Page;
};
