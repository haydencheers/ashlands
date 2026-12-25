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
struct FSlateBrush;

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
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override { return !IsTemplate(); }
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAshMapSubsystem, STATGROUP_Tickables); }
	virtual UWorld* GetTickableGameObjectWorld() const override;

	bool IsOpen() const { return Window.IsValid(); }
	void Toggle();
	void Close();

private:
	bool BuildPlaces();
	void BuildTexture();
	bool IsKnown(const FString& Name) const;
	// Known places: the named ones found or shown, then dungeons entered from outside.
	TArray<FAshMapPlace> KnownPlaces() const;
	void Note(const FString& Mark);

	TArray<FAshMapPlace> Places;  // every named outdoor place
	UPROPERTY() TObjectPtr<UTexture2D> Texture;
	TSharedPtr<FSlateBrush> Brush;
	FIntPoint MinCell = FIntPoint::ZeroValue, MaxCell = FIntPoint::ZeroValue;

	TSharedPtr<SAshCompass> Compass;
	TWeakObjectPtr<UWorld> CompassWorld;
	TSharedPtr<SAshMapWindow> Window;

	// Where the player last stood outdoors, for marking where a dungeon's entrance is.
	FVector2D LastOutside = FVector2D::ZeroVector;
	bool bWasOutside = false, bLastOutsideNamed = false;
	float SinceCheck = 0.f;
};
