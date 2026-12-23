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
	};
	DECLARE_DELEGATE_OneParam(FOnRow, const FString& /*id*/);

	SLATE_BEGIN_ARGS(SAshInventoryWindow) {}
		SLATE_ARGUMENT(FString, ContainerName)  // empty: the player's inventory alone
		SLATE_EVENT(FOnRow, OnTake)             // a container row clicked
		SLATE_EVENT(FOnRow, OnGive)             // a player row clicked (only with a container)
		SLATE_EVENT(FSimpleDelegate, OnTakeAll)
		SLATE_EVENT(FSimpleDelegate, OnClose)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	void SetRows(const TArray<FRow>& Container, const TArray<FRow>& Player, int32 Gold, float Encumbrance);
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override;

private:
	TSharedRef<SWidget> Header() const;
	void Fill(SVerticalBox& Box, const TArray<FRow>& Rows, const FOnRow& OnClick);
	FOnRow OnTake, OnGive;
	FSimpleDelegate OnTakeAll, OnClose;
	bool bContainer = false;
	TSharedPtr<SVerticalBox> ContainerBox, PlayerBox;
	TSharedPtr<STextBlock> Footer;
};
