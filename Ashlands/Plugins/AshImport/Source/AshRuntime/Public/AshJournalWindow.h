// The journal (remaster presentation, I; PLAN.md §5 "quest log grouped by quest"): three pages, Journal (every entry
// in the order it was written, under its in-game date), Quests (entries grouped by quest, active quests first) and Topics
// (all that was heard, by letter, with what was said and by whom). Words that name a topic heard lead to it.
// J or Escape closes it; on a topic Escape goes back. Plain Slate, filled by UAshDialogueSubsystem::ToggleJournal.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

#include "AshDialogue.h"
#include "AshDialogueWindow.h"

class SVerticalBox;

class ASHRUNTIME_API SAshJournalWindow : public SCompoundWidget
{
public:
	struct FEntry
	{
		FString Quest;       // quest id
		FString QuestName;   // display name; empty = none in the data
		FString Text;
		int32 Day = 0;       // days since the start of the game
		bool bFinished = false;  // this entry finishes its quest
	};

	enum class EPage : uint8 { Journal, Quests, Topics };
	using FFindLinks = TFunction<TArray<SAshDialogueWindow::FLink>(const FString&)>;

	DECLARE_DELEGATE_OneParam(FOnFollow, const FString&);

	SLATE_BEGIN_ARGS(SAshJournalWindow) {}
		SLATE_ARGUMENT(TArray<FEntry>, Entries)
		SLATE_ARGUMENT(TArray<FAshHeard>, Heard)
		SLATE_ARGUMENT(FFindLinks, Links)  // the topics named in a text
		SLATE_EVENT(FSimpleDelegate, OnClose)
		SLATE_ARGUMENT(FString, Followed)  // the quest the markers show; empty: the newest
		SLATE_EVENT(FOnFollow, OnFollow)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override;
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override;

	// "16 Last Seed (Day 1)": the game starts on 16 Last Seed (the master's Day and Month globals, O).
	static FString DateText(int32 DaysSinceStart);
	// "16 Last Seed, 3E 427 (Day 1), 09:24"
	static FString WhenText(int32 DaysSinceStart, float Hour);
	// The quest's name from its journal entries, else one made from its ID (some quests have none).
	static FString QuestTitle(const FString& Name, const FString& Id);
	void ShowPage(EPage To);  // Tab goes round them
	void OpenTopic(const FString& Topic);
	// What the page holds of topics, for tests: the index, or a topic with what was said; and the topics it links to.
	const FString& Written() const { return Said; }
	const TArray<FString>& Linked() const { return LinkedTopics; }

private:
	TArray<FEntry> Entries;
	FSimpleDelegate OnClose;
	FString Followed;
	FOnFollow OnFollow;
	TArray<FAshHeard> Heard;
	FFindLinks Links;
	TMap<FString, FString> Names;  // topics heard: lower case -> as spelled
	TArray<FString> Trail;         // topics opened one from another; the last is shown, none: the index
	FString Said;
	TArray<FString> LinkedTopics;
	void Fill();                   // builds the page anew
	void FillTopics();
	void Back();
	void TakeKeys();               // after a page is built anew, or the keys would go nowhere
	TSharedRef<SWidget> Linkable(const FString& Text, const FString& Not = FString());  // Not: a topic that is no link here
	TSharedPtr<SVerticalBox> Page;
	TSharedPtr<class SScrollBox> Scroll;
	EPage At = EPage::Journal;
};
