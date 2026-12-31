// A plain list window (remaster presentation, I): a title, a line of status text and up to two columns of buttons.
// Barter, persuasion, training, travel, rest and level-up are all this window with different rows.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class SScrollBox;
class STextBlock;

struct FAshRow
{
	FString Label;
	int32 Column = 0;          // 0 left, 1 right
	bool bEnabled = true;
	TFunction<void()> Do;      // may rebuild or close the window
	FString QuickKey;          // what a number key over this row binds (empty: nothing)
	FString Tip;               // what hovering says; also shown along the bottom for the row in hand
	FString Note;              // a word at the right end of the row
	int32 Tone = 0;            // of the note: 1 good, -1 bad, 0 plain
};

class ASHRUNTIME_API SAshListWindow : public SCompoundWidget
{
public:
	bool bWide = false;  // one list as wide as the window (sentences)
	DECLARE_DELEGATE_TwoParams(FOnBind, int32 /*key 1-9*/, const FString& /*what*/);

	SLATE_BEGIN_ARGS(SAshListWindow) {}
		SLATE_EVENT(FSimpleDelegate, OnClose)
		SLATE_EVENT(FOnBind, OnBind)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	void Set(const FString& Title, const FString& Status, const TArray<FString>& Headings, TArray<FAshRow> Rows);
	// The nth row as listed (tests); false if there is none or it is greyed out.
	bool Pick(int32 Index);
	const TArray<FAshRow>& GetRows() const { return Rows; }
	FString GetStatus() const { return Status; }
	// Kinds along the top, as in the inventory: LB and RB (Q and F) go through those that have anything. None: no strip.
	struct FTab { FString Name; bool bHas = false; };
	void SetTabs(TArray<FTab> InTabs, int32 Shown, TFunction<void(int32)> Choose);
	void NextTab(int32 Step);
	// Something to look at to the right of the list, or nothing any more; the window grows by it.
	void SetSide(TSharedPtr<SWidget> What);
	static FVector2D SideSize() { return FVector2D(760, 560); }
	int32 InHand() const;  // the row under the mouse, or that has the focus; -1
	void Say(const FString& NewStatus);  // another line under the title, the rows as they are
	int32 Marked() const  // the row the highlight is on (tests), or -1
	{
		return Buttons.IndexOfByPredicate([](const TWeakPtr<SWidget>& B) { const TSharedPtr<SWidget> W = B.Pin(); return W && (W->HasKeyboardFocus() || W->HasFocusedDescendants()); });
	}
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual void Tick(const FGeometry& Geometry, const double Now, const float Delta) override;
	// Before the row in hand hears of it: Space and Enter would press it instead of being taken.
	virtual FReply OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override;
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override;
	virtual FReply OnPreviewMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Mouse) override;
	// Set to take the next key or mouse button pressed (rebinding); cleared once it has.
	TFunction<void(FKey)> Capture;

private:
	FSimpleDelegate OnClose;
	FOnBind OnBind;
	TArray<TPair<TWeakPtr<SWidget>, FString>> Bindable;
	TArray<TWeakPtr<SWidget>> Buttons;  // one for each row
	TSharedPtr<STextBlock> TitleText, StatusText, Heading[2], DetailText;
	int32 DetailRow = INDEX_NONE;
	bool bDetail = false;
	TSharedPtr<SScrollBox> Column[2];
	TArray<FAshRow> Rows;
	FString Status;
	TArray<FTab> Tabs;
	int32 ShownTab = 0;
	TFunction<void(int32)> ChooseTab;
	TSharedPtr<class SHorizontalBox> TabStrip;
	TSharedPtr<class SBox> Whole, Side;
};
