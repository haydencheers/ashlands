#include "AshJournalWindow.h"
#include "AshGamepad.h"

#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
const FLinearColor JrnPaper(0.83f, 0.76f, 0.6f, 0.98f);
const FLinearColor JrnInk(0.16f, 0.11f, 0.06f, 1.f);
const FLinearColor JrnRed(0.45f, 0.1f, 0.06f, 1.f);
const FLinearColor JrnFaded(0.38f, 0.32f, 0.24f, 1.f);
const FLinearColor JrnTab(0.6f, 0.5f, 0.36f, 1.f);

TSharedRef<STextBlock> JrnLabel(const FString& Text, const FLinearColor& Colour, int32 Size = 15)
{
	return SNew(STextBlock)
		.Text(FText::FromString(Text))
		.Font(FCoreStyle::GetDefaultFontStyle("Regular", Size))
		.ColorAndOpacity(Colour)
		.AutoWrapText(true);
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

void SAshJournalWindow::Construct(const FArguments& InArgs)
{
	Entries = InArgs._Entries;
	OnClose = InArgs._OnClose;
	Followed = InArgs._Followed;
	OnFollow = InArgs._OnFollow;
	auto Tab = [this](const TCHAR* Name, bool bQuests)
	{
		return SNew(SButton)
			.ButtonColorAndOpacity(JrnTab)
			.OnClicked_Lambda([this, bQuests]() { ShowPage(bQuests); return FReply::Handled(); })
			[JrnLabel(Name, JrnPaper, 14)];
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
					+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)[Tab(TEXT("Journal"), false)]
					+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)[Tab(TEXT("Quests"), true)]
					+ SHorizontalBox::Slot().FillWidth(1.f)
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton)
						.ButtonColorAndOpacity(JrnTab)
						.OnClicked_Lambda([this]() { OnClose.ExecuteIfBound(); return FReply::Handled(); })
						[JrnLabel(AshPad::Active() ? TEXT("Close  (B)") : TEXT("Close"), JrnPaper, 14)]
					]
				]
				+ SVerticalBox::Slot().FillHeight(1.f)
				[
					SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(Page, SVerticalBox)]
				]
			]
		]
	];
	ShowPage(false);
}

void SAshJournalWindow::ShowPage(bool bQuests)
{
	bQuestPage = bQuests;
	Page->ClearChildren();
	auto Add = [this](const TSharedRef<SWidget>& W, float Top) { Page->AddSlot().AutoHeight().Padding(0, Top, 0, 0)[W]; };
	if (Entries.IsEmpty())
	{
		Add(JrnLabel(TEXT("The journal is empty."), JrnFaded), 0);
		return;
	}
	if (!bQuests)
	{
		int32 LastDay = -1;
		for (const FEntry& E : Entries)
		{
			if (E.Day != LastDay) Add(JrnLabel(DateText(E.Day), JrnRed, 16), LastDay < 0 ? 0 : 14);
			LastDay = E.Day;
			Add(JrnLabel(E.Text, JrnInk), 4);
		}
		return;
	}
	// Quests: in the order first written; a quest is finished once any of its entries finishes it.
	TArray<FString> Order;
	TMap<FString, bool> Finished;
	for (const FEntry& E : Entries)
	{
		if (!Finished.Contains(E.Quest)) Order.Add(E.Quest);
		Finished.FindOrAdd(E.Quest) |= E.bFinished;
	}
	for (int32 Pass = 0; Pass < 2; ++Pass)  // active, then finished
	{
		bool bHeader = false;
		for (const FString& Q : Order)
		{
			if (Finished[Q] != (Pass == 1)) continue;
			if (!bHeader) { Add(JrnLabel(Pass ? TEXT("Finished") : TEXT("Active"), JrnFaded, 13), Pass ? 18 : 0); bHeader = true; }
			const FEntry* First = Entries.FindByPredicate([&](const FEntry& E) { return E.Quest == Q; });
			const TSharedRef<STextBlock> Title = JrnLabel(First->QuestName.IsEmpty() ? Q : First->QuestName, Pass ? JrnFaded : JrnRed, 17);
			if (Pass)
				Add(Title, 10);
			else
			{
				// Choose which quest the compass and map point to.
				const bool bOn = Followed.Equals(Q, ESearchCase::IgnoreCase);
				Add(SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[Title]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton)
						.ButtonColorAndOpacity(bOn ? JrnRed : JrnTab)
						.OnClicked_Lambda([this, Q, bOn]()
						{
							Followed = bOn ? FString() : Q;
							OnFollow.ExecuteIfBound(Followed);
							ShowPage(true);
							return FReply::Handled();
						})
						[JrnLabel(bOn ? TEXT("Following") : TEXT("Follow"), JrnPaper, 12)]
					], 10);
			}
			for (const FEntry& E : Entries)
				if (E.Quest == Q) Add(JrnLabel(FString::Printf(TEXT("%s: %s"), *DateText(E.Day), *E.Text), Pass ? JrnFaded : JrnInk, 14), 4);
		}
	}
}

FReply SAshJournalWindow::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key)
{
	if (Key.GetKey() == EKeys::J || Key.GetKey() == EKeys::Escape) { OnClose.ExecuteIfBound(); return FReply::Handled(); }
	if (Key.GetKey() == EKeys::Tab) { ShowPage(!bQuestPage); return FReply::Handled(); }
	return SCompoundWidget::OnKeyDown(Geometry, Key);
}
