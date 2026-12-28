// The compass along the top of the screen and the world map (N): a remaster convenience (I). The map is painted from
// the player's own landscape data. It shows the places the player has been to or been told of (ShowMap); the compass
// also shows unnamed markers for places close by that are not yet known.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "AshMap.generated.h"

class SAshCompass;
class SAshMapWindow;
class UTexture2D;
class UTextureRenderTarget2D;
struct FSlateBrush;
namespace ash::quest { class Targets; }

// A named place, in original-game units (x east, y north).
struct FAshMapPlace
{
	FString Name;
	FVector2D At = FVector2D::ZeroVector;
};

// Where the current quest goes next, as a point in the cell the player is in (or outdoors).
struct FAshQuestMark
{
	bool bValid = false;
	bool bArea = false;  // somewhere to search, not the exact spot
	FVector2D At = FVector2D::ZeroVector;     // in the current cell
	bool bHasOutside = false;
	FVector2D Outside = FVector2D::ZeroVector;  // outdoors, for the map
	FString Label, Quest;
	FString QuestId, Objective;  // the journal ID marked, and what to do in words
};

UCLASS()
class ASHRUNTIME_API UAshMapSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()
public:
	static UAshMapSubsystem* Get(const UObject* WorldContext);

	virtual void Deinitialize() override;
	FString MarkedQuest() const { return Current.bValid ? Current.QuestId : FString(); }
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override { return !IsTemplate(); }
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAshMapSubsystem, STATGROUP_Tickables); }
	virtual UWorld* GetTickableGameObjectWorld() const override;

	bool IsOpen() const { return Window.IsValid(); }
	TArray<FVector2f> EnemyDots() const;  // on the compass: degrees right of ahead, size (tests)
	void Toggle();
	void SetView(float Distance, float Yaw, float Pitch);  // of the open map (tests)
	void ToggleLocal();  // of the open map: the surroundings from above, or the world
	void Close();

	// Quest markers (on unless turned off in the game menu; remembered).
	bool QuestMarkers() const;
	void SetQuestMarkers(bool bOn);
	const FAshQuestMark& QuestMark() const { return Current; }

private:
	bool BuildPlaces();
	void BuildTexture();
	bool IsKnown(const FString& Name) const;
	// Known places: the named ones found or shown, then dungeons entered from outside.
	TArray<FAshMapPlace> KnownPlaces() const;
	void Note(const FString& Mark);
	void UpdateQuest(const FString& Cell, const FVector2D& Here);

	TSharedPtr<ash::quest::Targets> Targets;
	FAshQuestMark Current;

	TArray<FAshMapPlace> Places;  // every named outdoor place
	UPROPERTY() TObjectPtr<UTexture2D> Texture;
	TSharedPtr<FSlateBrush> Brush;
	TArray<float> Relief;  // ground height at each map pixel, in original units (the sea floor below zero)
	FIntPoint MinCell = FIntPoint::ZeroValue, MaxCell = FIntPoint::ZeroValue;

	TSharedPtr<SAshCompass> Compass;
	TWeakObjectPtr<UWorld> CompassWorld;
	TSharedPtr<SAshMapWindow> Window;
	void CaptureLocal(APawn* Pawn);
	UPROPERTY() TObjectPtr<UTextureRenderTarget2D> LocalTarget;
	TSharedPtr<FSlateBrush> LocalBrush;

	// Where the player last stood outdoors, for marking where a dungeon's entrance is.
	FVector2D LastOutside = FVector2D::ZeroVector;
	bool bWasOutside = false, bLastOutsideNamed = false;
	float SinceCheck = 0.f;
};
