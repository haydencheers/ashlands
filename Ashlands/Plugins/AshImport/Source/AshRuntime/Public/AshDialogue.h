// Conversations (spec/dialogue.md §9, docs/importer.md "Dialogue"): greeting, topics, links, Choice, result
// scripts, dispositions and the journal. The rules live in ash::dialogue::Session; this is the game side.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include <span>

#include "ash/script/Host.h"
#include "ash/social/Social.h"

#include "AshDialogue.generated.h"

class UAshReferenceComponent;
class SAshDialogueWindow;
namespace ash::dialogue { struct Line; class MapTextVariables; }

// The player as dialogue sees it, until character creation exists (PLAN.md M7): defaults, changeable from the console.
USTRUCT()
struct FAshPlayerSheet
{
	GENERATED_BODY()
	UPROPERTY() FString Name = TEXT("Outlander");
	UPROPERTY() FString Race = TEXT("Dark Elf");
	UPROPERTY() FString Class = TEXT("Warrior");
	UPROPERTY() bool bFemale = false;
	UPROPERTY() int32 Level = 1;
	UPROPERTY() int32 Attribute = 40;      // every attribute
	UPROPERTY() int32 Skill = 30;          // every skill
	// From the character (UAshCharacterSubsystem); empty until it is built: Attribute and Skill stand in.
	UPROPERTY() TArray<int32> Attributes;  // ash::character::Attribute order
	UPROPERTY() TArray<int32> Skills;      // 27, skill index order
	UPROPERTY() int32 Health = 100;
	UPROPERTY() int32 Magicka = 100;
	UPROPERTY() int32 Fatigue = 100;
};

USTRUCT()
struct FAshJournalEntry
{
	GENERATED_BODY()
	UPROPERTY() FString Quest;
	UPROPERTY() int32 Index = 0;
	UPROPERTY() FString Text;
	UPROPERTY() int32 Day = 0;
};

// What somebody said about a topic, kept in the journal: once for each different answer, by who gave it first.
USTRUCT()
struct FAshHeard
{
	GENERATED_BODY()
	UPROPERTY() FString Topic;  // as the data spells it
	UPROPERTY() FString Who;    // the speaker's name
	UPROPERTY() FString Text;
	UPROPERTY() int32 Day = 0;
};

// A change of somebody's opinion of the player that wears off (spec/rules.md 7.3).
struct FAshPassing
{
	float Amount = 0.f, At = 0.f;  // as it was, and when (game hours)
	bool bTrade = false;           // from dealing with them
	friend FArchive& operator<<(FArchive& A, FAshPassing& P) { return A << P.Amount << P.At << P.bTrade; }
};

UCLASS()
class ASHRUNTIME_API UAshDialogueSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
	friend class UAshSaveSubsystem;
public:
	// Opens a conversation with an NPC. False if one is already open or the speaker is unknown.
	bool Start(UAshReferenceComponent* Speaker, bool bForced = false);  // forced: they begin it (ForceGreeting)
	void End();
	bool IsOpen() const { return Window.IsValid(); }
	bool IsOver() const { return bGoodbye; }  // only goodbye is left to say
	bool MustChoose() const { return PendingChoices.Num() > 0; }
	TArray<int32> Offered() const { TArray<int32> Out; for (const auto& C : PendingChoices) Out.Add(C.Value); return Out; }  // the answers' numbers
	FString OfferedText() const { FString Out; for (const auto& C : PendingChoices) Out += FString::Printf(TEXT("%d %s; "), C.Value, *C.Key.Left(40)); return Out; }
	// The journal window (J): opens over the game with the mouse cursor; J or Escape closes it.
	void ToggleJournal();
	void AnnounceFinished(const FString& Title);  // "Quest complete: ..." on screen
	int32 Announced = 0;  // how often so far (tests)
	bool IsJournalOpen() const { return JournalWindow.IsValid(); }
	class SAshJournalWindow* JournalWindowWidget() const { return JournalWindow.Get(); }

	// Script functions that belong to dialogue (called from the script host). True if handled.
	bool HandleCall(const FString& Function, UAshReferenceComponent* Self, std::span<const ash::script::Value> Args, double& Result);
	// Journal entry added by a script (Journal function): text from the journal topic, shown in the conversation.
	void AddJournalEntry(const FString& Quest, int32 Index);

	int32 Disposition(const UAshReferenceComponent* R) const;
	// Asking a topic and answering a choice, as the window does (also Ash.Ask / Ash.Choose).
	void Ask(const FString& Topic);
	void Choose(int32 Choice);

	UPROPERTY() FAshPlayerSheet Player;
	UPROPERTY() TArray<FAshJournalEntry> JournalEntries;
	UPROPERTY() TArray<FAshHeard> Heard;             // in the order it was said
	SAshDialogueWindow* TalkWindow() const { return Window.Get(); }
	TSet<FString> KnownTopics;                       // topic ids, lower case
	TMap<FString, FString> TopicNames;               // lower case -> as spelled
	TMap<FString, int32> DispositionChange;          // reference key -> change from the base disposition
	TMap<FString, TArray<FAshPassing>> Passing;      // the same, of what wears off
	void Impress(const UAshReferenceComponent* R, float Amount, bool bTrade);
	float PassingOpinion(const FString& Key, bool bTradeOnly = false) const;  // what is left of it now
	int32 ReputationOf(const UAshReferenceComponent* R) const;  // of somebody else: their record's, or what a script has made of it
	TSet<FString> TalkedTo;                          // reference keys
	// Faction ranks, reputation and expulsions, and the player's general reputation (PcReputation).
	ash::social::Factions Factions;
	// A voiced line of a topic such as "Hello" or "Attack", spoken without opening a conversation.
	bool Bark(UAshReferenceComponent* Who, const char* Topic);
	// The player's rank in a faction, -1 if not a member.
	int32 FactionRank(const FString& Faction) const { return Factions.rank(TCHAR_TO_UTF8(*Faction)); }
	int32 Reputation = 0;
	TMap<FString, int32> FightChange;                // reference key -> change to AI fight (taunts)

	UAshReferenceComponent* CurrentSpeaker() const { return Speaker.Get(); }
	// A persuasion attempt or another line from the fixed topics ("Admire Success", "Service Refusal"), if the
	// speaker has one. False when nothing matches.
	bool SayService(const FString& Topic, const FString& Heading);
	void Note(const FString& Text);                  // a note in the conversation window
	void RefreshServices();                          // which service buttons the speaker offers

private:
	friend class FAshSpeakerContext;
	struct FShown;
	void Show(const ash::dialogue::Line& Line, const FString& Heading);
	bool HandleFactionCall(const FString& Function, UAshReferenceComponent* Self, std::span<const ash::script::Value> Args, double& Result);
	void RefreshTopics();
	void RunResult(const std::string& Script);
	void FillVariables(ash::dialogue::MapTextVariables& Vars, const UAshReferenceComponent* Who = nullptr) const;  // Who: else the one spoken to
	void Remember(const ash::dialogue::Line& Line);
	FString CellName() const;

	TWeakObjectPtr<UAshReferenceComponent> Speaker;
	TSharedPtr<SAshDialogueWindow> Window;
	TSharedPtr<class SAshJournalWindow> JournalWindow;
	FString CurrentTopic;                            // topic id of the last line (for Choice)
	bool bGoodbye = false;
	bool bInResult = false;
	TArray<TPair<FString, int32>> PendingChoices;
};
