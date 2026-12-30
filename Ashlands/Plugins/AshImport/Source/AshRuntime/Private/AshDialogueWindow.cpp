#include "AshDialogueWindow.h"
#include "AshGamepad.h"
#include "AshOptions.h"

#include "Framework/Text/SlateHyperlinkRun.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateTypes.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "HAL/PlatformTime.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/SRichTextBlock.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
const FLinearColor DlgPanel(0.03f, 0.024f, 0.017f, 0.97f);
const FLinearColor DlgGold(0.87f, 0.78f, 0.6f, 1.f);
const FLinearColor DlgHeading(0.95f, 0.88f, 0.55f, 1.f);
const FLinearColor LinkBlue(0.55f, 0.68f, 0.95f, 1.f);
const FLinearColor NoteGreen(0.6f, 0.85f, 0.6f, 1.f);
const FLinearColor DlgWorse(0.9f, 0.4f, 0.3f, 1.f);
const FLinearColor ButtonColour(0.22f, 0.17f, 0.11f, 1.f);

TSharedRef<FSlateStyleSet> MakeStyle()
{
	TSharedRef<FSlateStyleSet> S = MakeShared<FSlateStyleSet>(TEXT("AshDialogue"));
	FTextBlockStyle Text = FTextBlockStyle()
		.SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 15))
		.SetColorAndOpacity(DlgGold);
	S->Set("AshText", Text);
	FTextBlockStyle LinkText = Text;
	LinkText.SetColorAndOpacity(LinkBlue);
	FButtonStyle LinkButton = FButtonStyle()
		.SetNormal(FSlateNoResource())
		.SetHovered(FSlateNoResource())
		.SetPressed(FSlateNoResource());
	S->Set("AshLink", FHyperlinkStyle().SetUnderlineStyle(LinkButton).SetTextStyle(LinkText).SetPadding(FMargin(0)));
	return S;
}

TSharedRef<STextBlock> DlgLabel(const FString& Text, const FLinearColor& Colour, int32 Size = 15)
{
	return SNew(STextBlock)
		.Text(FText::FromString(Text))
		.Font(FCoreStyle::GetDefaultFontStyle("Regular", Size))
		.ColorAndOpacity(Colour)
		.AutoWrapText(true);
}
}  // namespace

const ISlateStyle& SAshDialogueWindow::Style()
{
	static const TSharedRef<FSlateStyleSet> S = MakeStyle();
	return *S;
}

FString SAshDialogueWindow::EscapeMarkup(const FString& S)
{
	// Rich text markup: escape the characters the parser treats specially.
	return S.Replace(TEXT("&"), TEXT("&amp;")).Replace(TEXT("<"), TEXT("&lt;")).Replace(TEXT(">"), TEXT("&gt;")).Replace(TEXT("\""), TEXT("&quot;"));
}

void SAshDialogueWindow::Tick(const FGeometry& Geometry, const double Now, const float Delta)
{
	SCompoundWidget::Tick(Geometry, Now, Delta);
	if (!Lines.IsValid()) return;
	if (ToEnd > 0) { --ToEnd; Lines->ScrollToEnd(); }
	// The right stick reads back and forth.
	if (const float Stick = float(AshPad::RightStick().Y); Stick != 0.f)
	{
		ToEnd = 0;
		Lines->SetScrollOffset(FMath::Clamp(Lines->GetScrollOffset() - Stick * 600.f * Delta, 0.f, Lines->GetScrollOffsetOfEnd()));
	}
}

void SAshDialogueWindow::Construct(const FArguments& InArgs)
{
	OnTopic = InArgs._OnTopic;
	OnChoice = InArgs._OnChoice;
	OnGoodbye = InArgs._OnGoodbye;
	OnService = InArgs._OnService;
	Opinion = InArgs._Opinion;
	NoteOpinion();
	ChildSlot
	.HAlign(HAlign_Center)
	.VAlign(VAlign_Center)
	[
		SNew(SBox).WidthOverride(980.f).HeightOverride(560.f)
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(DlgPanel)
			.Padding(FMargin(18.f, 14.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.f)[DlgLabel(InArgs._SpeakerName, DlgHeading, 19)]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						SNew(SVerticalBox).Visibility(Opinion ? EVisibility::HitTestInvisible : EVisibility::Collapsed)
						+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)
						[
							SNew(STextBlock)
							.Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
							.Text_Lambda([this]() { return FText::FromString(OpinionText()); })
							.ColorAndOpacity_Lambda([this]() { return FSlateColor(OpinionChange > 0 ? NoteGreen : OpinionChange < 0 ? DlgWorse : DlgGold); })
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
						[
							SNew(SBox).WidthOverride(200.f).HeightOverride(8.f)
							[
								SNew(SProgressBar)
								.Percent_Lambda([this]() { return TOptional<float>(FMath::Clamp(OpinionNow / 100.f, 0.f, 1.f)); })
								.FillColorAndOpacity_Lambda([this]() { return FSlateColor(OpinionChange > 0 ? NoteGreen : OpinionChange < 0 ? DlgWorse : DlgGold); })
							]
						]
					]
				]
				+ SVerticalBox::Slot().FillHeight(1.f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(0.7f).Padding(0, 0, 14, 0)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().FillHeight(1.f)[SAssignNew(Lines, SScrollBox)]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)[SAssignNew(ChoiceBox, SVerticalBox)]
					]
					+ SHorizontalBox::Slot().FillWidth(0.3f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().FillHeight(1.f)
						[
							SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(TopicBox, SVerticalBox)]
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)[SAssignNew(ServiceBox, SVerticalBox)]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
						[
							SNew(SButton)
							.HAlign(HAlign_Center)
							.ButtonColorAndOpacity(ButtonColour)
							.OnClicked_Lambda([this]() { OnGoodbye.ExecuteIfBound(); return FReply::Handled(); })
							[DlgLabel(AshPad::Active() ? TEXT("Goodbye  (B)") : TEXT("Goodbye"), DlgGold)]
						]
					]
				]
			]
		]
	];
}

void SAshDialogueWindow::NoteOpinion()
{
	if (!Opinion) return;
	const int32 Now = Opinion();
	const double Time = FPlatformTime::Seconds();
	if (Time >= OpinionUntil) OpinionChange = 0;
	if (OpinionNow >= 0 && Now != OpinionNow) { OpinionChange += Now - OpinionNow; OpinionUntil = Time + 5.0; }
	OpinionNow = Now;
}

FString SAshDialogueWindow::OpinionText()
{
	NoteOpinion();
	if (OpinionNow < 0) return FString();
	return FString::Printf(TEXT("Disposition %d"), OpinionNow) + (OpinionChange ? FString::Printf(TEXT(" (%+d)"), OpinionChange) : FString());
}

FString SAshDialogueWindow::Markup(const FString& Text, const TArray<FLink>& Links, const TCHAR* LinkStyle)
{
	FString Out;
	int32 At = 0;
	for (const SAshDialogueWindow::FLink& L : Links)
	{
		if (L.Begin < At || L.End <= L.Begin || L.End > Text.Len()) continue;
		Out += SAshDialogueWindow::EscapeMarkup(Text.Mid(At, L.Begin - At));
		Out += FString::Printf(TEXT("<a id=\"topic\" href=\"%s\" style=\"%s\">%s</>"), *SAshDialogueWindow::EscapeMarkup(L.Topic), LinkStyle, *SAshDialogueWindow::EscapeMarkup(Text.Mid(L.Begin, L.End - L.Begin)));
		At = L.End;
	}
	Out += SAshDialogueWindow::EscapeMarkup(Text.Mid(At));
	return Out;
}

void SAshDialogueWindow::Relink(const FString& Text, const TArray<FLink>& Links)
{
	if (LastLine && LastText == Text) LastLine->SetText(FText::FromString(Markup(Text, Links)));
}

void SAshDialogueWindow::AddLine(const FString& HeadingText, const FString& Text, const TArray<FLink>& Links)
{
	LastText = Text;
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	if (!HeadingText.IsEmpty()) Box->AddSlot().AutoHeight().Padding(0, 6, 0, 2)[DlgLabel(HeadingText, DlgHeading, 16)];
	Box->AddSlot().AutoHeight().Padding(0, 0, 0, 6)
	[
		SAssignNew(LastLine, SRichTextBlock)
		.Text(FText::FromString(Markup(Text, Links)))
		.TextStyle(Style(), "AshText")
		.DecoratorStyleSet(&Style())
		.AutoWrapText(true)
		+ SRichTextBlock::HyperlinkDecorator(TEXT("topic"), FSlateHyperlinkRun::FOnClick::CreateLambda([this](const FSlateHyperlinkRun::FMetadata& M)
		{
			if (const FString* T = M.Find(TEXT("href"))) OnTopic.ExecuteIfBound(*T);
		}))
	];
	Lines->AddSlot()[Box];
	Lines->ScrollToEnd();
	ToEnd = 3;
}

void SAshDialogueWindow::AddNote(const FString& Text)
{
	Lines->AddSlot().Padding(0, 2, 0, 6)[DlgLabel(Text, NoteGreen)];
	Lines->ScrollToEnd();
	ToEnd = 3;
}

void SAshDialogueWindow::SetTopics(const TArray<FString>& Topics)
{
	CurrentTopics = Topics;
	TopicBox->ClearChildren();
	if (bGoodbyeOnly) return;
	for (const FString& T : Topics)
		TopicBox->AddSlot().AutoHeight().Padding(0, 1)
		[
			SNew(SButton)
			.ButtonColorAndOpacity(FLinearColor::Transparent)
			.OnClicked_Lambda([this, T]() { OnTopic.ExecuteIfBound(T); return FReply::Handled(); })
			[DlgLabel(T, DlgGold, 14)]
		];
}

void SAshDialogueWindow::SetChoices(const TArray<TPair<FString, int32>>& Choices)
{
	ChoiceBox->ClearChildren();
	for (const TPair<FString, int32>& C : Choices)
	{
		const int32 N = C.Value;
		ChoiceBox->AddSlot().AutoHeight().Padding(0, 2)
		[
			SNew(SButton)
			.ButtonColorAndOpacity(ButtonColour)
			.OnClicked_Lambda([this, N]() { OnChoice.ExecuteIfBound(N); return FReply::Handled(); })
			[DlgLabel(C.Key, LinkBlue)]
		];
	}
	// While choices are open, the topics are not offered (the original requires an answer).
	if (Choices.Num()) TopicBox->ClearChildren();
	else SetTopics(CurrentTopics);
}

void SAshDialogueWindow::SetGoodbyeOnly(bool bOnly)
{
	bGoodbyeOnly = bOnly;
	SetTopics(CurrentTopics);
	if (bOnly) SetServices({});
}

void SAshDialogueWindow::SetServices(const TArray<FString>& Services)
{
	ServiceBox->ClearChildren();
	bBarters = Services.Contains(TEXT("Barter"));
	for (const FString& Name : Services)
		ServiceBox->AddSlot().AutoHeight().Padding(0, 1)
		[
			SNew(SButton)
			.HAlign(HAlign_Center)
			.ButtonColorAndOpacity(ButtonColour)
			.OnClicked_Lambda([this, Name]() { OnService.ExecuteIfBound(Name); return FReply::Handled(); })
			[
				SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 14)).ColorAndOpacity(DlgHeading)
				.Text_Lambda([Name]() { return FText::FromString(Name != TEXT("Barter") ? Name : Name + TEXT("  (") + (AshPad::Active() ? AshPad::Button(TEXT("X")) : AshOptions::WindowKeyName(EKeys::E)) + TEXT(")")); })
			]
		];
}

FReply SAshDialogueWindow::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key)
{
	// Not by the key still held from the greeting.
	if (Key.GetKey() == EKeys::E && bBarters)
	{
		if (!Key.IsRepeat()) OnService.ExecuteIfBound(TEXT("Barter"));
		return FReply::Handled();
	}
	return SCompoundWidget::OnKeyDown(Geometry, Key);
}

// Ash.DialogueWindowTest: opens the window with made-up lines (layout check).
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "HAL/IConsoleManager.h"
static FAutoConsoleCommand GAshDialogueWindowTest(TEXT("Ash.DialogueWindowTest"), TEXT("Opens the conversation window with test lines"),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		if (!GEngine || !GEngine->GameViewport) return;
		TSharedRef<SAshDialogueWindow> W = SNew(SAshDialogueWindow).SpeakerName(TEXT("Test Speaker"));
		const FString T = TEXT("Welcome to the village. Ask about the lighthouse or the census office if you need help.");
		W->AddLine(TEXT(""), T, {{T.Find(TEXT("lighthouse")), T.Find(TEXT("lighthouse")) + 10, TEXT("lighthouse")},
			{T.Find(TEXT("census office")), T.Find(TEXT("census office")) + 13, TEXT("census office")}});
		W->AddLine(TEXT("lighthouse"), TEXT("It guides ships past the rocks."), {});
		W->AddNote(TEXT("Your journal has been updated."));
		W->SetTopics({TEXT("census office"), TEXT("latest rumors"), TEXT("lighthouse"), TEXT("little advice"), TEXT("little secret")});
		W->SetChoices({{TEXT("Yes, I will help."), 1}, {TEXT("No."), 2}});
		GEngine->GameViewport->AddViewportWidgetContent(W, 70);
	}));
