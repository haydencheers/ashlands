// The compass along the top of the screen and the world map (N): a remaster convenience (I). The map is painted from
// the player's own landscape data. It shows the places the player has been to or been told of (ShowMap); the compass
// also shows unnamed markers for places close by that are not yet known.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "AshQuests.h"
#include "AshMap.generated.h"

class SAshCompass;
class SAshMapWindow;
class FAshMapPaint;
class FAshMapTown;
class FAshPlanPictures;

// A named place, in original-game units (x east, y north).
struct FAshMapPlace
{
	FString Name;
	FVector2D At = FVector2D::ZeroVector;
};

UCLASS()
class ASHRUNTIME_API UAshMapSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()
public:
	static UAshMapSubsystem* Get(const UObject* WorldContext);

	virtual void Deinitialize() override;
	FString MarkedQuest() const { return Current.IsSet() ? Current.QuestId : FString(); }
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override { return !IsTemplate(); }
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAshMapSubsystem, STATGROUP_Tickables); }
	virtual UWorld* GetTickableGameObjectWorld() const override;

	bool IsOpen() const { return Window.IsValid(); }
	double PlanAway() const;  // how far the map of the surroundings has been moved from the player, original units (tests)
	FString MapWhen() const;  // the date and time on the open map (tests)
	FString QuestAhead() const;  // what the compass says of the quest's mark ahead
	TArray<FVector2f> EnemyDots() const;  // on the compass: degrees right of ahead, size (tests)
	void Toggle();
	void SetView(float Distance, float Yaw, float Pitch);  // of the open map (tests)
	bool ScreenPoint(FVector2D Part, FVector2D& Out) const;  // the map pixel under a part (0-1) of the open map (tests)
	void Zoom(FVector2D Part, float Notches);  // as the wheel does with the cursor there (tests)
	void PickQuest(const FString& Quest);  // on the open map: follow it, or no longer
	void ToggleLocal();  // of the open map: the surroundings from above, or the world
	void Close();

	// Quest markers (on unless turned off in the game menu; remembered).
	bool QuestMarkers() const;
	const FAshQuestMark& QuestMark() const { return Current; }
	bool ClickQuest(const FString& Quest);
	int32 MapQuests() const;  // rows in the open map's list, and which is chosen (tests)
	TArray<FString> PlanQuests() const;            // the quests' marks on the open map of the surroundings (tests)
	bool ClickOnPlan(const FString& Label);        // as a click on one of them (tests)
	double MapLifted(const FString& Name) const;  // how far above the ground a door or a target is shown on the open map (tests)
	FString MapChosen() const;
	int32 MapUnpainted() const;  // cells of the world still to paint; -1 before the map was first opened (tests)
	int32 MapCloseUps() const;   // cells painted finer (tests)
	int32 MapThings() const;     // buildings, rocks and trees standing on the open map (tests)
	int32 MapDoorNames() const;  // houses named on the open map now (tests)
	bool WriteAt(const FVector2D& At);  // as a double click there on the surroundings (original units, tests)
	// The flat map beside a list of journeys; none where the world has no land. Of the stops only what lies on this land is kept.
	TSharedPtr<class SAshTravelMap> TravelMap(TArray<struct FAshStop> Stops, FVector2D Size);
	bool ShowsPlan() const;             // the open map shows the surroundings, and what it has on them (tests)
	int32 PlanStorey() const;
	TArray<FString> PlanDoors() const;
	TArray<FString> PlanNotes() const;
	FString MountsShown() const;  // on the open map, and how many on the compass (tests)

private:
	bool BuildPlaces();
	void BuildTexture();
	bool IsKnown(const FString& Name) const;
	// Known places: the named ones found or shown, then dungeons entered from outside.
	TArray<FAshMapPlace> KnownPlaces() const;
	void Note(const FString& Mark);
public:
	void ExploreAll();
	void Explore(const FVector2D& At, float Radius);  // original units
private:
	void BuildClear();
public:
	bool Has3D() const;  // the buildings around the open map's middle stand (tests, measuring)
	float SeenAt(const FVector2D& At) const;  // 0 unexplored to 1 (original units)
private:
	bool IsCellSeen(FIntPoint Cell) const;    // anything of it
	TBitArray<> Alike;    // squares about which all are as clear as they
	int32 ClearRound = 0;
	TArray<float> Clear;  // the same for every square of the map, softened; made when it opens
	void UpdateQuest();
	void FillQuests();  // the open map's list and markers
	FVector2D Pixel(const FVector2D& At) const;

	FAshQuestMark Current;
	// The interior the player is in (lower case, or empty), and where they are or last were outdoors.
	FString QuestCell;
	FVector2D QuestHere = FVector2D::ZeroVector;

	TArray<FAshMapPlace> Places;  // every named outdoor place
	TSharedPtr<FAshMapPaint> Paint;
	TSharedPtr<FAshMapTown> Raised;  // while the map is open and has been looked at from close by
	TArray<float> Relief;  // ground height at each map unit (32 to a cell), in original units (the sea floor below zero)
	FIntPoint MinCell = FIntPoint::ZeroValue, MaxCell = FIntPoint::ZeroValue;

	TSharedPtr<SAshCompass> Compass;
	TWeakObjectPtr<UWorld> CompassWorld;
	TSharedPtr<SAshMapWindow> Window;
	TWeakPtr<class SAshTravelMap> Travel;
	// The surroundings (AshMapLocal.h).
	void OpenLocal(const APawn* Pawn, bool bOutside);
	void WriteNote(FVector At, int32 Of);  // a new note there, or that one
	TSharedPtr<FAshPlanPictures> Pictures;

	// Where the player last stood outdoors, for marking where a dungeon's entrance is.
	FVector2D LastOutside = FVector2D::ZeroVector;
	bool bWasOutside = false, bLastOutsideNamed = false;
	float SinceCheck = 0.f;
};
