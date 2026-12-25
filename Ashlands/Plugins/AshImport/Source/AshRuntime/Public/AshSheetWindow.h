// The character sheet (remaster presentation, I; C): who the player is, how they stand and every skill.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class ASHRUNTIME_API SAshSheetWindow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshSheetWindow) {}
		SLATE_ARGUMENT(TArray<FString>, Left)   // a line starting "# " is a heading
		SLATE_ARGUMENT(TArray<FString>, Right)
		SLATE_EVENT(FSimpleDelegate, OnClose)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override;

private:
	FSimpleDelegate OnClose;
};
