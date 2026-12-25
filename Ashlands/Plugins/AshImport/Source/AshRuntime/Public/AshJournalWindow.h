// The journal (remaster presentation, I; PLAN.md §5 "quest log grouped by quest"): two pages, Journal (every entry in
// the order it was written, under its in-game date) and Quests (entries grouped by quest, active quests first).
// J or Escape closes it. Plain Slate, filled by UAshDialogueSubsystem::ToggleJournal.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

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

	DECLARE_DELEGATE_OneParam(FOnFollow, const FString&);

	SLATE_BEGIN_ARGS(SAshJournalWindow) {}
		SLATE_ARGUMENT(TArray<FEntry>, Entries)
		SLATE_EVENT(FSimpleDelegate, OnClose)
		SLATE_ARGUMENT(FString, Followed)  // the quest the markers show; empty: the newest
		SLATE_EVENT(FOnFollow, OnFollow)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual void Tick(const FGeometry& Geometry, const double Time, const float Delta) override;
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override;

	// "16 Last Seed (Day 1)": the game starts on 16 Last Seed (the master's Day and Month globals, O).
	static FString DateText(int32 DaysSinceStart);
	// The quest's name from its journal entries, else one made from its ID (some quests have none).
	static FString QuestTitle(const FString& Name, const FString& Id);
	void ShowPage(bool bQuests);  // false: Journal, true: Quests (Tab switches)

private:
	TArray<FEntry> Entries;
	FSimpleDelegate OnClose;
	FString Followed;
	FOnFollow OnFollow;
	TSharedPtr<SVerticalBox> Page;
	TSharedPtr<class SScrollBox> Scroll;
	bool bQuestPage = false;
};
