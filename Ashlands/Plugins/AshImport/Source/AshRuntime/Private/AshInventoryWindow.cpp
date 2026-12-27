#include "AshInventoryWindow.h"
#include "AshGamepad.h"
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
const FLinearColor InvPanel(0.011f, 0.009f, 0.006f, 1.f);
const FLinearColor InvText(0.87f, 0.78f, 0.6f, 1.f);
const FLinearColor InvHeading(0.95f, 0.88f, 0.55f, 1.f);
const FLinearColor InvDim(0.55f, 0.49f, 0.38f, 1.f);
const FLinearColor InvRow(0.025f, 0.02f, 0.014f, 1.f);
const FLinearColor InvButton(0.22f, 0.17f, 0.11f, 1.f);

TSharedRef<STextBlock> InvLabel(const FString& Text, const FLinearColor& Colour, int32 Size = 14)
{
	return SNew(STextBlock).Text(FText::FromString(Text)).Font(FCoreStyle::GetDefaultFontStyle("Regular", Size)).ColorAndOpacity(Colour);
}

// Name | count | weight | value columns.
TSharedRef<SWidget> Columns(const TSharedRef<SWidget>& Name, const TSharedRef<SWidget>& Count, const TSharedRef<SWidget>& Weight, const TSharedRef<SWidget>& Value)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.f)[Name]
		+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(50.f).HAlign(HAlign_Right)[Count]]
		+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(64.f).HAlign(HAlign_Right)[Weight]]
		+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(64.f).HAlign(HAlign_Right)[Value]];
}
}  // namespace

TSharedRef<SWidget> SAshInventoryWindow::Header() const
{
	return Columns(InvLabel(TEXT("Item"), InvDim, 12), InvLabel(TEXT("Qty"), InvDim, 12), InvLabel(TEXT("Wt"), InvDim, 12), InvLabel(TEXT("Value"), InvDim, 12));
}

void SAshInventoryWindow::Construct(const FArguments& InArgs)
{
	OnTake = InArgs._OnTake;
	OnBind = InArgs._OnBind;
	OnDrop = InArgs._OnDrop;
	OnGive = InArgs._OnGive;
	OnTakeAll = InArgs._OnTakeAll;
	if (InArgs._Corpse) OnDispose = InArgs._OnDispose;
	OnClose = InArgs._OnClose;
	bContainer = !InArgs._ContainerName.IsEmpty();

	auto Pane = [this](const FString& Title, TSharedPtr<SVerticalBox>& Box) -> TSharedRef<SWidget>
	{
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)[InvLabel(Title, InvHeading, 17)]
			+ SVerticalBox::Slot().AutoHeight().Padding(6, 0, 18, 4)[Header()]
			+ SVerticalBox::Slot().FillHeight(1.f)[SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(Box, SVerticalBox)]];
	};
	TSharedRef<SHorizontalBox> Panes = SNew(SHorizontalBox);
	if (bContainer) Panes->AddSlot().FillWidth(1.f).Padding(0, 0, 16, 0)[Pane(InArgs._ContainerName, ContainerBox)];
	Panes->AddSlot().FillWidth(1.f)[Pane(TEXT("Inventory   (R or Y drops the row, 1-9 makes it a quick key)"), PlayerBox)];

	TSharedRef<SHorizontalBox> Buttons = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[SAssignNew(Footer, STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13)).ColorAndOpacity(InvText)];
	if (bContainer)
		Buttons->AddSlot().AutoWidth().Padding(0, 0, 8, 0)
		[
			SNew(SButton).ButtonColorAndOpacity(InvButton).OnClicked_Lambda([this]() { OnTakeAll.ExecuteIfBound(); return FReply::Handled(); })
			[InvLabel(AshPad::Active() ? TEXT("Take All  (X)") : TEXT("Take All  (E)"), InvText)]
		];
	if (InArgs._Corpse)
	{
		const FSimpleDelegate Dispose = InArgs._OnDispose;
		Buttons->AddSlot().AutoWidth().Padding(0, 0, 8, 0)
		[
			SNew(SButton).ButtonColorAndOpacity(InvButton).OnClicked_Lambda([Dispose]() { Dispose.ExecuteIfBound(); return FReply::Handled(); })
			[InvLabel(AshPad::Active() ? TEXT("Dispose of Body  (LB)") : TEXT("Dispose of Body"), InvText)]
		];
	}
	Buttons->AddSlot().AutoWidth()
	[
		SNew(SButton).ButtonColorAndOpacity(InvButton).OnClicked_Lambda([this]() { OnClose.ExecuteIfBound(); return FReply::Handled(); })
		[InvLabel(AshPad::Active() ? TEXT("Close  (B)") : TEXT("Close"), InvText)]
	];

	ChildSlot.HAlign(HAlign_Center).VAlign(VAlign_Center)
	[
		SNew(SBox).WidthOverride(bContainer ? 1100.f : 620.f).HeightOverride(600.f)
		[
			SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(InvPanel).Padding(FMargin(18.f, 14.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().FillHeight(1.f)[Panes]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 0)[Buttons]
			]
		]
	];
}

void SAshInventoryWindow::Fill(SVerticalBox& Box, const TArray<FRow>& Rows, const FOnRow& OnClick)
{
	const bool bPlayers = &Box == PlayerBox.Get();
	// The row with the focus keeps it when the list is rebuilt: the same item, else the same place.
	TArray<TPair<TWeakPtr<SWidget>, FString>>& Kept = bPlayers ? PlayerRows : ContainerRows;
	int32 FocusPlace = INDEX_NONE;
	FString FocusId;
	for (int32 I = 0; I < Kept.Num(); ++I)
		if (const TSharedPtr<SWidget> W = Kept[I].Key.Pin(); W && W->HasKeyboardFocus()) { FocusPlace = I; FocusId = Kept[I].Value; }
	Box.ClearChildren();
	Kept.Reset();
	if (Rows.IsEmpty()) { Box.AddSlot().AutoHeight().Padding(6, 4)[InvLabel(TEXT("Nothing"), InvDim)]; return; }
	for (const FRow& R : Rows)
	{
		const FString Id = R.Id;
		const FOnRow Click = OnClick;
		const TSharedRef<SWidget> Cells = Columns(InvLabel(R.Name, InvText),
			InvLabel(FString::FromInt(R.Count), InvText),
			InvLabel(FString::Printf(TEXT("%.1f"), R.Weight * R.Count), InvDim),
			InvLabel(FString::FromInt(R.Value * R.Count), InvDim));
		TSharedPtr<SWidget> Row;
		// A row that moves its stack is a button; the inventory alone is a plain list (no greyed-out buttons).
		if (OnClick.IsBound())
			Box.AddSlot().AutoHeight().Padding(0, 1)
			[
				SAssignNew(Row, SButton).ButtonColorAndOpacity(InvRow)
				.OnClicked_Lambda([Click, Id]() { Click.ExecuteIfBound(Id); return FReply::Handled(); })[Cells]
			];
		else
			Box.AddSlot().AutoHeight().Padding(0, 1)
			[
				SAssignNew(Row, SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(InvRow).Padding(FMargin(10.f, 3.f))[Cells]
			];
		if (Row.IsValid() && !R.Tip.IsEmpty()) Row->SetToolTipText(FText::FromString(R.Tip));
		Kept.Emplace(Row, Id);
	}
	if (FocusPlace == INDEX_NONE || Kept.IsEmpty()) return;
	int32 To = Kept.IndexOfByPredicate([&](const TPair<TWeakPtr<SWidget>, FString>& K) { return K.Value == FocusId; });
	if (To == INDEX_NONE) To = FMath::Min(FocusPlace, Kept.Num() - 1);
	if (const TSharedPtr<SWidget> W = Kept[To].Key.Pin()) FSlateApplication::Get().SetKeyboardFocus(W, EFocusCause::Navigation);
}

void SAshInventoryWindow::SetRows(const TArray<FRow>& Container, const TArray<FRow>& Player, int32 Gold, float Encumbrance, float Limit)
{
	if (ContainerBox.IsValid()) Fill(*ContainerBox, Container, OnTake);
	if (PlayerBox.IsValid()) Fill(*PlayerBox, Player, OnGive);
	if (Footer.IsValid()) Footer->SetText(FText::FromString(Limit > 0.f ? FString::Printf(TEXT("Gold %d     Weight %.1f / %.0f"), Gold, Encumbrance, Limit) : FString::Printf(TEXT("Gold %d     Weight %.1f"), Gold, Encumbrance)));
}

FReply SAshInventoryWindow::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key)
{
	if (Key.GetKey() == EKeys::R)
	{
		for (const auto& [Row, Id] : PlayerRows)
			if (const TSharedPtr<SWidget> W = Row.Pin(); W && (W->IsHovered() || W->HasKeyboardFocus())) { const FString What = Id; OnDrop.ExecuteIfBound(What, Key.IsShiftDown()); break; }
		return FReply::Handled();
	}
	if (const int32 Number = AshNumberKey(Key.GetKey()))
	{
		for (const auto& [Row, Id] : PlayerRows)
			if (const TSharedPtr<SWidget> W = Row.Pin(); W && (W->IsHovered() || W->HasKeyboardFocus())) { OnBind.ExecuteIfBound(Number, FString(Id)); break; }
		return FReply::Handled();
	}
	if (Key.GetKey() == EKeys::I || Key.GetKey() == EKeys::Escape || Key.GetKey() == EKeys::Tab) { OnClose.ExecuteIfBound(); return FReply::Handled(); }
	if (Key.GetKey() == EKeys::Gamepad_LeftShoulder && OnDispose.IsBound()) { const FSimpleDelegate Do = OnDispose; Do.Execute(); return FReply::Handled(); }
	if (Key.GetKey() == EKeys::E && bContainer) { OnTakeAll.ExecuteIfBound(); return FReply::Handled(); }
	return SCompoundWidget::OnKeyDown(Geometry, Key);
}

void SAshBookWindow::Tick(const FGeometry& Geometry, const double Now, const float Delta)
{
	SCompoundWidget::Tick(Geometry, Now, Delta);
	if (const float Stick = float(AshPad::RightStick().Y); Stick != 0.f && Page.IsValid())
		Page->SetScrollOffset(FMath::Clamp(Page->GetScrollOffset() - Stick * 600.f * Delta, 0.f, Page->GetScrollOffsetOfEnd()));
}

FString SAshBookWindow::PlainText(const FString& Markup)
{
	FString Out;
	int32 I = 0;
	bool bJustBroke = false;  // a line break written by a tag: the source's own line break after it is the same break
	while (I < Markup.Len())
	{
		if (Markup[I] == TEXT('<'))
		{
			const int32 End = Markup.Find(TEXT(">"), ESearchCase::CaseSensitive, ESearchDir::FromStart, I);
			if (End == INDEX_NONE) break;
			const FString Tag = Markup.Mid(I + 1, End - I - 1).TrimStartAndEnd().ToUpper();
			if (Tag.StartsWith(TEXT("BR"))) { Out += TEXT("\n"); bJustBroke = true; }
			else if (Tag.StartsWith(TEXT("P")) || Tag.StartsWith(TEXT("/P")) || Tag.StartsWith(TEXT("DIV"))) { Out += TEXT("\n\n"); bJustBroke = true; }
			I = End + 1;
			continue;
		}
		const TCHAR Ch = Markup[I++];
		if (Ch == TEXT('\r')) continue;
		if (Ch == TEXT('\n')) { if (!bJustBroke) Out += TEXT("\n"); bJustBroke = false; continue; }  // line breaks in the source show (O: the release papers)
		Out.AppendChar(Ch);
		bJustBroke = false;
	}
	Out.ReplaceInline(TEXT("&nbsp;"), TEXT(" "));
	while (Out.Contains(TEXT("\n\n\n"))) Out.ReplaceInline(TEXT("\n\n\n"), TEXT("\n\n"));
	return Out.TrimStartAndEnd();
}

void SAshBookWindow::Construct(const FArguments& InArgs)
{
	OnTake = InArgs._OnTake;
	OnClose = InArgs._OnClose;
	bCanTake = InArgs._CanTake;
	// Paper colours: a scroll is lighter and narrower than a book page.
	const FLinearColor Paper = InArgs._Scroll ? FLinearColor(0.62f, 0.52f, 0.36f, 1.f) : FLinearColor(0.5f, 0.41f, 0.28f, 1.f);
	const FLinearColor Ink(0.06f, 0.04f, 0.02f, 1.f);
	TSharedRef<SHorizontalBox> Buttons = SNew(SHorizontalBox) + SHorizontalBox::Slot().FillWidth(1.f)[SNullWidget::NullWidget];
	if (bCanTake)
		Buttons->AddSlot().AutoWidth().Padding(0, 0, 8, 0)
		[
			SNew(SButton).ButtonColorAndOpacity(InvButton).OnClicked_Lambda([this]() { OnTake.ExecuteIfBound(); return FReply::Handled(); })
			[SNew(SBox).MinDesiredWidth(80.f).HAlign(HAlign_Center)[InvLabel(AshPad::Active() ? TEXT("Take  (X)") : TEXT("Take"), InvText)]]
		];
	Buttons->AddSlot().AutoWidth()
	[
		SNew(SButton).ButtonColorAndOpacity(InvButton).OnClicked_Lambda([this]() { OnClose.ExecuteIfBound(); return FReply::Handled(); })
		[SNew(SBox).MinDesiredWidth(80.f).HAlign(HAlign_Center)[InvLabel(AshPad::Active() ? TEXT("Close  (B)") : TEXT("Close"), InvText)]]
	];
	ChildSlot.HAlign(HAlign_Center).VAlign(VAlign_Center)
	[
		SNew(SBox).WidthOverride(InArgs._Scroll ? 560.f : 760.f).HeightOverride(640.f)
		[
			SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(Paper).Padding(FMargin(34.f, 26.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)[InvLabel(InArgs._Title, Ink, 19)]
				+ SVerticalBox::Slot().FillHeight(1.f)
				[
					SAssignNew(Page, SScrollBox) + SScrollBox::Slot()
					[
						SNew(STextBlock).Text(FText::FromString(InArgs._Text)).AutoWrapText(true)
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 15)).ColorAndOpacity(Ink)
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 12, 0, 0)[Buttons]
			]
		]
	];
}

FReply SAshBookWindow::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key)
{
	if (Key.GetKey() == EKeys::Escape || Key.GetKey() == EKeys::Tab || Key.GetKey() == EKeys::I) { OnClose.ExecuteIfBound(); return FReply::Handled(); }
	if (Key.GetKey() == EKeys::E || Key.GetKey() == EKeys::Enter) { (bCanTake ? OnTake : OnClose).ExecuteIfBound(); return FReply::Handled(); }
	return SCompoundWidget::OnKeyDown(Geometry, Key);
}
