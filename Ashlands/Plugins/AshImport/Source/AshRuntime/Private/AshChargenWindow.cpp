#include "AshChargenWindow.h"
#include "AshGamepad.h"

#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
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

TSharedRef<SWidget> CgButtonWidget(const FString& Text, TFunction<void()> Click)
{
	return SNew(SButton).ButtonColorAndOpacity(CgButton).OnClicked_Lambda([Click]() { Click(); return FReply::Handled(); })
		[SNew(SBox).MinDesiredWidth(90.f).HAlign(HAlign_Center)[CgLabel(Text, CgText)]];
}
}  // namespace

void SAshChargenWindow::Construct(const FArguments& InArgs)
{
	Menu = InArgs._Menu;
	Choices = InArgs._Choices;
	Selected = InArgs._Selected;
	bFemale = InArgs._Female;
	Details = InArgs._Details;
	OnDone = InArgs._OnDone;
	OnEdit = InArgs._OnEdit;
	if (Selected.IsEmpty() && Choices.Num() && Menu != EAshChargenMenu::Name) Selected = Choices[0].Id;

	TSharedRef<SVerticalBox> Body = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)[CgLabel(InArgs._Title, CgHeading, 20)];
	TSharedRef<SHorizontalBox> Buttons = SNew(SHorizontalBox) + SHorizontalBox::Slot().FillWidth(1.f)[SNullWidget::NullWidget];

	if (Menu == EAshChargenMenu::Name)
	{
		Body->AddSlot().AutoHeight()
		[
			SAssignNew(NameBox, SEditableTextBox)
			.Text(FText::FromString(Selected))
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", 18))
			.OnTextCommitted_Lambda([this](const FText&, ETextCommit::Type Type) { if (Type == ETextCommit::OnEnter) Accept(); })
		];
		Body->AddSlot().FillHeight(1.f)[SNullWidget::NullWidget];
	}
	else if (Menu == EAshChargenMenu::Review)
	{
		Body->AddSlot().FillHeight(1.f)[SNew(SScrollBox) + SScrollBox::Slot()[MakeDetails(InArgs._Review)]];
		auto Edit = [this](EAshChargenMenu M) { return [this, M]() { OnEdit.ExecuteIfBound(M); }; };
		Buttons->AddSlot().AutoWidth().Padding(0, 0, 8, 0)[CgButtonWidget(TEXT("Name"), Edit(EAshChargenMenu::Name))];
		Buttons->AddSlot().AutoWidth().Padding(0, 0, 8, 0)[CgButtonWidget(TEXT("Race"), Edit(EAshChargenMenu::Race))];
		Buttons->AddSlot().AutoWidth().Padding(0, 0, 8, 0)[CgButtonWidget(TEXT("Class"), Edit(EAshChargenMenu::Class))];
		Buttons->AddSlot().AutoWidth().Padding(0, 0, 24, 0)[CgButtonWidget(TEXT("Birthsign"), Edit(EAshChargenMenu::Birthsign))];
	}
	else
	{
		Body->AddSlot().FillHeight(1.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 16, 0)
			[
				SNew(SBox).WidthOverride(260.f)[SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(ListBox, SVerticalBox)]]
			]
			+ SHorizontalBox::Slot().FillWidth(1.f)[SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(DetailBox, SVerticalBox)]]
		];
		if (Menu == EAshChargenMenu::Race)
			Buttons->AddSlot().AutoWidth().Padding(0, 0, 24, 0)
			[
				SNew(SButton).ButtonColorAndOpacity(CgButton).OnClicked_Lambda([this]() { bFemale = !bFemale; Refresh(); return FReply::Handled(); })
				[SNew(SBox).MinDesiredWidth(110.f).HAlign(HAlign_Center)[SAssignNew(SexLabel, STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 14)).ColorAndOpacity(CgText)]]
			];
	}
	if (AshPad::Active() && Menu != EAshChargenMenu::Name)
		Buttons->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)[CgLabel(Menu == EAshChargenMenu::Review ? TEXT("") : TEXT("or A again"), CgDim, 13)];
	Buttons->AddSlot().AutoWidth()[CgButtonWidget(AshPad::Active() ? TEXT("OK  (X)") : TEXT("OK"), [this]() { Accept(); })];
	Body->AddSlot().AutoHeight().Padding(0, 12, 0, 0)[Buttons];

	const bool bSmall = Menu == EAshChargenMenu::Name;
	ChildSlot.HAlign(HAlign_Center).VAlign(VAlign_Center)
	[
		SNew(SBox).WidthOverride(bSmall ? 520.f : 980.f).HeightOverride(bSmall ? 190.f : 620.f)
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

void SAshChargenWindow::Refresh()
{
	if (SexLabel.IsValid()) SexLabel->SetText(FText::FromString(bFemale ? TEXT("Female") : TEXT("Male")));
	if (ListBox.IsValid())
	{
		ListBox->ClearChildren();
		for (int32 I = 0; I < Choices.Num(); ++I)
		{
			const bool bSel = Choices[I].Id == Selected;
			ListBox->AddSlot().AutoHeight().Padding(0, 1)
			[
				SNew(SButton).ButtonColorAndOpacity(bSel ? CgRowSelected : CgRow)
				.OnClicked_Lambda([this, I]() { Select(I); return FReply::Handled(); })
				[CgLabel(Choices[I].Name, bSel ? CgHeading : CgText)]
			];
		}
	}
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
	// On the controller, A on the row already chosen goes on.
	if (AshPad::Active() && Choices[Index].Id == Selected) { Accept(); return; }
	Selected = Choices[Index].Id;
	Refresh();
}

void SAshChargenWindow::Accept()
{
	if (Menu == EAshChargenMenu::Name)
	{
		FString Name = NameBox.IsValid() ? NameBox->GetText().ToString().TrimStartAndEnd() : Selected;
		if (Name.IsEmpty()) return;
		OnDone.ExecuteIfBound(Name, bFemale);
		return;
	}
	OnDone.ExecuteIfBound(Selected, bFemale);
}

TSharedPtr<SWidget> SAshChargenWindow::FocusTarget() const
{
	return NameBox.IsValid() ? StaticCastSharedPtr<SWidget>(NameBox) : nullptr;
}

FReply SAshChargenWindow::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key)
{
	// Enter, or X on the controller (which arrives as E).
	if (Key.GetKey() == EKeys::Enter || (Key.GetKey() == EKeys::E && Menu != EAshChargenMenu::Name)) { Accept(); return FReply::Handled(); }
	if (Menu != EAshChargenMenu::Name && Choices.Num() && (Key.GetKey() == EKeys::Down || Key.GetKey() == EKeys::Up))
	{
		const int32 Cur = Choices.IndexOfByPredicate([this](const FChoice& C) { return C.Id == Selected; });
		Select(FMath::Clamp(Cur + (Key.GetKey() == EKeys::Down ? 1 : -1), 0, Choices.Num() - 1));
		return FReply::Handled();
	}
	return SCompoundWidget::OnKeyDown(Geometry, Key);
}
