#include "AshTitleWindow.h"

#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

void SAshTitleWindow::Construct(const FArguments& InArgs)
{
	OnChoice = InArgs._OnChoice;
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
		[SNew(STextBlock).Text(FText::FromString(TEXT("ASHLANDS"))).Font(FCoreStyle::GetDefaultFontStyle("Bold", 56)).ColorAndOpacity(FLinearColor(1.f, 0.82f, 0.5f))]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 0, 0, 30)
		[SNew(STextBlock).Text(FText::FromString(TEXT("An unofficial engine. Needs your own copy of the Morrowind game. Not made or approved by Bethesda."))).Font(FCoreStyle::GetDefaultFontStyle("Italic", 14)).ColorAndOpacity(FLinearColor(0.75f, 0.68f, 0.55f))];
	for (int32 I = 0; I < InArgs._Choices.Num(); ++I)
		Box->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0, 4)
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
		SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(0.01f, 0.008f, 0.006f, 0.82f))
		.HAlign(HAlign_Center).VAlign(VAlign_Center)
		[Box]
	];
}
