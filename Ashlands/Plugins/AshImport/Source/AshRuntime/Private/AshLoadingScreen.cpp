#include "AshLoadingScreen.h"

#include "MoviePlayer.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

void SAshLoadingScreen::Construct(const FArguments& InArgs)
{
	const FString Title = InArgs._Title.IsEmpty() ? FString(TEXT("Vvardenfell")) : InArgs._Title;
	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor(FLinearColor(0.012f, 0.01f, 0.008f, 1.f))
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Fill)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(1.f)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0, 0, 70, 6)
			[
				SNew(STextBlock)
				.Text(FText::FromString(Title))
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 26))
				.ColorAndOpacity(FLinearColor(0.93f, 0.84f, 0.62f, 1.f))
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0, 0, 70, 60)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("Loading")))
					.Font(FCoreStyle::GetDefaultFontStyle("Regular", 14))
					.ColorAndOpacity(FLinearColor(0.6f, 0.53f, 0.4f, 1.f))
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SThrobber).NumPieces(5)
				]
			]
		]
	];
}

void SAshLoadingScreen::SetupForNextLoad(const FString& Title)
{
	if (!IsMoviePlayerEnabled()) { UE_LOG(LogTemp, Display, TEXT("Loading screen: movie player off")); return; }
	UE_LOG(LogTemp, Display, TEXT("Loading screen: %s"), Title.IsEmpty() ? TEXT("Vvardenfell") : *Title);
	FLoadingScreenAttributes A;
	A.bAutoCompleteWhenLoadingCompletes = true;
	A.bWaitForManualStop = false;
	A.MinimumLoadingScreenDisplayTime = 0.4f;
	A.WidgetLoadingScreen = SNew(SAshLoadingScreen).Title(Title);
	GetMoviePlayer()->SetupLoadingScreen(A);
}
