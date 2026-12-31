// The map in the travel window (the owner's wish, 1 January 2027): flat, beside the list, with where one is and where one can be taken. The picture is that of
// the world map (AshMapPaint.h); what the player has not been to yet is only a little darker, since whoever drives knows the way.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SLeafWidget.h"

class FAshMapPaint;

struct FAshStop
{
	FString Name;
	FVector2D At = FVector2D::ZeroVector;  // original units
	int32 Row = INDEX_NONE;                // of the list
	bool bPaid = true;                     // the player has the gold for it
};

class SAshTravelMap : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SAshTravelMap) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&) {}
	// Which part of the world: round all the places, as wide as the window is, and not too close.
	void Frame(FVector2D Size);

	TSharedPtr<FAshMapPaint> Paint;
	FIntPoint MinCell = FIntPoint::ZeroValue, MaxCell = FIntPoint::ZeroValue;
	TFunction<float(FVector2D)> Seen;     // original units; 0 to 1
	TFunction<int32()> InHand;            // the row the list has marked
	TFunction<void(int32)> Choose;        // a click on a place
	FVector2D Here = FVector2D::ZeroVector;
	TArray<FAshStop> Stops;
	FBox2D Shown = FBox2D(ForceInit);     // original units, y north

	int32 Marked() const { return Under != INDEX_NONE ? Under : InHand ? InHand() : INDEX_NONE; }
	bool Inside(const FAshStop& S) const { return Shown.IsInside(S.At); }

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(200, 200); }
	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const override;
	virtual FReply OnMouseMove(const FGeometry& G, const FPointerEvent& Mouse) override;
	virtual FReply OnMouseButtonDown(const FGeometry& G, const FPointerEvent& Mouse) override;
	virtual void OnMouseLeave(const FPointerEvent& Mouse) override { Under = INDEX_NONE; }

private:
	FVector2D OnMap(FVector2D Size, FVector2D At) const;
	int32 StopAt(FVector2D Size, FVector2D P) const;  // its row
	int32 Under = INDEX_NONE;                         // the row of the place under the mouse
};
