#include "AshLoadingScreen.h"

#include "AshData.h"
#include "AshLook.h"

#include <atomic>

#include "ash/image/Image.h"

#include "Brushes/SlateDynamicImageBrush.h"
#include "Containers/Ticker.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "MoviePlayer.h"
#include "RHIGlobals.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

// Written by the game while it builds a place, read by the thread that draws the screen meanwhile.
static std::atomic<int32> GParts{0}, GPartsDone{0};
static std::atomic<float> GPart{0.f};

void SAshLoadingScreen::Begin(int32 Parts) { GPartsDone = 0; GPart = 0.f; GParts = FMath::Max(0, Parts); }
void SAshLoadingScreen::Part(float Share) { GPart = FMath::Clamp(Share, 0.f, 1.f); }
void SAshLoadingScreen::NextPart() { GPart = 0.f; ++GPartsDone; }
float SAshLoadingScreen::Share()
{
	const int32 Parts = GParts;
	return Parts > 0 ? FMath::Min(1.f, (GPartsDone + GPart) / float(Parts)) : -1.f;
}

void SAshLoadingScreen::Construct(const FArguments& InArgs)
{
	const FString Title = InArgs._Title.IsEmpty() ? FString(TEXT("Vvardenfell")) : InArgs._Title;
	const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");
	// The pictures are stored square and meant for a screen of four to three.
	const TSharedRef<SWidget> Picture = !InArgs._Picture ? SNullWidget::NullWidget : StaticCastSharedRef<SWidget>(
		SNew(SScaleBox).Stretch(EStretch::ScaleToFit)[SNew(SBox).WidthOverride(1024.f).HeightOverride(768.f)[SNew(SImage).Image(InArgs._Picture)]]);
	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(White)
		.BorderBackgroundColor(FLinearColor(0.012f, 0.01f, 0.008f, 1.f))
		.Padding(0.f)
		[
			SNew(SOverlay)
			+ SOverlay::Slot()[Picture]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(FText::FromString(InArgs._Note))
				.Justification(ETextJustify::Center)
				.LineHeightPercentage(1.3f)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 18))
				.ColorAndOpacity(FLinearColor(0.93f, 0.84f, 0.62f, 1.f))
			]
			+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(0, 0, 50, 45)
			[
				SNew(SBorder).BorderImage(White).BorderBackgroundColor(FLinearColor(0.012f, 0.01f, 0.008f, 0.75f)).Padding(FMargin(20.f, 10.f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0, 0, 0, 6)
					[
						SNew(STextBlock)
						.Text(FText::FromString(Title))
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 26))
						.ColorAndOpacity(FLinearColor(0.93f, 0.84f, 0.62f, 1.f))
					]
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)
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
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0, 8, 0, 2)
					[
						SNew(SBox).WidthOverride(260.f).HeightOverride(6.f)
						.Visibility_Lambda([]() { return Share() < 0.f ? EVisibility::Hidden : EVisibility::HitTestInvisible; })
						[
							SNew(SBorder).BorderImage(White).BorderBackgroundColor(FLinearColor(0.05f, 0.04f, 0.03f, 1.f)).Padding(0.f).HAlign(HAlign_Left)
							[
								SNew(SBox).WidthOverride_Lambda([]() { return FOptionalSize(260.f * FMath::Max(0.f, Share())); })
								[SNew(SBorder).BorderImage(White).BorderBackgroundColor(FLinearColor(0.58f, 0.32f, 0.06f, 1.f))]
							]
						]
					]
				]
			]
		]
	];
}

TArray<FString> SAshLoadingScreen::Pictures()
{
	const FString Dir = UAshDataSubsystem::DataDir() / TEXT("Splash");
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Dir / TEXT("*.tga")), true, false);
	for (FString& F : Files) F = Dir / F;
	return Files;
}

bool SAshLoadingScreen::ReadPicture(FString& OutName, FIntPoint& OutSize, TArray<uint8>& OutBgra)
{
	static FString Last;
	TArray<FString> Files = Pictures();
	if (Files.Num() > 1) Files.Remove(Last);
	if (Files.IsEmpty()) return false;
	Last = OutName = Files[FMath::RandRange(0, Files.Num() - 1)];
	TArray<uint8> Bytes;
	ash::image::Image Img;
	std::string Err;
	if (!FFileHelper::LoadFileToArray(Bytes, *OutName) || !ash::image::decodeTexture(TCHAR_TO_UTF8(*OutName), Bytes.GetData(), size_t(Bytes.Num()), Img, Err))
	{
		UE_LOG(LogTemp, Warning, TEXT("Loading picture %s: %s"), *OutName, UTF8_TO_TCHAR(Err.c_str()));
		return false;
	}
	OutSize = FIntPoint(int32(Img.width), int32(Img.height));
	OutBgra.SetNumUninitialized(OutSize.X * OutSize.Y * 4);
	for (int32 I = 0; I < OutBgra.Num(); I += 4)
	{
		OutBgra[I] = Img.rgba[I + 2];
		OutBgra[I + 1] = Img.rgba[I + 1];
		OutBgra[I + 2] = Img.rgba[I];
		OutBgra[I + 3] = 255;
	}
	return true;
}

// The first time on a graphics card, and after each new driver, the driver works out the traced light: one to two minutes in which the game
// stands still, with the loading screen as the last thing drawn.
static FString GNote;  // for the next loading screen
static int32 GPictures = 0;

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

static TAutoConsoleVariable<int32> CVarAshMostScreens(TEXT("Ash.MostScreens"), 380, TEXT("Loading screens in one sitting; after that places load without one"));

void SAshLoadingScreen::SetupForNextLoad(const FString& Title)
{
	Begin(0);  // nothing is known of it yet
	if (!IsMoviePlayerEnabled()) { UE_LOG(LogTemp, Display, TEXT("Loading screen: movie player off")); return; }
	// The engine starts a thread for each of these, and each keeps one of 512 places for good: after 466 of them in one sitting the game ended with "Maximum
	// number of Threads exceeded" (31 December 2026, going from room to room). Before that the picture stands still while the place loads, without a screen.
	static int32 Screens = 0;
	if (++Screens > CVarAshMostScreens.GetValueOnGameThread())
	{
		UE_LOG(LogTemp, Display, TEXT("Loading screen: none, this would be the %dth of one sitting"), Screens);
		GetMoviePlayer()->SetupLoadingScreen(FLoadingScreenAttributes());
		return;
	}
	UE_LOG(LogTemp, Display, TEXT("Loading screen: %s"), Title.IsEmpty() ? TEXT("Vvardenfell") : *Title);
	FLoadingScreenAttributes A;
	A.bAutoCompleteWhenLoadingCompletes = true;
	A.bWaitForManualStop = false;
	A.MinimumLoadingScreenDisplayTime = 0.4f;
	// Kept until the next one is up: the screen is drawn on a thread of its own.
	static TSharedPtr<FSlateDynamicImageBrush> Shown;
	static bool bTidy = false;
	if (!bTidy) FCoreDelegates::OnEnginePreExit.AddLambda([]() { Shown.Reset(); });
	bTidy = true;
	FString Name;
	FIntPoint Size;
	TArray<uint8> Bgra;
	TSharedPtr<FSlateDynamicImageBrush> Next;
	if (GNote.IsEmpty() && ReadPicture(Name, Size, Bgra))  // a note is easier to read without one
		Next = FSlateDynamicImageBrush::CreateWithImageData(FName(TEXT("AshLoading"), ++GPictures), FVector2D(Size), Bgra);
	A.WidgetLoadingScreen = SNew(SAshLoadingScreen).Title(Title).Note(GNote).Picture(Next.Get());
	if (!GNote.IsEmpty()) A.MinimumLoadingScreenDisplayTime = 3.f;
	GNote.Reset();
	GetMoviePlayer()->SetupLoadingScreen(A);
	Shown = Next;
}
