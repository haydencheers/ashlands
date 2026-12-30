#include "AshChargenWindow.h"
#include "AshGamepad.h"
#include "AshOptions.h"

#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
const FLinearColor CgPanel(0.011f, 0.009f, 0.006f, 1.f);
const FLinearColor CgText(0.87f, 0.78f, 0.6f, 1.f);
const FLinearColor CgHeading(0.95f, 0.88f, 0.55f, 1.f);
const FLinearColor CgDim(0.6f, 0.53f, 0.4f, 1.f);
const FLinearColor CgRow(0.025f, 0.02f, 0.014f, 1.f);
const FLinearColor CgRowSelected(0.16f, 0.12f, 0.06f, 1.f);
const FLinearColor CgButton(0.22f, 0.17f, 0.11f, 1.f);

TSharedRef<STextBlock> CgLabel(const FString& Text, const FLinearColor& Colour, int32 Size = 14, bool bWrap = false)
{
	return SNew(STextBlock).Text(FText::FromString(Text)).Font(FCoreStyle::GetDefaultFontStyle("Regular", Size)).ColorAndOpacity(Colour).AutoWrapText(bWrap);
}

// With what the pad and the keyboard have for it.
// Named anew all the time: a nudge of the mouse or the controller changes whose buttons are meant, for all of them at once.
TAttribute<FText> CgKeyed(const TCHAR* Text, const TCHAR* Pad, const FKey& Key)
{
	return TAttribute<FText>::CreateLambda([Text, Pad, Key]() { return FText::FromString(FString::Printf(TEXT("%s  (%s)"), Text, AshPad::Active() ? *AshPad::Button(Pad) : *AshOptions::WindowKeyName(Key))); });
}
// The arrows about a face or a head of hair: what turns them stands on them.
TAttribute<FText> CgArrow(bool bOn, const TCHAR* Pad, const FKey& Key)
{
	return TAttribute<FText>::CreateLambda([bOn, Pad, Key]()
	{
		const FString By = AshPad::Active() ? AshPad::Button(Pad) : Key.IsValid() ? AshOptions::WindowKeyName(Key) : FString();
		return FText::FromString(bOn ? TEXT(">") + (By.IsEmpty() ? By : TEXT("  ") + By) : (By.IsEmpty() ? By : By + TEXT("  ")) + TEXT("<"));
	});
}

TSharedRef<SWidget> CgButtonWidget(TAttribute<FText> Text, TFunction<void()> Click, float Width = 90.f)
{
	return SNew(SButton).ButtonColorAndOpacity(CgButton).OnClicked_Lambda([Click]() { const TFunction<void()> Do = Click; Do(); return FReply::Handled(); })
		[SNew(SBox).MinDesiredWidth(Width).HAlign(HAlign_Center)
			[SNew(STextBlock).Text(MoveTemp(Text)).Font(FCoreStyle::GetDefaultFontStyle("Regular", 14)).ColorAndOpacity(CgText)]];
}
TSharedRef<SWidget> CgButtonWidget(const FString& Text, TFunction<void()> Click, float Width = 90.f) { return CgButtonWidget(TAttribute<FText>(FText::FromString(Text)), MoveTemp(Click), Width); }
}  // namespace

void SAshChargenWindow::Construct(const FArguments& InArgs)
{
	Menu = InArgs._Menu;
	Choices = InArgs._Choices;
	Selected = InArgs._Selected;
	bFemale = InArgs._Female;
	Look[0] = InArgs._Face;
	Look[1] = InArgs._Hair;
	Looks = InArgs._Looks;
	OnLook = InArgs._OnLook;
	OnTurn = InArgs._OnTurn;
	Details = InArgs._Details;
	OnDone = InArgs._OnDone;
	OnEdit = InArgs._OnEdit;
	OnBack = InArgs._OnBack;
	if (Selected.IsEmpty() && Choices.Num()) Selected = Choices[0].Id;

	const bool bAsks = Menu == EAshChargenMenu::Questions, bLooks = Menu == EAshChargenMenu::Race;
	TSharedRef<SVerticalBox> Body = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)[CgLabel(InArgs._Title, CgHeading, 20)];
	TSharedRef<SHorizontalBox> Bottom = SNew(SHorizontalBox);
	const auto Press = [&](TAttribute<FText> Text, TFunction<void()> Do, float After = 8.f) { Bottom->AddSlot().AutoWidth().Padding(0, 0, After, 0)[CgButtonWidget(Text, MoveTemp(Do))]; };
	if (OnBack.IsBound()) Press(CgKeyed(TEXT("Back"), TEXT("B"), EKeys::Escape), [this]() { const FSimpleDelegate Do = OnBack; Do.ExecuteIfBound(); });
	Bottom->AddSlot().FillWidth(1.f)[SNullWidget::NullWidget];

	// The rows, or the answers in full.
	SAssignNew(ListBox, SVerticalBox);
	for (int32 I = 0; I < Choices.Num(); ++I)
	{
		TSharedPtr<SButton> Button;
		const auto IsSelected = [this, I]() { return Choices[I].Id == Selected; };
		ListBox->AddSlot().AutoHeight().Padding(0, bAsks ? 6 : 1)
		[
			SAssignNew(Button, SButton).ButtonColorAndOpacity_Lambda([IsSelected]() { return FSlateColor(IsSelected() ? CgRowSelected : CgRow); })
			.ContentPadding(bAsks ? FMargin(12.f, 10.f) : FMargin(4.f, 2.f))
			.OnClicked_Lambda([this, I]()
			{
				// On the controller, A on the row already chosen goes on; not past the faces.
				if (AshPad::Active() && Menu != EAshChargenMenu::Race && Choices[I].Id == Selected) Accept();
				else Select(I);
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Text(FText::FromString(Choices[I].Name)).Font(FCoreStyle::GetDefaultFontStyle("Regular", bAsks ? 15 : 14)).AutoWrapText(bAsks)
				.ColorAndOpacity_Lambda([IsSelected]() { return FSlateColor(IsSelected() ? CgHeading : CgText); })
			]
		];
		Buttons.Add(Button);
	}

	if (bAsks)
	{
		Body->AddSlot().AutoHeight().Padding(0, 6, 0, 18)[CgLabel(InArgs._Asked, CgText, 16, true)];
		Body->AddSlot().FillHeight(1.f)[SNew(SScrollBox) + SScrollBox::Slot()[ListBox.ToSharedRef()]];
	}
	else if (Menu == EAshChargenMenu::Review)
	{
		Body->AddSlot().FillHeight(1.f)[SNew(SScrollBox) + SScrollBox::Slot()[MakeDetails(InArgs._Review)]];
		auto Edit = [this](EAshChargenMenu M) { return [this, M]() { OnEdit.ExecuteIfBound(M); }; };
		Press(FText::FromString(TEXT("Name")), Edit(EAshChargenMenu::Name));
		Press(FText::FromString(TEXT("Race and face")), Edit(EAshChargenMenu::Race));
		Press(FText::FromString(TEXT("Class")), Edit(EAshChargenMenu::Class));
		Press(FText::FromString(TEXT("Birthsign")), Edit(EAshChargenMenu::Birthsign), 24.f);
	}
	else
	{
		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 16, 0)
			[SNew(SBox).WidthOverride(bLooks ? 190.f : 260.f)[SNew(SScrollBox) + SScrollBox::Slot()[ListBox.ToSharedRef()]]]
			+ SHorizontalBox::Slot().FillWidth(1.f)[SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(DetailBox, SVerticalBox)]];
		Body->AddSlot().FillHeight(1.f)[Row];
		if (bLooks)
		{
			const auto Chooser = [this](const TCHAR* Name, int32 Part) -> TSharedRef<SWidget>
			{
				return SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()[CgButtonWidget(Part ? CgArrow(false, TEXT("LT"), FKey()) : CgArrow(false, TEXT("LB"), EKeys::Q), [this, Part]() { NextLook(Part, -1); }, 44.f)]
					+ SHorizontalBox::Slot().FillWidth(1.f).HAlign(HAlign_Center).VAlign(VAlign_Center)
					[
						SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 14)).ColorAndOpacity(CgText)
						.Text_Lambda([this, Name, Part]() { return FText::FromString(FString::Printf(TEXT("%s %d of %d"), Name, Have[Part].Find(Look[Part]) + 1, Have[Part].Num())); })
					]
					+ SHorizontalBox::Slot().AutoWidth()[CgButtonWidget(Part ? CgArrow(true, TEXT("RT"), EKeys::R) : CgArrow(true, TEXT("RB"), EKeys::F), [this, Part]() { NextLook(Part, 1); }, 44.f)];
			};
			TSharedRef<SVerticalBox> Right = SNew(SVerticalBox)
				+ SVerticalBox::Slot().FillHeight(1.f).HAlign(HAlign_Center)
				[
					SAssignNew(FigureBox, SBox).WidthOverride(264.f).HeightOverride(445.f)
					[InArgs._Figure ? StaticCastSharedRef<SWidget>(SNew(SImage).Image(InArgs._Figure.Get())) : SNullWidget::NullWidget]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)[Chooser(TEXT("Face"), 0)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)[Chooser(TEXT("Hair"), 1)];
			Row->AddSlot().AutoWidth().Padding(16, 0, 0, 0)[SNew(SBox).WidthOverride(264.f)[Right]];
			Bottom->AddSlot().AutoWidth().Padding(0, 0, 24, 0)
				[CgButtonWidget(TAttribute<FText>::CreateLambda([this]() { return FText::FromString(FString(bFemale ? TEXT("Female") : TEXT("Male")) + (AshPad::Active() ? FString(TEXT("  (left stick click)")) : FString::Printf(TEXT("  (%s)"), *AshOptions::WindowKeyName(EKeys::X)))); }), [this]() { ChangeSex(); }, 110.f)];
		}
		if (Menu == EAshChargenMenu::Class)
		{
			if (InArgs._Questions) Press(CgKeyed(TEXT("Answer ten questions"), TEXT("LB"), EKeys::Q), [this]() { OnEdit.ExecuteIfBound(EAshChargenMenu::Questions); });
			Press(CgKeyed(TEXT("Make your own"), TEXT("RB"), EKeys::F), [this]() { OnEdit.ExecuteIfBound(EAshChargenMenu::Class); }, 24.f);
		}
	}
	if (!bAsks) Bottom->AddSlot().AutoWidth()[CgButtonWidget(CgKeyed(TEXT("OK"), TEXT("X"), EKeys::Enter), [this]() { Accept(); })];
	Body->AddSlot().AutoHeight().Padding(0, 12, 0, 0)[Bottom];

	ChildSlot.HAlign(HAlign_Center).VAlign(VAlign_Center)
	[
		SNew(SBox).WidthOverride(bLooks ? 1120.f : 980.f).HeightOverride(bAsks ? 520.f : 640.f)
		[
			SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(CgPanel).Padding(FMargin(20.f, 16.f))[Body]
		]
	];
	Refresh();
}

TSharedRef<SWidget> SAshChargenWindow::MakeDetails(const TArray<FString>& Lines) const
{
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	for (const FString& L : Lines)
	{
		if (L.StartsWith(TEXT("#")))
			Box->AddSlot().AutoHeight().Padding(0, 10, 0, 3)[CgLabel(L.Mid(1).TrimStart(), CgHeading, 15)];
		else
			Box->AddSlot().AutoHeight().Padding(0, 1)[CgLabel(L, L.StartsWith(TEXT("  ")) ? CgDim : CgText, 13, true)];
	}
	return Box;
}

void SAshChargenWindow::FitLook()
{
	for (int32 Part = 0; Part < 2; ++Part)
	{
		Have[Part] = Looks ? Looks(Selected, bFemale, Part) : TArray<FString>();
		if (!Have[Part].Contains(Look[Part])) Look[Part] = Have[Part].Num() ? Have[Part][0] : FString();
	}
	if (OnLook) OnLook(Selected, bFemale, Look[0], Look[1]);
}

void SAshChargenWindow::NextLook(int32 Part, int32 By)
{
	if (Part < 0 || Part > 1 || Have[Part].IsEmpty()) return;
	const int32 N = Have[Part].Num();
	Look[Part] = Have[Part][(FMath::Max(0, Have[Part].Find(Look[Part])) + By % N + N) % N];
	if (OnLook) OnLook(Selected, bFemale, Look[0], Look[1]);
}

void SAshChargenWindow::ChangeSex()
{
	bFemale = !bFemale;
	Refresh();
}

void SAshChargenWindow::Refresh()
{
	if (Menu == EAshChargenMenu::Race) FitLook();
	if (DetailBox.IsValid())
	{
		DetailBox->ClearChildren();
		TArray<FString> Lines = Details.IsBound() ? Details.Execute(Selected + (bFemale ? TEXT("|f") : TEXT(""))) : TArray<FString>();
		DetailBox->AddSlot().AutoHeight()[MakeDetails(Lines)];
	}
}

void SAshChargenWindow::Select(int32 Index)
{
	if (!Choices.IsValidIndex(Index)) return;
	Selected = Choices[Index].Id;
	if (Menu == EAshChargenMenu::Questions) { Accept(); return; }  // an answer is an answer
	Refresh();
}

void SAshChargenWindow::Accept()
{
	const FOnDone Do = OnDone;  // it takes this window away
	Do.ExecuteIfBound(FString(Selected), bFemale);
}

FReply SAshChargenWindow::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key)
{
	const FKey K = Key.GetKey();
	const bool bLooks = Menu == EAshChargenMenu::Race;
	// Enter, or X on the controller (which arrives as E).
	if (K == EKeys::Enter || (K == EKeys::E && Menu != EAshChargenMenu::Questions)) { Accept(); return FReply::Handled(); }
	if (K == EKeys::Escape && OnBack.IsBound()) { const FSimpleDelegate Do = OnBack; Do.ExecuteIfBound(); return FReply::Handled(); }
	if (Choices.Num() && (K == EKeys::Down || K == EKeys::Up))
	{
		const int32 Cur = Choices.IndexOfByPredicate([this](const FChoice& C) { return C.Id == Selected; });
		const int32 To = FMath::Clamp(Cur + (K == EKeys::Down ? 1 : -1), 0, Choices.Num() - 1);
		Selected = Choices[To].Id;
		if (Menu != EAshChargenMenu::Questions) Refresh();
		if (const TSharedPtr<SWidget> Row = Buttons[To].Pin())
			for (TSharedPtr<SWidget> P = Row->GetParentWidget(); P; P = P->GetParentWidget())
				if (P->GetType() == FName(TEXT("SScrollBox"))) { StaticCastSharedPtr<SScrollBox>(P)->ScrollDescendantIntoView(Row, false); break; }
		return FReply::Handled();
	}
	// The pad's shoulders arrive as Q and F, its Y as R.
	if (K == EKeys::Q || K == EKeys::F)
	{
		if (bLooks) { NextLook(0, K == EKeys::F ? 1 : -1); return FReply::Handled(); }
		if (Menu == EAshChargenMenu::Class) { OnEdit.ExecuteIfBound(K == EKeys::Q ? EAshChargenMenu::Questions : EAshChargenMenu::Class); return FReply::Handled(); }
	}
	if (bLooks && (K == EKeys::Gamepad_LeftTrigger || K == EKeys::Gamepad_RightTrigger)) { NextLook(1, K == EKeys::Gamepad_RightTrigger ? 1 : -1); return FReply::Handled(); }
	if (bLooks && K == EKeys::R) { NextLook(1, Key.IsShiftDown() ? -1 : 1); return FReply::Handled(); }
	if (bLooks && (K == EKeys::X || K == EKeys::Gamepad_LeftThumbstick)) { ChangeSex(); return FReply::Handled(); }
	return SCompoundWidget::OnKeyDown(Geometry, Key);
}

FReply SAshChargenWindow::OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Mouse)
{
	if (!OnTurn || !FigureBox || !Mouse.IsMouseButtonDown(EKeys::LeftMouseButton) || !FigureBox->GetCachedGeometry().IsUnderLocation(Mouse.GetScreenSpacePosition())) return FReply::Unhandled();
	OnTurn(-float(Mouse.GetCursorDelta().X) * 0.6f);
	return FReply::Handled();
}

void SAshChargenWindow::Tick(const FGeometry& Geometry, const double Now, const float Delta)
{
	SCompoundWidget::Tick(Geometry, Now, Delta);
	if (OnTurn && AshPad::Active()) OnTurn(-float(AshPad::RightStick().X) * 160.f * Delta);
}
