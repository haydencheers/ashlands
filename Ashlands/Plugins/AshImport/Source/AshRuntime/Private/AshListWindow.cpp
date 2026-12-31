#include "AshListWindow.h"
#include "AshColours.h"
#include "AshGamepad.h"
#include "AshOptions.h"
#include "AshQuickKeys.h"

#include "Framework/Application/SlateApplication.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
const FLinearColor ListPanel(0.03f, 0.024f, 0.017f, 1.f);
const FLinearColor ListGold(0.87f, 0.78f, 0.6f, 1.f);
const FLinearColor ListHeading(0.95f, 0.88f, 0.55f, 1.f);
const FLinearColor ListDim(0.45f, 0.42f, 0.36f, 1.f);
const FLinearColor ListButton(0.22f, 0.17f, 0.11f, 1.f);

FSlateFontInfo ListFont(int32 Size) { return FCoreStyle::GetDefaultFontStyle("Regular", Size); }
}  // namespace

void SAshListWindow::Construct(const FArguments& InArgs)
{
	OnClose = InArgs._OnClose;
	OnBind = InArgs._OnBind;
	TSharedRef<SHorizontalBox> Columns = SNew(SHorizontalBox);
	for (int32 I = 0; I < 2; ++I)
		Columns->AddSlot().FillWidth(TAttribute<float>::CreateLambda([this, I]() { return I && bWide ? 0.001f : 1.f; })).Padding(I ? 8 : 0, 0, I ? 0 : 8, 0)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)[SAssignNew(Heading[I], STextBlock).Font(ListFont(15)).ColorAndOpacity(ListHeading)]
			+ SVerticalBox::Slot().FillHeight(1.f)[SAssignNew(Column[I], SScrollBox)]
		];
	Columns->AddSlot().AutoWidth()[SAssignNew(Side, SBox).Visibility(EVisibility::Collapsed)];
	ChildSlot
	.HAlign(HAlign_Center)
	.VAlign(VAlign_Center)
	[
		SAssignNew(Whole, SBox).WidthOverride(980.f).HeightOverride(560.f)
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(ListPanel)
			.Padding(FMargin(18.f, 14.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[SAssignNew(TitleText, STextBlock).Font(ListFont(19)).ColorAndOpacity(ListHeading)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 10)[SAssignNew(StatusText, STextBlock).Font(ListFont(14)).ColorAndOpacity(ListGold).AutoWrapText(true)]
				+ SVerticalBox::Slot().AutoHeight()[SAssignNew(TabStrip, SHorizontalBox)]
				+ SVerticalBox::Slot().FillHeight(1.f)[Columns]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 0)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 16, 0)[SAssignNew(DetailText, STextBlock).Font(ListFont(12)).ColorAndOpacity(ListGold).AutoWrapText(true)]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)
					[
						SNew(SButton)
						.ButtonColorAndOpacity(ListButton)
						.OnClicked_Lambda([this]() { OnClose.ExecuteIfBound(); return FReply::Handled(); })
						[SNew(STextBlock).Text(FText::FromString(AshPad::Say(AshPad::Active() ? TEXT("Done  (B)") : TEXT("Done")))).Font(ListFont(15)).ColorAndOpacity(ListGold)]
					]
				]
			]
		]
	];
}

void SAshListWindow::Set(const FString& Title, const FString& InStatus, const TArray<FString>& Headings, TArray<FAshRow> InRows)
{
	// The row with the focus keeps it when the list is rebuilt: found again by name (without its count), else by place.
	auto NameOf = [](const FString& Label) { const int32 Count = Label.Find(TEXT(" x"), ESearchCase::CaseSensitive, ESearchDir::FromEnd); return Count > 0 ? Label.Left(Count) : Label; };
	FString FocusName;
	int32 FocusColumn = -1, FocusPlace = 0;
	for (int32 N = 0, Place[2] = {}; N < Buttons.Num() && N < Rows.Num(); ++N)
	{
		const int32 C = Rows[N].Column == 1 ? 1 : 0;
		if (const TSharedPtr<SWidget> W = Buttons[N].Pin(); W && W->HasKeyboardFocus()) { FocusName = NameOf(Rows[N].Label); FocusColumn = C; FocusPlace = Place[C]; }
		++Place[C];
	}
	TitleText->SetText(FText::FromString(Title));
	Status = InStatus;
	StatusText->SetText(FText::FromString(Status));
	const float Offset[2] = {Column[0]->GetScrollOffset(), Column[1]->GetScrollOffset()};
	for (int32 I = 0; I < 2; ++I)
	{
		Heading[I]->SetText(FText::FromString(Headings.IsValidIndex(I) ? Headings[I] : FString()));
		Column[I]->ClearChildren();
	}
	Rows = MoveTemp(InRows);
	Bindable.Reset();
	Buttons.Reset();
	bool bRight = Headings.Num() > 1;
	for (int32 N = 0; N < Rows.Num(); ++N)
	{
		const FAshRow& R = Rows[N];
		bRight |= R.Column == 1;
		TSharedPtr<SButton> Button;
		// Of goods the price stands in a column of its own, and one of a kind is not counted.
		FString Name = R.Label, Price;
		if (((!Tabs.IsEmpty() && !R.Tip.IsEmpty()) || Side->GetVisibility() == EVisibility::Visible) && R.Label.Split(TEXT("  -  "), &Name, &Price, ESearchCase::CaseSensitive, ESearchDir::FromEnd)) Name.RemoveFromEnd(TEXT(" x1"));
		Column[R.Column == 1 ? 1 : 0]->AddSlot().Padding(0, 1)
		[
			SAssignNew(Button, SButton)
			.ButtonColorAndOpacity(ListButton)
			// A thing that is worn, or too dear, can be looked at like any other: a run of those let nobody past with a controller (the owner,
			// 30 December). Choosing it does nothing (Pick).
			.IsEnabled(R.bEnabled || !R.Tip.IsEmpty())
			.OnClicked_Lambda([this, N]() { Pick(N); return FReply::Handled(); })
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f)
				[SNew(STextBlock).Text(FText::FromString(Name)).Font(ListFont(14)).ColorAndOpacity(R.bEnabled ? ListGold : ListDim).OverflowPolicy(ETextOverflowPolicy::Ellipsis)]
				+ SHorizontalBox::Slot().AutoWidth().Padding(R.Note.IsEmpty() ? 0 : 8, 0, 0, 0)
				[SNew(STextBlock).Text(FText::FromString(R.Note)).Font(ListFont(14)).ColorAndOpacity(R.Tone > 0 ? AshColours::Good : R.Tone < 0 ? AshColours::Bad : ListHeading)]
				+ SHorizontalBox::Slot().AutoWidth().Padding(Price.IsEmpty() ? 0 : 14, 0, 0, 0)
				[SNew(SBox).MinDesiredWidth(Price.IsEmpty() ? 0.f : 80.f).HAlign(HAlign_Right)[SNew(STextBlock).Text(FText::FromString(Price)).Font(ListFont(14)).ColorAndOpacity(R.bEnabled ? ListHeading : ListDim)]]
			]
		];
		Buttons.Add(Button);
		if (!R.Tip.IsEmpty()) Button->SetToolTipText(FText::FromString(R.Tip));
		if (!R.QuickKey.IsEmpty()) Bindable.Emplace(Button, R.QuickKey);
	}
	// Room for the detail is kept while any row has one, so the list does not jump about.
	DetailRow = INDEX_NONE;
	bDetail = Rows.ContainsByPredicate([](const FAshRow& R) { return !R.Tip.IsEmpty(); });
	DetailText->SetText(FText::FromString(bDetail ? TEXT(" \n \n ") : TEXT("")));
	Column[1]->SetVisibility(bRight ? EVisibility::Visible : EVisibility::Collapsed);
	for (int32 I = 0; I < 2; ++I) Column[I]->SetScrollOffset(Offset[I]);
	if (FocusColumn < 0) return;
	TSharedPtr<SWidget> Again, AtPlace;
	for (int32 N = 0, Place = 0; N < Rows.Num(); ++N)
	{
		if ((Rows[N].Column == 1 ? 1 : 0) != FocusColumn || !Rows[N].bEnabled) { Place += (Rows[N].Column == 1 ? 1 : 0) == FocusColumn; continue; }
		if (NameOf(Rows[N].Label) == FocusName && !Again) Again = Buttons[N].Pin();
		if (Place++ <= FocusPlace) AtPlace = Buttons[N].Pin();
	}
	if (const TSharedPtr<SWidget> To = Again ? Again : AtPlace) FSlateApplication::Get().SetKeyboardFocus(To, EFocusCause::Navigation);
}

void SAshListWindow::Tick(const FGeometry& Geometry, const double Now, const float Delta)
{
	SCompoundWidget::Tick(Geometry, Now, Delta);
	if (!bDetail) return;
	int32 At = INDEX_NONE;
	for (int32 N = 0; N < Buttons.Num() && N < Rows.Num(); ++N)
		if (const TSharedPtr<SWidget> W = Buttons[N].Pin(); W && !Rows[N].Tip.IsEmpty())
		{
			if (!AshPad::Active() && W->IsHovered()) { At = N; break; }
			if (W->HasKeyboardFocus()) At = N;
		}
	if (At == DetailRow) return;
	DetailRow = At;
	// Always three lines high: what does not fit runs on along the last.
	TArray<FString> Lines, Shown = {TEXT(" "), TEXT(" "), TEXT(" ")};
	if (At != INDEX_NONE) Rows[At].Tip.ParseIntoArray(Lines, TEXT("\n"));
	for (int32 I = 0; I < Lines.Num(); ++I) if (I < 3) Shown[I] = Lines[I]; else Shown[2] += TEXT("     ") + Lines[I];
	DetailText->SetText(FText::FromString(FString::Join(Shown, TEXT("\n"))));
}

bool SAshListWindow::Pick(int32 Index)
{
	if (!Rows.IsValidIndex(Index) || !Rows[Index].bEnabled || !Rows[Index].Do) return false;
	const TFunction<void()> Do = Rows[Index].Do;  // a copy: it may replace the rows
	Do();
	return true;
}

FReply SAshListWindow::OnPreviewMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Mouse)
{
	if (!Capture) return FReply::Unhandled();
	const TFunction<void(FKey)> Taken = MoveTemp(Capture);
	Capture = nullptr;
	Taken(Mouse.GetEffectingButton());
	return FReply::Handled();
}

FReply SAshListWindow::OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Key)
{
	if (!Capture) return SCompoundWidget::OnPreviewKeyDown(Geometry, Key);
	if (Key.IsRepeat()) return FReply::Handled();  // the key that chose the row, still held
	const TFunction<void(FKey)> Taken = MoveTemp(Capture);
	Capture = nullptr;
	Taken(Key.GetKey());
	return FReply::Handled();
}

FReply SAshListWindow::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key)
{
	if (Key.GetKey() == EKeys::Escape) { OnClose.ExecuteIfBound(); return FReply::Handled(); }
	if (!Tabs.IsEmpty() && (Key.GetKey() == EKeys::Q || Key.GetKey() == EKeys::F)) { NextTab(Key.GetKey() == EKeys::F ? 1 : -1); return FReply::Handled(); }
	if (const int32 Number = AshNumberKey(Key.GetKey()))
		for (const auto& [Row, What] : Bindable)
			if (const TSharedPtr<SWidget> W = Row.Pin(); W && (W->IsHovered() || W->HasKeyboardFocus()))
			{
				OnBind.ExecuteIfBound(Number, FString(What));
				return FReply::Handled();
			}
	return FReply::Unhandled();
}

void SAshListWindow::SetSide(TSharedPtr<SWidget> What)
{
	const FVector2D Of = SideSize();
	Side->SetVisibility(What ? EVisibility::Visible : EVisibility::Collapsed);
	Side->SetContent(What ? What.ToSharedRef() : SNullWidget::NullWidget);
	Side->SetWidthOverride(Of.X);
	Side->SetHeightOverride(Of.Y);
	Whole->SetWidthOverride(What ? 1200.f : 980.f);
	Whole->SetHeightOverride(What ? 700.f : 560.f);
}

int32 SAshListWindow::InHand() const
{
	int32 At = INDEX_NONE;
	for (int32 N = 0; N < Buttons.Num(); ++N)
		if (const TSharedPtr<SWidget> W = Buttons[N].Pin())
		{
			if (!AshPad::Active() && W->IsHovered()) return N;
			if (W->HasKeyboardFocus()) At = N;
		}
	return At;
}

void SAshListWindow::SetTabs(TArray<FTab> InTabs, int32 Shown, TFunction<void(int32)> Choose)
{
	Tabs = MoveTemp(InTabs);
	ShownTab = Shown;
	ChooseTab = MoveTemp(Choose);
	TabStrip->ClearChildren();
	Whole->SetWidthOverride(Tabs.IsEmpty() ? 980.f : 1180.f);
	Whole->SetHeightOverride(Tabs.IsEmpty() ? 560.f : 660.f);
	const auto Hint = [this](const TCHAR* Pad, const FKey& Key)
	{
		TabStrip->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(4, 0, 8, 10)[SNew(STextBlock).Text(FText::FromString(AshPad::Active() ? AshPad::Button(Pad) : AshOptions::WindowKeyName(Key))).Font(ListFont(12)).ColorAndOpacity(ListDim)];
	};
	if (Tabs.IsEmpty()) return;
	Hint(TEXT("LB"), EKeys::Q);
	for (int32 T = 0; T < Tabs.Num(); ++T)
	{
		const bool bHas = Tabs[T].bHas, bOn = T == ShownTab;
		TabStrip->AddSlot().AutoWidth().Padding(0, 0, 4, 10)
		[
			SNew(SButton).IsFocusable(false).IsEnabled(bHas).ButtonColorAndOpacity(bOn ? FLinearColor(0.45f, 0.36f, 0.16f, 1.f) : FLinearColor(ListButton))
			.OnClicked_Lambda([this, T]() { if (const TFunction<void(int32)> Do = ChooseTab) Do(T); return FReply::Handled(); })
			[SNew(STextBlock).Text(FText::FromString(Tabs[T].Name)).Font(ListFont(14)).ColorAndOpacity(bOn ? ListHeading : bHas ? ListGold : ListDim)]
		];
	}
	Hint(TEXT("RB"), EKeys::F);
}

void SAshListWindow::NextTab(int32 Step)
{
	if (Tabs.IsEmpty() || !ChooseTab) return;
	int32 T = ShownTab;
	for (int32 I = 0; I < Tabs.Num(); ++I)
	{
		T = (T + Step + Tabs.Num()) % Tabs.Num();
		if (Tabs[T].bHas) break;
	}
	const TFunction<void(int32)> Do = ChooseTab;
	if (T != ShownTab) Do(T);
}

void SAshListWindow::Say(const FString& NewStatus)
{
	Status = NewStatus;
	if (StatusText) StatusText->SetText(FText::FromString(Status));
}
