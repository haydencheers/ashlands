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
	FString Tip;               // what hovering says
};

class ASHRUNTIME_API SAshListWindow : public SCompoundWidget
{
public:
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
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override;
	virtual FReply OnPreviewMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Mouse) override;
	// Set to take the next key or mouse button pressed (rebinding); cleared once it has.
	TFunction<void(FKey)> Capture;

private:
	FSimpleDelegate OnClose;
	FOnBind OnBind;
	TArray<TPair<TWeakPtr<SWidget>, FString>> Bindable;
	TArray<TWeakPtr<SWidget>> Buttons;  // one for each row
	TSharedPtr<STextBlock> TitleText, StatusText, Heading[2];
	TSharedPtr<SScrollBox> Column[2];
	TArray<FAshRow> Rows;
};
