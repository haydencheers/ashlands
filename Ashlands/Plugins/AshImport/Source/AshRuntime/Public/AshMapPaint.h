// The world map's picture, painted from the player's own files in the background (ash/map/Painter.h): one picture of
// the whole world, nearest the player first, and finer ones of the cells looked at from close by.
#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"
#include "UObject/StrongObjectPtr.h"

class UGameInstance;
class UTexture2D;
namespace ash::esm { struct PlacedRef; }

// A cell the map would like to show finer, and how fine (pixels a side).
struct FAshMapWant
{
	FIntPoint Cell;
	int32 Side = 0;
};

class FAshMapPaint
{
public:

	FAshMapPaint();
	~FAshMapPaint();

	// Plain is what to show until a cell is painted: kPlain x kPlain pixels for each, north up.
	static constexpr int32 kPlain = 32;
	bool Start(const UGameInstance* GI, FIntPoint MinCell, FIntPoint MaxCell, const TArray<FColor>& Plain);
	// The map opens: paints what is not painted yet, from there outwards, and again what has come or gone since.
	// Only cells of which something has been seen: the rest is dark, and in a world of several mods it is most of the work.
	void Open(const UGameInstance* GI, FIntPoint From, TFunctionRef<bool(FIntPoint)> IsSeen);
	void Tick(const TArray<FAshMapWant>& Wanted, bool bOpen);
	void Stop();

	const FSlateBrush* World() const { return Brush.Get(); }
	const FSlateBrush* Close(FIntPoint Cell) const;
	// The land of a cell alone, without what stands on it (for AshMapTown.h): the best there is, how fine that is, and a finer one ordered.
	UTexture2D* Bare(FIntPoint Cell, int32 Side, int32& Has);
	void DropBare() { Bares.Reset(); }
	void DropBare(FIntPoint Cell) { Bares.Remove(Cell); AskedBare.Remove(Cell); }
	int32 CloseRound = 0;  // another number whenever a close-up came or went
	int32 Changes = 0;  // times something had come or gone since the map was last open
	int32 Left() const;             // cells of the world still to paint
	int32 CloseCount() const { return Tiles.Num(); }
	bool LeftOut(const ash::esm::PlacedRef* Ref) const { return Gone.Contains(Ref); }

private:
	int32 WorldSide = 64;  // pixels a side for a cell on the picture of the whole world; half of it in a world larger than the original's
	struct FShared;
	struct FTile
	{
		TStrongObjectPtr<UTexture2D> Texture;
		TSharedPtr<FSlateBrush> Brush;
		int32 Side = 0;
		double Used = 0.0;
	};
	struct FScripted { const ash::esm::PlacedRef* Ref; FIntPoint Cell; FString Key; bool bHides; };
	void Work();

	TSharedPtr<FShared, ESPMode::ThreadSafe> Shared;
	TStrongObjectPtr<UTexture2D> Texture;
	TSharedPtr<FSlateBrush> Brush;
	FIntPoint Min = FIntPoint::ZeroValue, Max = FIntPoint::ZeroValue;
	TMap<FIntPoint, FTile> Tiles;
	TMap<FIntPoint, FTile> Bares;
	TMap<FIntPoint, int32> AskedBare;
	TMap<FIntPoint, int32> Asked;     // close-ups on their way
	TSet<FIntPoint> Ordered;          // cells of the world's picture painted or to be painted
	TArray<FScripted> Scripted;       // outdoor things a script may take away
	TSet<const ash::esm::PlacedRef*> Gone;
	bool bOpened = false, bLooking = false;
};
