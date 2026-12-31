// Where the quests in the journal lead and which of them our own rules call finished (docs/quest-targets.md). Reads the
// quest target files, keeps in the save what the player has done towards each entry, and finds where the targets stand
// now. The map and compass (AshMap.h) draw the answer; the game's own scripts and dialogue never see any of it.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include <memory>
#include <string>
#include <vector>

#include "AshQuests.generated.h"

namespace ash::quest { class TargetFiles; class Targets; struct Goal; struct Progress; }
namespace ash::lively { struct Circle; }

// One thing a quest points at. In original-game units (x east, y north).
struct FAshQuestSpot
{
	FString Id, Label;
	bool bHere = false;     // At: where to head for in the place the player is in
	bool bOutside = false;  // Outside: where that is outdoors, for the map
	FVector2D At = FVector2D::ZeroVector, Outside = FVector2D::ZeroVector;
	float AtHigh = 0.f;         // how high At is: on which storey
	float High = -1e9f;         // how high that is outdoors, for the map; below everything: not known
	float Radius = 0.f;         // outdoors, an area to search; 0 for a point
	bool bAreaHere = false;     // At is the middle of that area, not a door on the way to it
	bool Same(const FAshQuestSpot& O) const { return bHere == O.bHere && bOutside == O.bOutside && Radius == O.Radius && Label == O.Label && At.Equals(O.At, 1.0) && Outside.Equals(O.Outside, 1.0); }
};

struct FAshQuestMark
{
	FString QuestId, Quest;  // journal ID in lower case; title
	FString Goal;            // what to do, in one line; empty when nothing is known
	FString Objective;       // the title and the goal
	TArray<FAshQuestSpot> Spots;
	bool bFinished = false;
	bool IsSet() const { return !Objective.IsEmpty(); }
	FString Labels() const;
};

UCLASS()
class ASHRUNTIME_API UAshQuestSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	static UAshQuestSubsystem* Get(const UObject* WorldContext);

	// A conversation has been opened, before anything is said in it.
	void Spoke(const FString& ActorId);
	void ReadBook(const FString& ItemId);
	// Quests finished by our own rules, lower case. Also keeps what the player has just done, and announces what that
	// finishes, so it is to be called regularly.
	TSet<FString> Finished();
	// Whether what the player sees as one quest is over. Several journal IDs can share a title (an errand and what comes of it, the
	// people of one tale): it ends once, with the end the game's journal marks, else when all begun under that title are done (D112).
	bool IsOver(const FString& Quest);
	// The quest to show: the one followed, else the newest with somewhere to go; finished ones last. Here: the player,
	// or where they last stood outdoors; Cell: the interior they are in, lower case, or empty.
	FAshQuestMark Active(const FString& Cell, const FVector2D& Here, const FVector2D& Outdoors);
	// Every unfinished quest of the journal, newest first, with or without somewhere to go.
	TArray<FAshQuestMark> Open(const FString& Cell, const FVector2D& Here, const FVector2D& Outdoors);
	// Follow a quest, or none in particular (empty).
	void Follow(const FString& Quest);
	FString Followed() const;

	// Outdoor places that quests point at, which plugins keep clear of (AshLively.h).
	std::vector<ash::lively::Circle> OutdoorPlaces();
	bool DoorOf(const FString& Room, FVector2D& At) const;  // where one goes in from outdoors on the way there, original units

private:
	struct FFrom { FString Cell; FVector2D Here, Outdoors; };
	bool Load();
	ash::quest::Progress Look(const FString& Quest, int32 Index, const FString& Speaker = FString(), const FString& Book = FString());
	FAshQuestMark Mark(const FString& Quest, const FFrom& From, bool bFinished);
	bool Locate(const ash::quest::Goal& Goal, const FFrom& From, FAshQuestSpot& Out) const;
	FString LabelOf(const ash::quest::Goal& Goal) const;
	FString Title(const FString& Quest) const;
	bool FinishedInJournal(const FString& Quest, int32 Index) const;
	TSet<FString> Closed();  // IDs that are done, by the journal or our rules
	TSet<FString> OverTitles(const TSet<FString>& Ours);
	TArray<FString> NewestFirst() const;
	std::string PlayerCell();

	std::shared_ptr<ash::quest::TargetFiles> Files;
	std::shared_ptr<ash::quest::Targets> Places;
	TSet<FString> EndingTitles, EndingIds;  // that the game's own journal can end
	mutable TMap<FString, FString> TitleOf;
	TSet<FString> OverNow;
	uint64 OverFrame = 0;
	std::string CellNow;
	uint64 CellFrame = 0;
};
