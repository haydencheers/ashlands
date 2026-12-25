#include "AshSheetWindow.h"

#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

void SAshSheetWindow::Construct(const FArguments& InArgs)
{
	OnClose = InArgs._OnClose;
	auto Pane = [](const TArray<FString>& Lines) -> TSharedRef<SWidget>
	{
		TSharedRef<SScrollBox> Box = SNew(SScrollBox);
		for (const FString& Line : Lines)
		{
			FString Text = Line;
			const bool bHeading = Text.RemoveFromStart(TEXT("# "));
			Box->AddSlot().Padding(0, bHeading ? 12 : 2, 0, 0)
			[
				SNew(STextBlock).Text(FText::FromString(Text)).AutoWrapText(true)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", bHeading ? 16 : 14))
				.ColorAndOpacity(bHeading ? FLinearColor(1.f, 0.82f, 0.5f) : FLinearColor(0.86f, 0.81f, 0.68f))
			];
		}
		return Box;
	};
	ChildSlot.HAlign(HAlign_Center).VAlign(VAlign_Center)
	[
		SNew(SBox).WidthOverride(860.f).HeightOverride(620.f)
		[
			SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(0.03f, 0.022f, 0.015f, 0.95f)).Padding(FMargin(24.f, 16.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().FillHeight(1.f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 24, 0)[Pane(InArgs._Left)]
					+ SHorizontalBox::Slot().FillWidth(1.f)[Pane(InArgs._Right)]
				]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0, 10, 0, 0)
				[
					SNew(SButton).OnClicked_Lambda([this]() { OnClose.ExecuteIfBound(); return FReply::Handled(); })
					[SNew(STextBlock).Text(FText::FromString(TEXT("Close"))).Font(FCoreStyle::GetDefaultFontStyle("Regular", 14))]
				]
			]
		]
	];
}

FReply SAshSheetWindow::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key)
{
	if (Key.GetKey() == EKeys::C || Key.GetKey() == EKeys::Escape) { OnClose.ExecuteIfBound(); return FReply::Handled(); }
	return SCompoundWidget::OnKeyDown(Geometry, Key);
}
