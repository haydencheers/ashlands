// A window of three panels in the inventory's look (remaster presentation, I; the owner's yes of 29 December): kinds along the
// top, a list to go through, what the marked row is, and a panel to read. Each panel scrolls by itself: the wheel over it, the
// highlight and Page keys for the list, the right stick for what is read. The magic menu and the character sheet are this.
#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Widgets/SCompoundWidget.h"

class SBox;
class SHorizontalBox;
class SScrollBox;
class STextBlock;

struct FAshPageRow
{
	FString Id;             // empty: a heading, or in the panel to read a plain line
	FString Name, Right;
	int32 Tone = 0;         // of Right: 1 good, -1 bad, 2 gold, 0 plain
	float Bar = -1.f;       // 0 to 1; below: none
	FLinearColor BarColour = FLinearColor(0.f, 0.f, 0.f, 0.f);  // unset: gold
	bool bHead = false, bLit = false;  // bLit: in use now
};

struct FAshPageCard
{
	FString Title, Kind, State;  // State: "Ready now"
	TArray<FAshPageRow> Lines;
	TArray<FString> Notes;
	FString Action;              // what choosing it does; empty: nothing
};

struct FAshPageKey
{
	FString Pad, Text;           // the pad's button and what it does ("X", "Favourite")
	FKey Key;                    // on the keyboard
	FKey PadKey;                 // as the pad sends it
	TFunction<void(const FString& /*marked id*/)> Do;
};

class ASHRUNTIME_API SAshPagesWindow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshPagesWindow) : _bSideFirst(false) {}
		SLATE_ARGUMENT(FString, Title)
		SLATE_ARGUMENT(TArray<FString>, Tabs)
		SLATE_ARGUMENT(bool, bSideFirst)  // the panel to read on the left
		SLATE_ARGUMENT(TSharedPtr<struct FSlateBrush>, Figure)  // over the panel to read; none: no room is kept
		SLATE_ARGUMENT(TFunction<void(float)>, OnTurn)
		SLATE_ARGUMENT(FKey, CloseKey)
		SLATE_ARGUMENT(TArray<FAshPageKey>, Keys)
		SLATE_ARGUMENT(TFunction<FString()>, Top)  // at the right of the title
		SLATE_ARGUMENT(TFunction<TArray<FAshPageRow>(int32)>, Rows)
		SLATE_ARGUMENT(TFunction<TArray<FAshPageRow>()>, Side)
		SLATE_ARGUMENT(TFunction<FAshPageCard(const FString&)>, Card)
		SLATE_ARGUMENT(TFunction<void(const FString&)>, Act)
		SLATE_ARGUMENT(TFunction<void(int32, const FString&)>, Bind)  // a number key over a row
		SLATE_EVENT(FSimpleDelegate, OnClose)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	void Refresh();              // everything anew, the marked row kept
	void SetTab(int32 To);
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override;
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override;
	bool TakesNumbers() const { return Bind && !MarkedId.IsEmpty(); }  // its marked row can go on a quick key
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Mouse) override;
	virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent&) override { return FReply::Handled(); }
	virtual void Tick(const FGeometry& Geometry, const double Now, const float DeltaTime) override;

	// For tests.
	const FString& Marked() const { return MarkedId; }
	int32 Tab() const { return Shown; }
	TArray<FString> Ids() const;
	const FAshPageCard& CardShown() const { return Detail; }
	const TArray<FAshPageRow>& SideShown() const { return Read; }
	TSharedPtr<SScrollBox> Panel(int32 Which) const { return Which == 0 ? List : Which == 1 ? DetailBox : SideBox; }
	bool MarkedInView() const;

private:
	TArray<FString> TabNames;
	TArray<FAshPageKey> Keys;
	FKey CloseKey;
	TFunction<void(float)> OnTurn;
	TSharedPtr<SWidget> FigureBox;
	TFunction<FString()> Top;
	TFunction<TArray<FAshPageRow>(int32)> RowsOf;
	TFunction<TArray<FAshPageRow>()> SideOf;
	TFunction<FAshPageCard(const FString&)> CardOf;
	TFunction<void(const FString&)> Act;
	TFunction<void(int32, const FString&)> Bind;
	FSimpleDelegate OnClose;
	int32 Shown = 0;
	FString MarkedId;
	FAshPageCard Detail;
	TArray<FAshPageRow> Read;
	TArray<TPair<TWeakPtr<SWidget>, FString>> Rows;
	TSharedPtr<SHorizontalBox> TabBox;
	TSharedPtr<SScrollBox> List, DetailBox, SideBox;
	TSharedPtr<SBox> ActionBox;
	TWeakPtr<SWidget> LastFocus, LastHover;

	void Build(bool bKeepPlace);
	void Step(int32 By);
	void Mark(const FString& Id);
	void ShowCard();
};
