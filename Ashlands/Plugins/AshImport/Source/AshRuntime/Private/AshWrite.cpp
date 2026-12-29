#include "AshWrite.h"
#include "AshGamepad.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshWrite, Log, All);

namespace
{
constexpr int32 kWriteZ = 84;  // over the map (75) and the lists (72), under message boxes (85)
const FLinearColor WritePanel(0.03f, 0.024f, 0.017f, 1.f);
const FLinearColor WriteText(0.87f, 0.78f, 0.6f, 1.f);
const FLinearColor WriteHeading(0.95f, 0.88f, 0.55f, 1.f);
const FLinearColor WriteDim(0.55f, 0.49f, 0.38f, 1.f);
const FLinearColor WriteButton(0.22f, 0.17f, 0.11f, 1.f);

class SAshWriteWindow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshWriteWindow) {}
		SLATE_ARGUMENT(AshWrite::FQuestion, Box)
	SLATE_END_ARGS()

	AshWrite::FQuestion Box;
	FString Words;
	bool bLarge = true;  // capitals: at the start, and after the button for them
	TWeakObjectPtr<UGameInstance> GI;
	TSharedPtr<SEditableTextBox> Line;
	TSharedPtr<SButton> FirstKey;
	TArray<TArray<TSharedRef<SWidget>>> Grid;  // the buttons as the controller goes through them

	void Construct(const FArguments& A)
	{
		Box = A._Box;
		Words = Box.Text.Left(Box.Max);
		bLarge = Words.IsEmpty();
		auto Label = [](const FString& T, const FLinearColor& C, int32 Size) { return SNew(STextBlock).Text(FText::FromString(T)).Font(FCoreStyle::GetDefaultFontStyle("Regular", Size)).ColorAndOpacity(C); };
		auto Button = [this, Label](const FString& T, TFunction<void()> Do)
		{
			const TSharedRef<SButton> B = SNew(SButton).ButtonColorAndOpacity(WriteButton).HAlign(HAlign_Center).OnClicked_Lambda([Do]() { Do(); return FReply::Handled(); })[Label(T, WriteText, 14)];
			Grid.Last().Add(B);
			return B;
		};
		// The letters, for the controller only.
		const TSharedRef<SVerticalBox> Letters = SNew(SVerticalBox).Visibility_Lambda([]() { return AshPad::Active() ? EVisibility::Visible : EVisibility::Collapsed; });
		for (const TCHAR* Row : {TEXT("1234567890"), TEXT("qwertyuiop"), TEXT("asdfghjkl'"), TEXT("zxcvbnm,.?"), TEXT("-!:;()/&+\"")})
		{
			const TSharedRef<SHorizontalBox> Line_ = SNew(SHorizontalBox);
			Grid.AddDefaulted();
			for (const TCHAR* Ch = Row; *Ch; ++Ch)
			{
				const FString Small(1, Ch);
				TSharedPtr<SButton> Key;
				Line_->AddSlot().FillWidth(1.f).Padding(2.f)
				[
					SAssignNew(Key, SButton).ButtonColorAndOpacity(WriteButton).HAlign(HAlign_Center).OnClicked_Lambda([this, Small]() { Type(bLarge ? Small.ToUpper() : Small); return FReply::Handled(); })
					[
						SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 15)).ColorAndOpacity(WriteText)
						.Text_Lambda([this, Small]() { return FText::FromString(bLarge ? Small.ToUpper() : Small); })
					]
				];
				Grid.Last().Add(Key.ToSharedRef());
				if (Small == TEXT("q")) FirstKey = Key;
			}
			Letters->AddSlot().AutoHeight()[Line_];
		}
		Grid.AddDefaulted();
		Letters->AddSlot().AutoHeight().Padding(0, 2)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).Padding(2.f)[Button(TEXT("Capitals"), [this]() { bLarge = !bLarge; })]
			+ SHorizontalBox::Slot().FillWidth(2.f).Padding(2.f)[Button(AshPad::Say(TEXT("Space  (Y)")), [this]() { Type(TEXT(" ")); })]
			+ SHorizontalBox::Slot().FillWidth(1.f).Padding(2.f)[Button(AshPad::Say(TEXT("Rub out  (X)")), [this]() { RubOut(); })]
		];
		Grid.AddDefaulted();
		const TSharedRef<SHorizontalBox> Answers = SNew(SHorizontalBox);
		if (!Box.Third.IsEmpty()) Answers->AddSlot().AutoWidth()[Button(Box.Third, [this]() { Finish(EAnswer::Third); })];
		Answers->AddSlot().FillWidth(1.f)[SNullWidget::NullWidget];
		if (!Box.bMust) Answers->AddSlot().AutoWidth().Padding(0, 0, 8, 0)[Button(TEXT("Cancel"), [this]() { Finish(EAnswer::No); })];
		Answers->AddSlot().AutoWidth()[Button(Box.Yes, [this]() { Finish(EAnswer::Yes); })];
		ChildSlot
		[
			// Dims what is underneath and keeps clicks from it.
			SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(0, 0, 0, 0.45f))
			.HAlign(HAlign_Center).VAlign(VAlign_Center)
			.OnMouseButtonDown_Lambda([](const FGeometry&, const FPointerEvent&) { return FReply::Handled(); })
			[
				SNew(SBox).WidthOverride(620.f)
				[
					SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(WritePanel).Padding(FMargin(20.f, 16.f))
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(Box.Title)).AutoWrapText(true).Font(FCoreStyle::GetDefaultFontStyle("Regular", 17)).ColorAndOpacity(WriteHeading)]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 12, 0, 10)
						[
							SAssignNew(Line, SEditableTextBox).Font(FCoreStyle::GetDefaultFontStyle("Regular", 15)).SelectAllTextWhenFocused_Lambda([this]() { return Box.bReplace; })
							.Text_Lambda([this]() { return FText::FromString(Words); })
							.OnTextChanged_Lambda([this](const FText& T) { if (Words != T.ToString()) Box.bReplace = false; Words = T.ToString().Left(Box.Max); })
						]
						+ SVerticalBox::Slot().AutoHeight()[Letters]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 10)
						[
							SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 11)).ColorAndOpacity(WriteDim)
							.Text_Lambda([this]() { return FText::FromString(FString::Printf(TEXT("%d of %d letters"), Words.Len(), Box.Max) + (AshPad::Active() ? TEXT("") : *(FString(TEXT("     Enter: ")) + Box.Yes.ToLower() + (Box.bMust ? TEXT("") : TEXT("     Escape: cancel"))))); })
						]
						+ SVerticalBox::Slot().AutoHeight()[Answers]
					]
				]
			]
		];
	}

	void Type(const FString& What)
	{
		if (Box.bReplace) { Words.Reset(); Box.bReplace = false; }
		if (Words.Len() + What.Len() > Box.Max) return;
		Words += What;
		bLarge = false;
	}
	// The highlight goes on round the edges; between rows of unlike length it keeps its part of the way across.
	bool Step(int32 Dx, int32 Dy)
	{
		const TSharedPtr<SWidget> Focus = FSlateApplication::Get().GetUserFocusedWidget(0);
		for (int32 Y = 0; Y < Grid.Num(); ++Y)
			for (int32 X = 0; X < Grid[Y].Num(); ++X)
				if (Grid[Y][X] == Focus)
				{
					const int32 To = (Y + Dy + Grid.Num()) % Grid.Num(), N = Grid[To].Num();
					const int32 Col = Dy ? FMath::Clamp(FMath::FloorToInt32((X + 0.5f) / Grid[Y].Num() * N), 0, N - 1) : (X + Dx + N) % N;
					FSlateApplication::Get().SetKeyboardFocus(Grid[To][Col], EFocusCause::Navigation);
					return true;
				}
		return false;
	}
	void RubOut()
	{
		if (Box.bReplace) Words.Reset(); else Words.LeftChopInline(1);
		Box.bReplace = false;
		if (Words.IsEmpty()) bLarge = true;
	}

	enum class EAnswer : uint8 { No, Yes, Third };
	void Finish(EAnswer Answer);

	virtual bool SupportsKeyboardFocus() const override { return true; }

	virtual FReply OnPreviewKeyDown(const FGeometry&, const FKeyEvent& E) override
	{
		const FKey K = E.GetKey();
		if (K == EKeys::Gamepad_DPad_Left || K == EKeys::Gamepad_LeftStick_Left) Step(-1, 0);
		else if (K == EKeys::Gamepad_DPad_Right || K == EKeys::Gamepad_LeftStick_Right) Step(1, 0);
		else if (K == EKeys::Gamepad_DPad_Up || K == EKeys::Gamepad_LeftStick_Up) Step(0, -1);
		else if (K == EKeys::Gamepad_DPad_Down || K == EKeys::Gamepad_LeftStick_Down) Step(0, 1);
		else if (K == EKeys::Enter) Finish(EAnswer::Yes);
		else if (K == EKeys::Escape) Finish(EAnswer::No);
		// The controller's X and Y come as E and R (AshGamepad.h); from a keyboard they are letters.
		else if (AshPad::Active() && K == EKeys::E) RubOut();
		else if (AshPad::Active() && K == EKeys::R) Type(TEXT(" "));
		else return FReply::Unhandled();
		return FReply::Handled();
	}
	// Typing after the controller was in use: the letters come here from whatever button has the focus.
	virtual FReply OnKeyChar(const FGeometry&, const FCharacterEvent& E) override
	{
		if (E.GetCharacter() < 32) return FReply::Unhandled();  // a controller sends keys, never letters
		Type(FString::Chr(E.GetCharacter()));
		return FReply::Handled().SetUserFocus(Line.ToSharedRef(), EFocusCause::SetDirectly);
	}
};

TWeakPtr<SAshWriteWindow> WriteOpen;  // the viewport keeps it alive

void SAshWriteWindow::Finish(EAnswer Answer)
{
	Words.TrimStartAndEndInline();
	if ((Answer == EAnswer::Yes && Words.IsEmpty()) || (Answer == EAnswer::No && Box.bMust)) return;
	const TSharedRef<SWidget> Keep = AsShared();
	if (GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(Keep);
	WriteOpen.Reset();
	AshPad::Restore(GI.Get());
	const AshWrite::FQuestion Was = MoveTemp(Box);
	Box = {};
	UE_LOG(LogAshWrite, Display, TEXT("Written: %s"), Answer == EAnswer::Yes ? *FString::Printf(TEXT("%d letters"), Words.Len()) : Answer == EAnswer::Third ? *Was.Third : TEXT("nothing"));
	if (Answer == EAnswer::Yes && Was.Done) Was.Done(Words);
	else if (Answer == EAnswer::Third && Was.OnThird) Was.OnThird();
	else if (Answer == EAnswer::No && Was.Refused) Was.Refused();
}
}  // namespace

void AshWrite::Ask(UGameInstance* GI, FQuestion Box)
{
	Close();
	if (!GI || !GEngine || !GEngine->GameViewport) return;
	const bool bMust = Box.bMust;
	const TSharedRef<SAshWriteWindow> W = SNew(SAshWriteWindow).Box(MoveTemp(Box));
	W->GI = GI;
	WriteOpen = W;
	GEngine->GameViewport->AddViewportWidgetContent(W, kWriteZ);
	AshPad::Menu(W, kWriteZ, bMust ? TEXT("D-pad, A: letter    X: rub out    Y: space") : TEXT("D-pad, A: letter    X: rub out    Y: space    B: cancel"));
	AshPad::Restore(GI);
	FSlateApplication::Get().SetKeyboardFocus(AshPad::Active() ? StaticCastSharedPtr<SWidget>(W->FirstKey) : StaticCastSharedPtr<SWidget>(W->Line), EFocusCause::Navigation);
}

bool AshWrite::IsOpen() { return WriteOpen.IsValid(); }
FString AshWrite::Text() { const TSharedPtr<SAshWriteWindow> W = WriteOpen.Pin(); return W ? W->Words : FString(); }
void AshWrite::Close()
{
	if (const TSharedPtr<SAshWriteWindow> W = WriteOpen.Pin()) { W->Box.bMust = false; W->Finish(SAshWriteWindow::EAnswer::No); }
}

void AshWrite::Answer(const FString& Words)
{
	const TSharedPtr<SAshWriteWindow> W = WriteOpen.Pin();
	if (!W) return;
	if (!Words.IsEmpty()) W->Words = Words.Left(W->Box.Max);
	W->Finish(SAshWriteWindow::EAnswer::Yes);
}

// As typed on a keyboard, a letter at a time, or one of the buttons (tests).
static FAutoConsoleCommand GAshWriteCmd(TEXT("Ash.Write"), TEXT("Ash.Write <words> | third: type into the open box, or press its third button"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A)
	{
		const TSharedPtr<SAshWriteWindow> W = WriteOpen.Pin();
		if (!W || !A.Num()) return;
		if (A.Num() == 1 && A[0] == TEXT("third")) { W->Finish(SAshWriteWindow::EAnswer::Third); return; }
		for (const TCHAR Ch : FString::Join(A, TEXT(" "))) FSlateApplication::Get().ProcessKeyCharEvent(FCharacterEvent(Ch, FModifierKeysState(), 0, false));
	}));
