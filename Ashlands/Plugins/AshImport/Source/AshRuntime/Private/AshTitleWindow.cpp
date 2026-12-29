#include "AshTitleWindow.h"

#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
// Dark on the left, where the words are, and gone towards the middle.
class SAshTitleShade : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SAshTitleShade) {}
	SLATE_END_ARGS()
	void Construct(const FArguments&) {}
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(900.0, 100.0); }
	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const override
	{
		const double W = G.GetLocalSize().X;
		TArray<FSlateGradientStop> Stops;
		for (const TPair<double, float>& S : {TPair<double, float>(0.0, 0.8f), TPair<double, float>(0.45, 0.62f), TPair<double, float>(0.75, 0.25f), TPair<double, float>(1.0, 0.f)})
			Stops.Emplace(FVector2D(W * S.Key, 0.0), FLinearColor(0.01f, 0.008f, 0.006f, S.Value));
		FSlateDrawElement::MakeGradient(Out, Layer, G.ToPaintGeometry(), Stops, Orient_Vertical, ESlateDrawEffect::None);
		return Layer;
	}
};
}

void SAshTitleWindow::Construct(const FArguments& InArgs)
{
	OnChoice = InArgs._OnChoice;
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)
		[SNew(STextBlock).Text(FText::FromString(TEXT("ASHLANDS"))).Font(FCoreStyle::GetDefaultFontStyle("Bold", 56)).ColorAndOpacity(FLinearColor(1.f, 0.82f, 0.5f))]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0, 0, 0, 30)
		[SNew(STextBlock).Text(FText::FromString(TEXT("An unofficial engine. Needs your own copy of the Morrowind game.\nNot made or approved by Bethesda."))).Font(FCoreStyle::GetDefaultFontStyle("Italic", 14)).ColorAndOpacity(FLinearColor(0.75f, 0.68f, 0.55f))];
	for (int32 I = 0; I < InArgs._Choices.Num(); ++I)
		Box->AddSlot().AutoHeight().HAlign(HAlign_Left).Padding(0, 4)
		[
			SNew(SBox).WidthOverride(280.f)
			[
				SNew(SButton).HAlign(HAlign_Center).ButtonColorAndOpacity(FLinearColor(0.25f, 0.18f, 0.1f))
				.OnClicked_Lambda([this, I]() { const FOnChoice Choose = OnChoice; Choose.ExecuteIfBound(I); return FReply::Handled(); })
				[SNew(STextBlock).Text(FText::FromString(InArgs._Choices[I])).Font(FCoreStyle::GetDefaultFontStyle("Regular", 18)).ColorAndOpacity(FLinearColor(0.95f, 0.88f, 0.7f))]
			]
		];
	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot().HAlign(HAlign_Left)
		[
			SNew(SAshTitleShade)
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Center).Padding(FMargin(90.f, 0.f, 0.f, 0.f))
		[Box]
	];
}
