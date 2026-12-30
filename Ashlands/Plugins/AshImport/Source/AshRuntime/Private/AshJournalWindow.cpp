#include "AshJournalWindow.h"
#include "AshTone.h"
#include "AshGamepad.h"

#include "Framework/Application/SlateApplication.h"
#include "Framework/Text/SlateHyperlinkRun.h"
#include "Brushes/SlateColorBrush.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateTypes.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Text/SRichTextBlock.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
const FLinearColor JrnPaper(0.83f, 0.76f, 0.6f, 0.98f);
const FLinearColor JrnInk(0.16f, 0.11f, 0.06f, 1.f);
const FLinearColor JrnRed(0.45f, 0.1f, 0.06f, 1.f);
const FLinearColor JrnFaded(0.38f, 0.32f, 0.24f, 1.f);
const FLinearColor JrnTab(0.6f, 0.5f, 0.36f, 1.f);
const FLinearColor JrnBack(0.72f, 0.63f, 0.47f, 1.f);  // a tab that is not open

const FButtonStyle& JrnTabs()
{
	static const FButtonStyle S = FButtonStyle().SetNormal(FSlateColorBrush(FLinearColor::White)).SetHovered(FSlateColorBrush(FLinearColor(1.12f, 1.12f, 1.12f)))
		.SetPressed(FSlateColorBrush(FLinearColor(0.85f, 0.85f, 0.85f)));
	return S;
}

TSharedRef<STextBlock> JrnLabel(const FString& Text, const FLinearColor& Colour, int32 Size = 15)
{
	return SNew(STextBlock)
		.Text(FText::FromString(Text))
		.Font(FCoreStyle::GetDefaultFontStyle("Regular", Size))
		.ColorAndOpacity(Colour)
		.AutoWrapText(true);
}

const FSlateStyleSet& JrnStyle()
{
	static const TSharedRef<FSlateStyleSet> S = []()
	{
		TSharedRef<FSlateStyleSet> New = MakeShared<FSlateStyleSet>(TEXT("AshJournal"));
		const FTextBlockStyle Text = FTextBlockStyle().SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 15)).SetColorAndOpacity(JrnInk);
		FTextBlockStyle Link = Text;
		Link.SetColorAndOpacity(FLinearColor(0.05f, 0.12f, 0.42f, 1.f));
		const FButtonStyle Plain = FButtonStyle().SetNormal(FSlateNoResource()).SetHovered(FSlateNoResource()).SetPressed(FSlateNoResource());
		New->Set("JrnText", Text);
		New->Set("JrnLink", FHyperlinkStyle().SetUnderlineStyle(Plain).SetTextStyle(Link).SetPadding(FMargin(0)));
		return New;
	}();
	return *S;
}
}  // namespace

FString SAshJournalWindow::DateText(int32 DaysSinceStart)
{
	static const TCHAR* Months[12] = {TEXT("Morning Star"), TEXT("Sun's Dawn"), TEXT("First Seed"), TEXT("Rain's Hand"),
		TEXT("Second Seed"), TEXT("Midyear"), TEXT("Sun's Height"), TEXT("Last Seed"), TEXT("Hearthfire"), TEXT("Frostfall"),
		TEXT("Sun's Dusk"), TEXT("Evening Star")};
	static const int32 Lengths[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
	int32 Month = 7, Day = 16;
	for (int32 I = 0; I < DaysSinceStart; ++I)
		if (++Day > Lengths[Month]) { Day = 1; Month = (Month + 1) % 12; }
	return FString::Printf(TEXT("%d %s (Day %d)"), Day, Months[Month], DaysSinceStart + 1);
}

FString SAshJournalWindow::WhenText(int32 DaysSinceStart, float Hour)
{
	// The game begins 137 days before the year ends, in 427 of the Third Era (the master's Year global).
	const int32 Year = 427 + (DaysSinceStart < 138 ? 0 : 1 + (DaysSinceStart - 138) / 365), Minutes = FMath::Clamp(FMath::FloorToInt32(Hour * 60.f), 0, 24 * 60 - 1);
	FString Date = DateText(DaysSinceStart), Day;
	Date.Split(TEXT(" ("), &Date, &Day);
	return FString::Printf(TEXT("%s, 3E %d (%s, %02d:%02d"), *Date, Year, *Day, Minutes / 60, Minutes % 60);
}

void SAshJournalWindow::Construct(const FArguments& InArgs)
{
	Entries = InArgs._Entries;
	OnClose = InArgs._OnClose;
	Followed = InArgs._Followed;
	OnFollow = InArgs._OnFollow;
	Heard = InArgs._Heard;
	Links = InArgs._Links;
	for (const FAshHeard& H : Heard) Names.Add(H.Topic.ToLower(), H.Topic);
	auto Tab = [this](const TCHAR* Name, EPage To)
	{
		// Not for the highlight, nor is Close: they have keys, and stood between it and the quests.
		// The one that is open: red, bold and underlined; the others lie back in the paper.
		const TSharedRef<STextBlock> Word = JrnLabel(Name, JrnPaper, 14);
		Word->SetColorAndOpacity(TAttribute<FSlateColor>::CreateLambda([this, To]() { return FSlateColor(At == To ? JrnPaper : JrnInk); }));
		Word->SetFont(TAttribute<FSlateFontInfo>::CreateLambda([this, To]() { return FCoreStyle::GetDefaultFontStyle(At == To ? "Bold" : "Regular", 14); }));
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SButton).IsFocusable(false)
				.ButtonStyle(&JrnTabs())
				.ContentPadding(FMargin(16.f, 5.f))
				.ButtonColorAndOpacity_Lambda([this, To]() { return At == To ? JrnRed : JrnBack; })
				.OnClicked_Lambda([this, To]() { Trail.Reset(); ShowPage(To); return FReply::Handled(); })
				[Word]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox).HeightOverride(3.f)
				[
					SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).Padding(0.f)
					.BorderBackgroundColor_Lambda([this, To]() { return FSlateColor(At == To ? JrnRed : JrnPaper); })
				]
			];
	};
	ChildSlot
	.HAlign(HAlign_Center)
	.VAlign(VAlign_Center)
	[
		SNew(SBox).WidthOverride(820.f).HeightOverride(620.f)
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(JrnPaper)
			.Padding(FMargin(30.f, 20.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)[Tab(TEXT("Journal"), EPage::Journal)]
					+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)[Tab(TEXT("Quests"), EPage::Quests)]
					+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)[Tab(TEXT("Topics"), EPage::Topics)]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[JrnLabel(AshPad::Active() ? TEXT("LB / RB") : TEXT("Tab"), JrnFaded, 12)]
					+ SHorizontalBox::Slot().FillWidth(1.f)
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton).IsFocusable(false)
						.ButtonColorAndOpacity(JrnTab)
						.OnClicked_Lambda([this]() { OnClose.ExecuteIfBound(); return FReply::Handled(); })
						[JrnLabel(AshPad::Active() ? TEXT("Close  (B)") : TEXT("Close"), JrnPaper, 14)]
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, -10, 0, 10)
				[
					SNew(SBox).HeightOverride(1.f)[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(JrnRed)]
				]
				+ SVerticalBox::Slot().FillHeight(1.f)
				[
					SAssignNew(Scroll, SScrollBox) + SScrollBox::Slot()[SAssignNew(Page, SVerticalBox)]
				]
			]
		]
	];
	Fill();
}

FString SAshJournalWindow::QuestTitle(const FString& Name, const FString& Id)
{
	if (!Name.IsEmpty()) return Name;
	// "MS_BarbarianBooks" -> "Barbarian Books"; "rules_blades" -> "Rules: Blades".
	static const TPair<const TCHAR*, const TCHAR*> Groups[] = {
		{TEXT("rules_"), TEXT("Rules: ")}, {TEXT("town_"), TEXT("About ")}, {TEXT("blades_"), TEXT("Blades: ")},
		{TEXT("mt_s_"), TEXT("Morag Tong: ")}, {TEXT("ms_"), TEXT("")}, {TEXT("mg_"), TEXT("Mages Guild: ")},
		{TEXT("hr_"), TEXT("Redoran: ")}, {TEXT("co_"), TEXT("East Empire: ")}, {TEXT("ic_"), TEXT("Imperial Cult: ")},
		{TEXT("bm_"), TEXT("")}, {TEXT("va_"), TEXT("")}};
	FString Rest = Id, Group;
	for (const auto& [Prefix, Title] : Groups)
		if (Id.StartsWith(Prefix)) { Group = Title; Rest = Id.Mid(FCString::Strlen(Prefix)); break; }
	while (Rest.Len() && FChar::IsDigit(Rest[Rest.Len() - 1])) Rest.LeftChopInline(1);
	FString Out;
	for (int32 I = 0; I < Rest.Len(); ++I)
	{
		const TCHAR C = Rest[I];
		if (C == TEXT('_') || C == TEXT(' ')) { if (Out.Len() && !Out.EndsWith(TEXT(" "))) Out += TEXT(' '); continue; }
		if (I > 0 && FChar::IsUpper(C) && FChar::IsLower(Rest[I - 1])) Out += TEXT(' ');
		Out += Out.IsEmpty() || Out.EndsWith(TEXT(" ")) ? FChar::ToUpper(C) : C;
	}
	return Group + (Out.IsEmpty() ? Id : Out.TrimEnd());
}

void SAshJournalWindow::ShowPage(EPage To)
{
	if (To != At && Scroll) Scroll->SetScrollOffset(0.f);  // each page from its top
	if (To != At) AshTone::Play(nullptr, TEXT("book page"));
	At = To;
	Fill();
}

void SAshJournalWindow::OpenTopic(const FString& Topic)
{
	const FString* Name = Names.Find(Topic.ToLower());
	if (!Name) return;
	if (At != EPage::Topics) Trail.Reset();
	if (Trail.IsEmpty() || Trail.Last() != *Name) Trail.Add(*Name);
	At = EPage::Topics;
	Scroll->SetScrollOffset(0.f);
	AshTone::Play(nullptr, TEXT("book page"));
	Fill();
	TakeKeys();
}

void SAshJournalWindow::Back()
{
	if (Trail.Num()) Trail.Pop();
	Scroll->SetScrollOffset(0.f);
	AshTone::Play(nullptr, TEXT("book page"));
	Fill();
	TakeKeys();
}

void SAshJournalWindow::TakeKeys()
{
	if (FSlateApplication::IsInitialized()) FSlateApplication::Get().SetKeyboardFocus(SharedThis(this));
}

TSharedRef<SWidget> SAshJournalWindow::Linkable(const FString& Text, const FString& Not)
{
	TArray<SAshDialogueWindow::FLink> Here;
	if (Links && Names.Num()) Here = Links(Text);
	Here.RemoveAll([&](const SAshDialogueWindow::FLink& L) { return L.Topic.Equals(Not, ESearchCase::IgnoreCase) || !Names.Contains(L.Topic.ToLower()); });
	for (const SAshDialogueWindow::FLink& L : Here) LinkedTopics.AddUnique(L.Topic);
	if (Here.IsEmpty()) return JrnLabel(Text, JrnInk);
	return SNew(SRichTextBlock)
		.Text(FText::FromString(SAshDialogueWindow::Markup(Text, Here, TEXT("JrnLink"))))
		.TextStyle(JrnStyle(), "JrnText")
		.DecoratorStyleSet(&JrnStyle())
		.AutoWrapText(true)
		+ SRichTextBlock::HyperlinkDecorator(TEXT("topic"), FSlateHyperlinkRun::FOnClick::CreateLambda([this](const FSlateHyperlinkRun::FMetadata& M)
		{
			// On the next frame: the page with the word just clicked is thrown away.
			if (const FString* T = M.Find(TEXT("href")))
				RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateLambda([this, To = *T](double, float) { OpenTopic(To); return EActiveTimerReturnType::Stop; }));
		}));
}

void SAshJournalWindow::FillTopics()
{
	auto Add = [this](const TSharedRef<SWidget>& W, float Top) { Page->AddSlot().AutoHeight().Padding(0, Top, 0, 0)[W]; };
	if (Trail.Num())
	{
		const FString Topic = Trail.Last();
		Add(SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[JrnLabel(Topic, JrnRed, 18)]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SButton)
				.ButtonColorAndOpacity(JrnTab)
				.OnClicked_Lambda([this]() { Back(); return FReply::Handled(); })
				[JrnLabel(Trail.Num() > 1 ? TEXT("Back to ") + Trail[Trail.Num() - 2] : FString(TEXT("All topics")), JrnPaper, 14)]
			], 0);
		Said = Topic;
		for (const FAshHeard& H : Heard)
		{
			if (H.Topic != Topic) continue;
			Add(JrnLabel(FString::Printf(TEXT("%s, %s"), *H.Who, *DateText(H.Day)), JrnFaded, 13), 12);
			Add(Linkable(H.Text, Topic), 2);
			Said += FString::Printf(TEXT(" | %s: %s"), *H.Who, *H.Text);
		}
		return;
	}
	if (Names.IsEmpty())
	{
		Add(JrnLabel(TEXT("Nothing yet. What people tell you when you ask about a topic is kept here."), JrnFaded), 0);
		return;
	}
	TArray<FString> Keys;
	Names.GetKeys(Keys);
	Keys.Sort([](const FString& A, const FString& B) { return A.Compare(B, ESearchCase::CaseSensitive) < 0; });
	// The letters lead down the page. They are for the mouse: the highlight goes from topic to topic.
	TSharedRef<SWrapBox> Letters = SNew(SWrapBox).UseAllottedSize(true);
	Add(Letters, 0);
	TCHAR Last = 0;
	for (const FString& K : Keys)
	{
		const FString Name = Names[K];
		const TCHAR Letter = FChar::ToUpper(K[0]);
		if (Letter != Last)
		{
			const TSharedRef<SWidget> Heading = JrnLabel(FString::Chr(Letter), JrnRed, 16);
			Letters->AddSlot().Padding(0, 0, 4, 4)
			[
				SNew(SButton).IsFocusable(false)
				.ButtonColorAndOpacity(JrnTab)
				.OnClicked_Lambda([this, To = TWeakPtr<SWidget>(Heading)]() { if (To.IsValid()) Scroll->ScrollDescendantIntoView(To.Pin(), true, EDescendantScrollDestination::TopOrLeft); return FReply::Handled(); })
				[JrnLabel(FString::Chr(Letter), JrnPaper, 13)]
			];
			Add(Heading, 10);
			Last = Letter;
		}
		Add(SNew(SButton)
			.ButtonColorAndOpacity(FLinearColor::Transparent)
			.OnClicked_Lambda([this, Name]() { OpenTopic(Name); return FReply::Handled(); })
			[JrnLabel(Name, JrnInk)], 0);
		Said += (Said.IsEmpty() ? TEXT("") : TEXT("; ")) + Name;
	}
}

void SAshJournalWindow::Fill()
{
	const bool bQuests = At == EPage::Quests;
	Page->ClearChildren();
	Said.Reset();
	LinkedTopics.Reset();
	if (At == EPage::Topics) { FillTopics(); return; }
	auto Add = [this](const TSharedRef<SWidget>& W, float Top) { Page->AddSlot().AutoHeight().Padding(0, Top, 0, 0)[W]; };
	if (Entries.IsEmpty())
	{
		Add(JrnLabel(TEXT("The journal is empty."), JrnFaded), 0);
		return;
	}
	if (!bQuests)
	{
		// Newest first.
		int32 LastDay = -1;
		for (int32 I = Entries.Num() - 1; I >= 0; --I)
		{
			const FEntry& E = Entries[I];
			if (E.Day != LastDay) Add(JrnLabel(DateText(E.Day), JrnRed, 16), LastDay < 0 ? 0 : 14);
			LastDay = E.Day;
			Add(Linkable(E.Text), 4);
		}
		return;
	}
	// Quests: the one written to last comes first, and its entries newest first; a quest is finished once any of its entries finishes it.
	TArray<FString> Order;
	TMap<FString, bool> Finished;
	TMap<FString, FString> Latest;  // name -> the ID written to last, which "Follow" points at
	TMap<FString, TSet<FString>> Ids;  // name -> all its IDs, lower case
	for (int32 I = Entries.Num() - 1; I >= 0; --I)
	{
		const FEntry& E = Entries[I];
		const FString Title = QuestTitle(E.QuestName, E.Quest);
		if (!Finished.Contains(Title)) Order.Add(Title);
		Finished.FindOrAdd(Title) |= E.bFinished;
		Latest.FindOrAdd(Title, E.Quest);
		Ids.FindOrAdd(Title).Add(E.Quest.ToLower());
	}
	Add(JrnLabel(TEXT("Follow a quest, and the compass and map show only that one, when a place for it is known."), JrnFaded, 12), 0);
	for (int32 Pass = 0; Pass < 2; ++Pass)  // active, then finished
	{
		bool bHeader = false;
		for (const FString& Q : Order)
		{
			if (Finished[Q] != (Pass == 1)) continue;
			if (!bHeader) { Add(JrnLabel(Pass ? TEXT("Finished") : TEXT("Active"), JrnFaded, 13), Pass ? 18 : 8); bHeader = true; }
			const TSharedRef<STextBlock> Title = JrnLabel(Q, Pass ? JrnFaded : JrnRed, 17);
			if (Pass)
				Add(Title, 10);
			else
			{
				// Choose which quest the compass and map point to. The button changes where it stands: a page built anew would
				// lose the highlight and its place.
				const FString Id = Latest[Q];
				auto On = [this, Mine = Ids[Q]]() { return Mine.Contains(Followed.ToLower()); };
				Add(SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[Title]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton)
						.ButtonColorAndOpacity_Lambda([On]() { return FSlateColor(On() ? JrnRed : JrnTab); })
						.OnClicked_Lambda([this, Id, On]()
						{
							Followed = On() ? FString() : Id;
							OnFollow.ExecuteIfBound(Followed);
							return FReply::Handled();
						})
						[
							SNew(SBox).WidthOverride(72.f).HAlign(HAlign_Center)
							[
								SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 12)).ColorAndOpacity(JrnPaper)
								.Text_Lambda([On]() { return FText::FromString(On() ? TEXT("Following") : TEXT("Follow")); })
							]
						]
					], 10);
			}
			for (int32 I = Entries.Num() - 1; I >= 0; --I)
				if (const FEntry& E = Entries[I]; QuestTitle(E.QuestName, E.Quest) == Q) Add(JrnLabel(FString::Printf(TEXT("%s: %s"), *DateText(E.Day), *E.Text), Pass ? JrnFaded : JrnInk, 14), 4);
		}
	}
}

// Before the button with the highlight, which would take Tab to move to the next one.
FReply SAshJournalWindow::OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Key)
{
	if (Key.GetKey() != EKeys::Tab) return SCompoundWidget::OnPreviewKeyDown(Geometry, Key);
	Trail.Reset();
	ShowPage(EPage((uint8(At) + 1) % 3));
	return FReply::Handled();
}

FReply SAshJournalWindow::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key)
{
	if (Key.GetKey() == EKeys::Escape && At == EPage::Topics && Trail.Num()) { Back(); return FReply::Handled(); }
	if (Key.GetKey() == EKeys::J || Key.GetKey() == EKeys::Escape) { OnClose.ExecuteIfBound(); return FReply::Handled(); }
	return SCompoundWidget::OnKeyDown(Geometry, Key);
}
