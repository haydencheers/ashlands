#include "AshLoadingScreen.h"

#include "AshLook.h"

#include "Containers/Ticker.h"
#include "HAL/PlatformProcess.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "MoviePlayer.h"
#include "RHIGlobals.h"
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
			+ SVerticalBox::Slot().FillHeight(1.f).HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(FText::FromString(InArgs._Note))
				.Justification(ETextJustify::Center)
				.LineHeightPercentage(1.3f)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 18))
				.ColorAndOpacity(FLinearColor(0.93f, 0.84f, 0.62f, 1.f))
			]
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

// The first time on a graphics card, and after each new driver, the driver works out the traced light: one to two minutes in which the game
// stands still, with the loading screen as the last thing drawn.
static FString GNote;  // for the next loading screen

void SAshLoadingScreen::SetupForFirstLight()
{
	if (!FApp::CanEverRender() || !AshLook::Unreal()) return;
	// Not in the cache, which test starts empty.
	FString File;
	if (!FParse::Value(FCommandLine::Get(), TEXT("AshLightFile="), File)) File = FPaths::Combine(FPlatformProcess::UserSettingsDir(), TEXT("Ashlands"), TEXT("light.txt"));
	const FString Now = GRHIAdapterName + TEXT("|") + GRHIAdapterInternalDriverVersion + TEXT("|") + FPlatformProcess::ExecutableName(false);
	FString Known;
	if (FFileHelper::LoadFileToString(Known, *File) && Known == Now) return;
	UE_LOG(LogTemp, Display, TEXT("First start with this graphics card and driver: the light has to be prepared"));
	// Once a few pictures have been drawn it is done.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([File, Now, From = GFrameCounter](float) {
		if (GFrameCounter < From + 90) return true;
		FFileHelper::SaveStringToFile(Now, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		return false;
	}));
	GNote = TEXT("Preparing the light for your graphics card.\nThis happens once, and again after a new driver. It takes a minute or two,\nand the picture stands still meanwhile. The game has not crashed.");
}

void SAshLoadingScreen::SetupForNextLoad(const FString& Title)
{
	if (!IsMoviePlayerEnabled()) { UE_LOG(LogTemp, Display, TEXT("Loading screen: movie player off")); return; }
	UE_LOG(LogTemp, Display, TEXT("Loading screen: %s"), Title.IsEmpty() ? TEXT("Vvardenfell") : *Title);
	FLoadingScreenAttributes A;
	A.bAutoCompleteWhenLoadingCompletes = true;
	A.bWaitForManualStop = false;
	A.MinimumLoadingScreenDisplayTime = 0.4f;
	A.WidgetLoadingScreen = SNew(SAshLoadingScreen).Title(Title).Note(GNote);
	if (!GNote.IsEmpty()) A.MinimumLoadingScreenDisplayTime = 3.f;
	GNote.Reset();
	GetMoviePlayer()->SetupLoadingScreen(A);
}
