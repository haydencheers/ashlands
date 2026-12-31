// Books and scrolls being read. The inventory itself is AshBag.h.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class UGameInstance;
struct FAshBookSheet;

// A book or scroll as it is written (ash/text/Book.h): its lines, centred or not, its pictures and its Daedric letters,
// the last two from the player's own files. A book opens two pages at a time, a scroll is one long sheet (remaster
// presentation, I). Take picks it up (shown only for one in the world); Close, Escape or E shuts it.
class ASHRUNTIME_API SAshBookWindow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshBookWindow) {}
		SLATE_ARGUMENT(UGameInstance*, Game)
		SLATE_ARGUMENT(FString, Title)
		SLATE_ARGUMENT(FString, Markup)
		SLATE_ARGUMENT(bool, Scroll)
		SLATE_ARGUMENT(FString, Effects)  // of a scroll, under its writing
		SLATE_ARGUMENT(bool, CanTake)
		SLATE_ARGUMENT(FString, TakeText)  // instead of "Take"
		SLATE_EVENT(FSimpleDelegate, OnTake)
		SLATE_EVENT(FSimpleDelegate, OnClose)
	SLATE_END_ARGS()
	void Construct(const FArguments& InArgs);
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override;
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override;
	virtual FReply OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event) override;
	void Turn(int32 Way);  // to the next two pages, or the last

	// For the tests.
	FString Title;
	int32 Pages() const;
	int32 Page() const { return Open; }  // the left one, from 0
	int32 Pictures() const;              // in the whole book, those found
	int32 PicturesMissing() const;
	int32 Letters() const;               // Daedric ones, drawn with the original's font
	FString Shown() const;               // the words on the open pages
private:
	FSimpleDelegate OnTake, OnClose;
	FString TakeText;
	bool bCanTake = false, bScroll = false;
	int32 Open = 0;
	TSharedPtr<FAshBookSheet> Sheet;
	TSharedPtr<class SScrollBox> Box;
};
