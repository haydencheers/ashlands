// Books and scrolls being read. The inventory itself is AshBag.h.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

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
