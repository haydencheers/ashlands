#include "AshPages.h"
#include "AshColours.h"
#include "AshGamepad.h"
#include "AshOptions.h"
#include "AshQuickKeys.h"

#include "Framework/Application/SlateApplication.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
// The inventory's colours (AshBag.cpp).
FLinearColor PageColour(const TCHAR* Hex) { return FLinearColor::FromSRGBColor(FColor::FromHex(Hex)); }
const FLinearColor PageBack = PageColour(TEXT("1b1814")), PageCard = PageColour(TEXT("241f18")), PageMarked = PageColour(TEXT("3d3220")), PageLine = PageColour(TEXT("3b3225"));
const FLinearColor PageInk = PageColour(TEXT("e9dfc9")), PageDim = PageColour(TEXT("a99b7e")), PageGold = PageColour(TEXT("f0c46c")), PageBar = PageColour(TEXT("c99a45")), PagePress = PageColour(TEXT("5a4522"));

const FSlateBrush* PageWhite() { return FCoreStyle::Get().GetBrush("WhiteBrush"); }
FLinearColor PageTone(int32 Tone) { return Tone == 1 ? AshColours::Good : Tone == -1 ? AshColours::Bad : Tone == 2 ? PageGold : PageInk; }

TSharedRef<STextBlock> PageText(const FString& Text, const FLinearColor& Colour, int32 Size = 14, bool bBold = false, bool bWrap = false)
{
	return SNew(STextBlock).Text(FText::FromString(Text)).Font(FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size)).ColorAndOpacity(Colour).AutoWrapText(bWrap);
}

// For the mouse; the pad has a button of its own for each.
TSharedRef<SWidget> PageClick(const TSharedRef<SWidget>& Inside, TFunction<void()> Do, const FLinearColor& Back, const FMargin& Pad)
{
	return SNew(SBorder).BorderImage(PageWhite()).BorderBackgroundColor(Back).Padding(Pad).Cursor(EMouseCursor::Hand)
		.OnMouseButtonDown_Lambda([Do](const FGeometry&, const FPointerEvent& E)
		{
			if (E.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
			const TFunction<void()> Now = Do;  // it may take this widget away
			Now();
			return FReply::Handled();
		})[Inside];
}

TSharedRef<SWidget> PageBarOf(float Share, const FLinearColor& Colour)
{
	// Two boxes side by side: the engine's own bar brings its blue along.
	Share = FMath::Clamp(Share, 0.f, 1.f);
	return SNew(SBox).HeightOverride(5.f)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(FMath::Max(Share, 0.0001f))[SNew(SBorder).BorderImage(PageWhite()).BorderBackgroundColor(Colour)]
		+ SHorizontalBox::Slot().FillWidth(FMath::Max(1.f - Share, 0.0001f))[SNew(SBorder).BorderImage(PageWhite()).BorderBackgroundColor(PageLine)]
	];
}

// A line to read: a name, a number at the right, and perhaps a bar under them.
TSharedRef<SWidget> PageLineOf(const FAshPageRow& R)
{
	if (R.bHead) return SNew(SBox).Padding(FMargin(0, 12, 0, 3))[PageText(R.Name, PageGold, 14, true, true)];
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f)[PageText(R.Name, R.Right.IsEmpty() ? PageInk : PageDim, 14, false, true)]
			+ SHorizontalBox::Slot().AutoWidth().Padding(10, 0, 0, 0)[PageText(R.Right, PageTone(R.Tone))]
		];
	if (R.Bar >= 0.f) Box->AddSlot().AutoHeight().Padding(0, 0, 0, 5)[PageBarOf(R.Bar, R.BarColour.A > 0.f ? R.BarColour : R.Tone == -1 ? AshColours::Bad : PageBar)];
	return Box;
}

}  // namespace

void SAshPagesWindow::Construct(const FArguments& A)
{
	TabNames = A._Tabs;
	Keys = A._Keys;
	CloseKey = A._CloseKey;
	Top = A._Top;
	RowsOf = A._Rows;
	SideOf = A._Side;
	CardOf = A._Card;
	Act = A._Act;
	Bind = A._Bind;
	OnClose = A._OnClose;
	OnTurn = A._OnTurn;
	const bool bPad = AshPad::Active();

	auto Frame = [](const TSharedRef<SWidget>& W) { return SNew(SBorder).BorderImage(PageWhite()).BorderBackgroundColor(PageCard).Padding(FMargin(16.f, 12.f))[W]; };
	const TSharedRef<SVerticalBox> SideOf_ = SNew(SVerticalBox);
	if (A._Figure) SideOf_->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0, 0, 0, 10)[SAssignNew(FigureBox, SBox).WidthOverride(190.f).HeightOverride(320.f)[SNew(SImage).Image(A._Figure.Get())]];
	SideOf_->AddSlot().FillHeight(1.f)[SAssignNew(SideBox, SScrollBox).ScrollBarThickness(FVector2D(7.f, 7.f)).AllowOverscroll(EAllowOverscroll::No).ConsumeMouseWheel(EConsumeMouseWheel::Always)];
	const TSharedRef<SWidget> Side = SNew(SBox).WidthOverride(330.f)[Frame(SideOf_)];
	const TSharedRef<SWidget> Middle = SNew(SBox).WidthOverride(500.f)[SAssignNew(List, SScrollBox).ScrollBarThickness(FVector2D(7.f, 7.f)).AllowOverscroll(EAllowOverscroll::No).ConsumeMouseWheel(EConsumeMouseWheel::Always)];
	const TSharedRef<SWidget> Card = SNew(SBox).WidthOverride(380.f)[Frame(
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().FillHeight(1.f)[SAssignNew(DetailBox, SScrollBox).ScrollBarThickness(FVector2D(7.f, 7.f)).AllowOverscroll(EAllowOverscroll::No).ConsumeMouseWheel(EConsumeMouseWheel::Always)]
		+ SVerticalBox::Slot().AutoHeight()[SAssignNew(ActionBox, SBox)])];
	TSharedRef<SHorizontalBox> Body = SNew(SHorizontalBox);
	if (A._bSideFirst) Body->AddSlot().AutoWidth().Padding(0, 0, 16, 0)[Side];
	Body->AddSlot().AutoWidth()[Middle];
	Body->AddSlot().AutoWidth().Padding(16, 0, 0, 0)[Card];
	if (!A._bSideFirst) Body->AddSlot().AutoWidth().Padding(12, 0, 0, 0)[Side];

	TSharedRef<SHorizontalBox> Bottom = SNew(SHorizontalBox) + SHorizontalBox::Slot().FillWidth(1.f)[SNullWidget::NullWidget];
	auto Press = [&](const FString& Text, TFunction<void()> Do) { Bottom->AddSlot().AutoWidth().Padding(8, 0, 0, 0)[PageClick(PageText(Text, PageInk), MoveTemp(Do), PagePress, FMargin(14.f, 7.f))]; };
	for (const FAshPageKey& K : Keys)
		Press(FString::Printf(TEXT("%s  (%s)"), *K.Text, bPad ? *AshPad::Button(K.Pad) : *AshOptions::WindowKeyName(K.Key)), [this, Do = K.Do]() { if (!MarkedId.IsEmpty()) Do(FString(MarkedId)); });
	Press(AshPad::Say(bPad ? TEXT("Close  (B)") : TEXT("Close")), [this]() { const FSimpleDelegate Do = OnClose; Do.ExecuteIfBound(); });

	ChildSlot.HAlign(HAlign_Center).VAlign(VAlign_Center)
	[
		SNew(SBox).HeightOverride(800.f)
		[
			SNew(SBorder).BorderImage(PageWhite()).BorderBackgroundColor(PageLine).Padding(1.f)
			[
				SNew(SBorder).BorderImage(PageWhite()).BorderBackgroundColor(PageBack).Padding(FMargin(22.f, 18.f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f)[PageText(A._Title, PageGold, 19, true)]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 14)).ColorAndOpacity(PageDim).Text_Lambda([this]() { return FText::FromString(Top ? Top() : FString()); })]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)[PageText(bPad ? AshPad::Button(TEXT("LB")) : AshOptions::WindowKeyName(EKeys::Q), PageDim, 12)]
						+ SHorizontalBox::Slot().AutoWidth()[SAssignNew(TabBox, SHorizontalBox)]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0, 0, 0)[PageText(bPad ? AshPad::Button(TEXT("RB")) : AshOptions::WindowKeyName(EKeys::F), PageDim, 12)]
					]
					+ SVerticalBox::Slot().FillHeight(1.f)[Body]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 12, 0, 0)[Bottom]
				]
			]
		]
	];
	Build(false);
}

TArray<FString> SAshPagesWindow::Ids() const
{
	TArray<FString> Out;
	for (const auto& [W, Id] : Rows) Out.Add(Id);
	return Out;
}

bool SAshPagesWindow::MarkedInView() const
{
	for (const auto& [Row, Id] : Rows)
		if (const TSharedPtr<SWidget> W = Id == MarkedId ? Row.Pin() : nullptr)
		{
			const FGeometry& B = List->GetCachedGeometry(), & G = W->GetCachedGeometry();
			const double Mid = G.GetAbsolutePosition().Y + G.GetAbsoluteSize().Y * 0.5;
			return Mid >= B.GetAbsolutePosition().Y && Mid <= B.GetAbsolutePosition().Y + B.GetAbsoluteSize().Y;
		}
	return false;
}

void SAshPagesWindow::Refresh() { Build(true); }

void SAshPagesWindow::SetTab(int32 To)
{
	if (TabNames.IsEmpty()) return;
	Shown = (To + TabNames.Num()) % TabNames.Num();
	Build(false);
}

void SAshPagesWindow::Build(bool bKeepPlace)
{
	const bool bFocus = Rows.IsEmpty() || HasAnyUserFocusOrFocusedDescendants() || HasKeyboardFocus();
	const float Was = List->GetScrollOffset();
	const int32 Place = Rows.IndexOfByPredicate([this](const auto& R) { return R.Value == MarkedId; });
	TabBox->ClearChildren();
	for (int32 I = 0; I < TabNames.Num(); ++I)
		TabBox->AddSlot().AutoWidth()[PageClick(PageText(TabNames[I], I == Shown ? PageGold : PageInk, 14, I == Shown), [this, I]() { SetTab(I); }, I == Shown ? PageMarked : PageBack, FMargin(12.f, 6.f))];

	List->ClearChildren();
	Rows.Reset();
	const TArray<FAshPageRow> All = RowsOf ? RowsOf(Shown) : TArray<FAshPageRow>();
	if (All.IsEmpty()) List->AddSlot().Padding(10, 8)[PageText(TEXT("Nothing"), PageDim)];
	for (const FAshPageRow& R : All)
	{
		if (R.bHead) { List->AddSlot().Padding(8, 10, 12, 3)[PageText(R.Name, PageGold, 14, true)]; continue; }
		const FString Id = R.Id;
		auto IsMarked = [this, Id]() { return MarkedId == Id; };
		TSharedRef<SVerticalBox> Inside = SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f)
				[SNew(STextBlock).Text(FText::FromString(R.Name)).Font(FCoreStyle::GetDefaultFontStyle("Regular", 14)).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
					.ColorAndOpacity_Lambda([IsMarked]() { return FSlateColor(IsMarked() ? PageGold : PageInk); })]
				+ SHorizontalBox::Slot().AutoWidth().Padding(10, 0, 0, 0)[PageText(R.Right, R.Tone ? PageTone(R.Tone) : PageDim)]
			];
		if (R.Bar >= 0.f) Inside->AddSlot().AutoHeight().Padding(0, 3, 0, 2)[PageBarOf(R.Bar, PageBar)];
		TSharedPtr<SButton> Button;
		List->AddSlot().Padding(0, 0, 12, 1)
		[
			SAssignNew(Button, SButton).ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("NoBorder")).ContentPadding(0.f)
			.OnClicked_Lambda([this, Id]() { if (const TFunction<void(const FString&)> Do = Act) Do(Id); return FReply::Handled(); })
			[
				SNew(SBorder).BorderImage(PageWhite()).BorderBackgroundColor(R.bLit ? PageGold : PageBack).Padding(FMargin(3.f, 0.f, 0.f, 0.f))
				[
					SNew(SBorder).BorderImage(PageWhite()).Padding(FMargin(8.f, 5.f))
					.BorderBackgroundColor_Lambda([IsMarked]() { return FSlateColor(IsMarked() ? PageMarked : PageBack); })[Inside]
				]
			]
		];
		Rows.Emplace(Button, Id);
	}
	// The marked row stays marked: the same, else what is now in its place.
	int32 To = bKeepPlace ? Rows.IndexOfByPredicate([this](const auto& R) { return R.Value == MarkedId; }) : 0;
	if (To == INDEX_NONE) To = FMath::Max(0, Place);
	To = FMath::Min(To, Rows.Num() - 1);
	MarkedId = Rows.IsValidIndex(To) ? Rows[To].Value : FString();
	List->SetScrollOffset(bKeepPlace ? Was : 0.f);
	if (bFocus)
	{
		const TSharedPtr<SWidget> W = Rows.IsValidIndex(To) ? Rows[To].Key.Pin() : nullptr;
		LastFocus = W;
		FSlateApplication::Get().SetKeyboardFocus(W ? W : TSharedPtr<SWidget>(AsShared()), EFocusCause::Navigation);
	}
	const float SideWas = SideBox->GetScrollOffset();
	SideBox->ClearChildren();
	Read = SideOf ? SideOf() : TArray<FAshPageRow>();
	for (const FAshPageRow& R : Read) SideBox->AddSlot().Padding(0, 0, 10, 0)[PageLineOf(R)];
	SideBox->SetScrollOffset(SideWas);
	ShowCard();
}

void SAshPagesWindow::ShowCard()
{
	Detail = CardOf && !MarkedId.IsEmpty() ? CardOf(MarkedId) : FAshPageCard();
	DetailBox->ClearChildren();
	DetailBox->SetScrollOffset(0.f);
	if (!Detail.Title.IsEmpty()) DetailBox->AddSlot().Padding(0, 0, 10, 0)[PageText(Detail.Title, PageInk, 17, true, true)];
	if (!Detail.Kind.IsEmpty()) DetailBox->AddSlot().Padding(0, 2, 10, 0)[PageText(Detail.Kind, PageDim, 13, false, true)];
	if (!Detail.State.IsEmpty()) DetailBox->AddSlot().Padding(0, 2, 10, 0)[PageText(Detail.State, PageGold, 13, false, true)];
	DetailBox->AddSlot()[SNew(SBox).HeightOverride(8.f)];
	for (const FAshPageRow& R : Detail.Lines) DetailBox->AddSlot().Padding(0, 0, 10, 0)[PageLineOf(R)];
	for (const FString& N : Detail.Notes)
	{
		FString Text = N;
		const bool bHead = Text.RemoveFromStart(TEXT("# "));  // as the older lists of lines mark them
		if (bHead && Text == Detail.Title) continue;
		DetailBox->AddSlot().Padding(0, bHead ? 10 : 6, 10, 0)[PageText(Text, bHead ? PageGold : PageInk, 13, bHead, true)];
	}
	if (Detail.Action.IsEmpty()) { ActionBox->SetContent(SNullWidget::NullWidget); return; }
	ActionBox->SetContent(SNew(SBox).Padding(FMargin(0, 10, 0, 0))[PageClick(SNew(SBox).HAlign(HAlign_Center)[PageText(AshPad::Active() ? Detail.Action + FString::Printf(TEXT("  (%s)"), *AshPad::Button(TEXT("A"))) : Detail.Action, PageInk)],
		[this]() { if (const TFunction<void(const FString&)> Do = Act) Do(FString(MarkedId)); }, PagePress, FMargin(10.f, 8.f))]);
}

FReply SAshPagesWindow::OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Mouse)
{
	if (!OnTurn || !FigureBox || !Mouse.IsMouseButtonDown(EKeys::LeftMouseButton) || !FigureBox->GetCachedGeometry().IsUnderLocation(Mouse.GetScreenSpacePosition())) return FReply::Unhandled();
	OnTurn(-float(Mouse.GetCursorDelta().X) * 0.6f);
	return FReply::Handled();
}

void SAshPagesWindow::Mark(const FString& Id)
{
	if (Id == MarkedId) return;
	MarkedId = Id;
	ShowCard();
}

void SAshPagesWindow::Step(int32 By)
{
	if (Rows.IsEmpty()) return;
	const int32 At = Rows.IndexOfByPredicate([this](const auto& R) { return R.Value == MarkedId; });
	const int32 To = FMath::Clamp(At + By, 0, Rows.Num() - 1);
	const TSharedPtr<SWidget> W = Rows[To].Key.Pin();
	if (!W) return;
	LastFocus = W;
	FSlateApplication::Get().SetKeyboardFocus(W, EFocusCause::Navigation);
	// The first row brings the heading above it.
	if (To == 0) List->SetScrollOffset(0.f);
	else List->ScrollDescendantIntoView(W, false);
	Mark(FString(Rows[To].Value));
}

void SAshPagesWindow::Tick(const FGeometry& Geometry, const double Now, const float DeltaTime)
{
	SCompoundWidget::Tick(Geometry, Now, DeltaTime);
	if (OnTurn && AshPad::Active()) OnTurn(-float(AshPad::RightStick().X) * 160.f * DeltaTime);
	const TSharedPtr<SWidget> Focus = FSlateApplication::Get().GetUserFocusedWidget(0);
	FString Id = MarkedId;
	for (const auto& [Row, RowId] : Rows)
	{
		const TSharedPtr<SWidget> W = Row.Pin();
		if (!W) continue;
		if (W == Focus && Focus != LastFocus.Pin()) { Id = RowId; LastFocus = W; }
		if (!AshPad::Active() && W->IsHovered() && W != LastHover.Pin()) { Id = RowId; LastHover = W; }
	}
	Mark(Id);
}

// Before the list itself hears of it: a scroll box takes the arrows for its own.
FReply SAshPagesWindow::OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Key)
{
	const FKey K = Key.GetKey();
	int32 By = 0;
	if (K == EKeys::Gamepad_DPad_Down || K == EKeys::Gamepad_LeftStick_Down || K == EKeys::Down) By = 1;
	else if (K == EKeys::Gamepad_DPad_Up || K == EKeys::Gamepad_LeftStick_Up || K == EKeys::Up) By = -1;
	else if (K == EKeys::PageDown) By = 12;
	else if (K == EKeys::PageUp) By = -12;
	else if (K == EKeys::End) By = Rows.Num();
	else if (K == EKeys::Home) By = -Rows.Num();
	else if (K == EKeys::Gamepad_DPad_Right || K == EKeys::Gamepad_LeftStick_Right || K == EKeys::Right) { SetTab(Shown + 1); return FReply::Handled(); }
	else if (K == EKeys::Gamepad_DPad_Left || K == EKeys::Gamepad_LeftStick_Left || K == EKeys::Left) { SetTab(Shown - 1); return FReply::Handled(); }
	if (!By) return SCompoundWidget::OnPreviewKeyDown(Geometry, Key);
	Step(By);
	return FReply::Handled();
}

FReply SAshPagesWindow::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key)
{
	const FKey K = Key.GetKey();
	if (K == CloseKey || K == EKeys::Escape || K == EKeys::Gamepad_FaceButton_Right) { const FSimpleDelegate Do = OnClose; Do.ExecuteIfBound(); return FReply::Handled(); }
	if (K == EKeys::Gamepad_LeftShoulder || K == EKeys::Q) { SetTab(Shown - 1); return FReply::Handled(); }
	if (K == EKeys::Gamepad_RightShoulder || K == EKeys::F) { SetTab(Shown + 1); return FReply::Handled(); }
	for (const FAshPageKey& P : Keys)
		if (K == P.Key || K == P.PadKey)
		{
			const TFunction<void(const FString&)> Do = P.Do;
			if (!MarkedId.IsEmpty()) Do(FString(MarkedId));
			return FReply::Handled();
		}
	if (const int32 Number = AshNumberKey(K); Number && Bind)
	{
		if (!MarkedId.IsEmpty()) Bind(Number, FString(MarkedId));
		return FReply::Handled();
	}
	return SCompoundWidget::OnKeyDown(Geometry, Key);
}
