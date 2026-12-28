#include "AshInventoryWindow.h"
#include "AshGamepad.h"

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
const FLinearColor InvText(0.87f, 0.78f, 0.6f, 1.f);
const FLinearColor InvButton(0.22f, 0.17f, 0.11f, 1.f);

TSharedRef<STextBlock> InvLabel(const FString& Text, const FLinearColor& Colour, int32 Size = 14)
{
	return SNew(STextBlock).Text(FText::FromString(Text)).Font(FCoreStyle::GetDefaultFontStyle("Regular", Size)).ColorAndOpacity(Colour);
}

}  // namespace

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

void SAshBookWindow::Tick(const FGeometry& Geometry, const double Now, const float Delta)
{
	SCompoundWidget::Tick(Geometry, Now, Delta);
	if (const float Stick = float(AshPad::RightStick().Y); Stick != 0.f && Page.IsValid())
		Page->SetScrollOffset(FMath::Clamp(Page->GetScrollOffset() - Stick * 600.f * Delta, 0.f, Page->GetScrollOffsetOfEnd()));
}
