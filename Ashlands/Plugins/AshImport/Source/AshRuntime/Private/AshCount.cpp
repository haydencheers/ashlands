#include "AshCount.h"
#include "AshGamepad.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshCount, Log, All);

namespace
{
constexpr int32 kCountZ = 84;  // over the lists (72), under message boxes (85)
const FLinearColor CountPanel(0.03f, 0.024f, 0.017f, 1.f);
const FLinearColor CountText(0.87f, 0.78f, 0.6f, 1.f);
const FLinearColor CountHeading(0.95f, 0.88f, 0.55f, 1.f);
const FLinearColor CountDim(0.55f, 0.49f, 0.38f, 1.f);
const FLinearColor CountButton(0.22f, 0.17f, 0.11f, 1.f);

class SAshCountWindow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshCountWindow) {}
		SLATE_ARGUMENT(AshCount::FQuestion, Box)
	SLATE_END_ARGS()

	int32 Max = 1, Now = 1;
	bool bTyping = false;  // the digits typed so far are the number
	AshCount::FQuestion Box;
	TWeakObjectPtr<UGameInstance> GI;
	TWeakPtr<SWidget> Before;  // the row that asked, to go back to
	TSharedPtr<SButton> Ok;

	void Construct(const FArguments& A)
	{
		Box = A._Box;
		Max = FMath::Max(1, Box.Max);
		Now = FMath::Clamp(Box.Start, 1, Max);
		const FString Big = FString::FromInt(Box.Big);
		auto Label = [](const FString& T, const FLinearColor& C, int32 Size) { return SNew(STextBlock).Text(FText::FromString(T)).Font(FCoreStyle::GetDefaultFontStyle("Regular", Size)).ColorAndOpacity(C); };
		// Only OK can hold the focus, so A and Enter always mean it.
		auto Step = [this, Label](const FString& T, int32 By)
		{
			return SNew(SButton).IsFocusable(false).ButtonColorAndOpacity(CountButton).HAlign(HAlign_Center)
				.OnClicked_Lambda([this, By]() { Set(Now + By); return FReply::Handled(); })[SNew(SBox).MinDesiredWidth(34.f).HAlign(HAlign_Center)[Label(T, CountText, 15)]];
		};
		const bool bPad = AshPad::Active();
		ChildSlot
		[
			// Dims what is underneath and keeps clicks from it.
			SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(0, 0, 0, 0.45f))
			.HAlign(HAlign_Center).VAlign(VAlign_Center)
			.OnMouseButtonDown_Lambda([](const FGeometry&, const FPointerEvent&) { return FReply::Handled(); })
			[
				SNew(SBox).WidthOverride(560.f)
				[
					SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(CountPanel).Padding(FMargin(20.f, 16.f))
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(Box.Title)).AutoWrapText(true).Font(FCoreStyle::GetDefaultFontStyle("Regular", 17)).ColorAndOpacity(CountHeading)]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, Box.Text.IsEmpty() ? 0 : 6, 0, 0)
						[
							SNew(STextBlock).Text(FText::FromString(Box.Text)).AutoWrapText(true).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13)).ColorAndOpacity(CountText)
							.Visibility(Box.Text.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible)
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 14, 0, 4)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 6, 0)[Step(TEXT("-") + Big, -Box.Big)]
							+ SHorizontalBox::Slot().AutoWidth()[Step(TEXT("-1"), -1)]
							+ SHorizontalBox::Slot().FillWidth(1.f).HAlign(HAlign_Center).VAlign(VAlign_Center)
							[
								SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 20)).ColorAndOpacity(CountText)
								.Text_Lambda([this]() { return FText::FromString(Box.Number ? Box.Number(Now) : FString::Printf(TEXT("%d of %d"), Now, Max)); })
							]
							+ SHorizontalBox::Slot().AutoWidth()[Step(TEXT("+1"), 1)]
							+ SHorizontalBox::Slot().AutoWidth().Padding(6, 0, 0, 0)[Step(TEXT("+") + Big, Box.Big)]
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 6)
						[
							SNew(SSlider).IsFocusable(false).MinValue(1.f).MaxValue(float(FMath::Max(2, Max))).SliderBarColor(CountDim).SliderHandleColor(CountHeading)
							.Value_Lambda([this]() { return float(Now); }).OnValueChanged_Lambda([this](float V) { Set(FMath::RoundToInt(V)); })
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
						[
							SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 14)).ColorAndOpacity(CountText).AutoWrapText(true)
							.Text_Lambda([this]() { return FText::FromString(Box.Detail ? Box.Detail(Now) : FString()); })
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 12)
						[
							SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 11)).ColorAndOpacity(CountDim).AutoWrapText(true)
							.Text(FText::FromString(bPad ? TEXT("D-pad left and right: 1.   Up and down: ") + Big + TEXT(".") : TEXT("Left and right: 1.   Up and down: ") + Big + TEXT(".   Or type the number.")))
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth()
							[
								SNew(SButton).IsFocusable(false).IsEnabled(Box.bThird).ButtonColorAndOpacity(CountButton).OnClicked_Lambda([this]() { Third(); return FReply::Handled(); })
								.Visibility(Box.Third.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)
								[Label(AshPad::Say(Box.Third + (bPad ? TEXT("  (X)") : TEXT("  (E)"))), Box.bThird ? CountText : CountDim, 15)]
							]
							+ SHorizontalBox::Slot().FillWidth(1.f)
							+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)
							[
								SNew(SButton).IsFocusable(false).ButtonColorAndOpacity(CountButton).OnClicked_Lambda([this]() { Finish(EAnswer::No); return FReply::Handled(); })
								[Label(AshPad::Say(bPad ? TEXT("Cancel  (B)") : TEXT("Cancel  (Esc)")), CountText, 15)]
							]
							+ SHorizontalBox::Slot().AutoWidth()
							[
								SAssignNew(Ok, SButton).ButtonColorAndOpacity(CountButton).OnClicked_Lambda([this]() { Finish(EAnswer::Yes); return FReply::Handled(); })
								[Label(AshPad::Say(Box.Yes + (bPad ? TEXT("  (A)") : TEXT("  (Enter)"))), CountText, 15)]
							]
						]
					]
				]
			]
		];
	}

	void Set(int32 To) { Now = FMath::Clamp(To, 1, Max); bTyping = false; }

	enum class EAnswer : uint8 { No, Yes, Third };
	void Finish(EAnswer Answer);
	void Third()
	{
		if (Box.Third.IsEmpty() || !Box.bThird) return;
		if (Box.OnThird) Finish(EAnswer::Third); else Set(Max);
	}

	virtual bool SupportsKeyboardFocus() const override { return true; }

	virtual FReply OnPreviewKeyDown(const FGeometry&, const FKeyEvent& E) override
	{
		const FKey K = E.GetKey();
		if (K == EKeys::Left || K == EKeys::Gamepad_DPad_Left || K == EKeys::Gamepad_LeftStick_Left) Set(Now - 1);
		else if (K == EKeys::Right || K == EKeys::Gamepad_DPad_Right || K == EKeys::Gamepad_LeftStick_Right) Set(Now + 1);
		else if (K == EKeys::Up || K == EKeys::Gamepad_DPad_Up || K == EKeys::Gamepad_LeftStick_Up) Set(Now + Box.Big);
		else if (K == EKeys::Down || K == EKeys::Gamepad_DPad_Down || K == EKeys::Gamepad_LeftStick_Down) Set(Now - Box.Big);
		else if (K == EKeys::Home) Set(1);
		else if (K == EKeys::End) Set(Max);
		else if (K == EKeys::E) Third();
		else if (K == EKeys::Enter) Finish(EAnswer::Yes);
		else if (K == EKeys::BackSpace) { Now = FMath::Max(1, Now / 10); bTyping = Now > 1; }
		else if (K == EKeys::Escape) Finish(EAnswer::No);
		else if (const int32 D = Digit(K); D >= 0)
		{
			Now = FMath::Clamp(bTyping ? Now * 10 + D : D, 1, Max);
			bTyping = true;
		}
		else return FReply::Unhandled();
		return FReply::Handled();
	}

	virtual FReply OnMouseWheel(const FGeometry&, const FPointerEvent& E) override { Set(Now + (E.GetWheelDelta() > 0 ? 1 : -1)); return FReply::Handled(); }

private:
	static int32 Digit(const FKey& K)
	{
		static const FKey Row[] = {EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine};
		static const FKey Pad[] = {EKeys::NumPadZero, EKeys::NumPadOne, EKeys::NumPadTwo, EKeys::NumPadThree, EKeys::NumPadFour, EKeys::NumPadFive, EKeys::NumPadSix, EKeys::NumPadSeven, EKeys::NumPadEight, EKeys::NumPadNine};
		for (int32 I = 0; I < 10; ++I) if (K == Row[I] || K == Pad[I]) return I;
		return -1;
	}
};

TWeakPtr<SAshCountWindow> CountOpen;  // the viewport keeps it alive

void SAshCountWindow::Finish(EAnswer Answer)
{
	const TSharedRef<SWidget> Keep = AsShared();
	if (GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(Keep);
	CountOpen.Reset();
	AshPad::Restore(GI.Get());
	// Back on the row that asked, so a list rebuilt by the answer keeps its place.
	if (const TSharedPtr<SWidget> Row = Before.Pin()) FSlateApplication::Get().SetKeyboardFocus(Row, EFocusCause::Navigation);
	UE_LOG(LogAshCount, Display, TEXT("How many: %s"), Answer == EAnswer::Yes ? *FString::FromInt(Now) : Answer == EAnswer::Third ? *Box.Third : TEXT("none"));
	const AshCount::FQuestion Was = MoveTemp(Box);
	Box = {};
	if (Answer == EAnswer::Yes && Was.Done) Was.Done(Now);
	else if (Answer == EAnswer::Third && Was.OnThird) Was.OnThird();
	else if (Answer == EAnswer::No && Was.Refused) Was.Refused();
}
}  // namespace

void AshCount::Ask(UGameInstance* GI, const FString& Title, int32 Max, int32 Start, TFunction<FString(int32)> Detail, TFunction<void(int32)> Done)
{
	FQuestion Box;
	Box.Title = Title;
	Box.Max = Max;
	Box.Start = Start;
	Box.Detail = MoveTemp(Detail);
	Box.Done = MoveTemp(Done);
	Ask(GI, MoveTemp(Box));
}

void AshCount::Ask(UGameInstance* GI, FQuestion Box)
{
	Close();
	if (!GI || !GEngine || !GEngine->GameViewport) return;
	const FString Title = Box.Title;
	const FString Hint = FString(TEXT("D-pad: change the number    ")) + (Box.Third.IsEmpty() || !Box.bThird ? FString() : FString::Printf(TEXT("X: %s    "), *Box.Third.ToLower()))
		+ FString::Printf(TEXT("A: %s    B: cancel"), Box.Yes == TEXT("OK") ? TEXT("OK") : *Box.Yes.ToLower());
	const TSharedRef<SAshCountWindow> W = SNew(SAshCountWindow).Box(MoveTemp(Box));
	W->GI = GI;
	W->Before = FSlateApplication::Get().GetUserFocusedWidget(0);
	CountOpen = W;
	GEngine->GameViewport->AddViewportWidgetContent(W, kCountZ);
	AshPad::Menu(W, kCountZ, Hint);
	AshPad::Restore(GI);  // the cursor and the keys come here, also when nothing was open before
	FSlateApplication::Get().SetKeyboardFocus(W->Ok, EFocusCause::Navigation);
	UE_LOG(LogAshCount, Display, TEXT("%s (1 to %d)"), *Title, W->Max);
}

bool AshCount::IsOpen() { return CountOpen.IsValid(); }
int32 AshCount::Shown() { const TSharedPtr<SAshCountWindow> W = CountOpen.Pin(); return W ? W->Now : 0; }
int32 AshCount::Most() { const TSharedPtr<SAshCountWindow> W = CountOpen.Pin(); return W ? W->Max : 0; }

void AshCount::Close()
{
	if (const TSharedPtr<SAshCountWindow> W = CountOpen.Pin()) W->Finish(SAshCountWindow::EAnswer::No);
}

FString AshCount::Text() { const TSharedPtr<SAshCountWindow> W = CountOpen.Pin(); return W ? W->Box.Text + TEXT("\n") + W->Box.Third : FString(); }

// Ash.Count <n|all|third|none>: answer the box (tests).
static FAutoConsoleCommand GAshCountCmd(TEXT("Ash.Count"), TEXT("Ash.Count <n|all|third|none>: answer \"how many?\"; third: its third button"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A)
	{
		const TSharedPtr<SAshCountWindow> W = CountOpen.Pin();
		if (!W || !A.Num()) return;
		if (A[0] == TEXT("third")) { W->Third(); return; }
		W->Set(A[0] == TEXT("all") ? W->Max : FCString::Atoi(*A[0]));
		W->Finish(A[0] != TEXT("none") ? SAshCountWindow::EAnswer::Yes : SAshCountWindow::EAnswer::No);
	}));
