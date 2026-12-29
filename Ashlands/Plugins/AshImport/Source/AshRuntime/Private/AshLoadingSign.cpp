#include "AshLoadingSign.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
TSharedPtr<SWidget> GSign;
bool GSignShown = false;
constexpr int32 kSignZ = 60;  // over the display, under the windows
}

// As the loading screen has it in the same corner (AshLoadingScreen.cpp).
void AshLoadingSign::Show(const FString& Place)
{
	if (GSignShown) return;
	GSignShown = true;
	if (!GEngine || !GEngine->GameViewport) return;
	const auto Line = [](const FString& T, int32 Size, const FLinearColor& C) { return SNew(STextBlock).Text(FText::FromString(T)).Font(FCoreStyle::GetDefaultFontStyle("Regular", Size)).ColorAndOpacity(C); };
	GSign = SNew(SBox).HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(FMargin(0, 0, 50, 45)).Visibility(EVisibility::HitTestInvisible)
	[
		SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(0.012f, 0.01f, 0.008f, 0.75f)).Padding(FMargin(20.f, 10.f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0, 0, 0, 6)[Line(Place, 22, FLinearColor(0.93f, 0.84f, 0.62f, 1.f))]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)[Line(TEXT("Loading"), 14, FLinearColor(0.6f, 0.53f, 0.4f, 1.f))]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(SThrobber).NumPieces(5)]
			]
		]
	];
	GEngine->GameViewport->AddViewportWidgetContent(GSign.ToSharedRef(), kSignZ);
}

void AshLoadingSign::Hide()
{
	GSignShown = false;
	if (GSign && GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(GSign.ToSharedRef());
	GSign.Reset();
}

bool AshLoadingSign::IsShown() { return GSignShown; }
