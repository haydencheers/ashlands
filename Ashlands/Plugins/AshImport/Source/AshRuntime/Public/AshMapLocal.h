// The local map (B-052): the plan of the place the player is in, from above. Indoors it keeps the rooms that have been
// seen, storey by storey; outdoors the land that has been walked. It marks doors with where they lead, and carries the
// player's own notes. AshMap.cpp shows it; what is remembered lies in UAshReferenceState and in the save.
#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"
#include "UObject/StrongObjectPtr.h"

class UTexture2D;
class UTextureRenderTarget2D;
class UWorld;
class APawn;

// 16 x 16 squares of a plan, a bit for each that has been seen.
struct FAshPlanTile
{
	uint64 Rows[4] = {0, 0, 0, 0};
	bool Has(int32 X, int32 Y) const { return (Rows[Y >> 2] >> ((Y & 3) * 16 + X)) & 1; }
	void Add(int32 X, int32 Y) { Rows[Y >> 2] |= uint64(1) << ((Y & 3) * 16 + X); }
	friend FArchive& operator<<(FArchive& A, FAshPlanTile& T) { return A << T.Rows[0] << T.Rows[1] << T.Rows[2] << T.Rows[3]; }
};

// What has been seen of one interior: by tile (x, y) and storey (z).
struct FAshPlan
{
	static constexpr float kSquare = 128.f;               // a side, in original units
	static constexpr int32 kAcross = 16;                  // squares to a tile's side
	static constexpr float kTile = kSquare * kAcross;
	static constexpr float kStorey = 96.f;                // the height of a storey: thin, so that stairs and caves show well

	TMap<FIntVector, FAshPlanTile> Tiles;

	static int32 StoreyOf(double FeetZ) { return FMath::FloorToInt32((FeetZ + 8.0) / kStorey); }  // floors lie at round heights, feet a hair above or below
	static FIntPoint SquareOf(const FVector2D& At) { return {FMath::FloorToInt32(At.X / kSquare), FMath::FloorToInt32(At.Y / kSquare)}; }
	void Add(FIntPoint Square, int32 Storey);
	bool Has(FIntPoint Square, int32 Storey) const;
	// The storey nearest to that one on which the square has been seen; false if on none.
	bool Nearest(FIntPoint Square, int32 To, int32& Storey) const;
	// The next storey that holds anything, well above (Way 1) or below (-1); the same one if there is none.
	int32 Next(int32 From, int32 Way) const;
	friend FArchive& operator<<(FArchive& A, FAshPlan& P) { return A << P.Tiles; }
};

// A note of the player's own.
struct FAshMapNote
{
	FString Cell;                          // an interior, lower case; empty outdoors
	FVector At = FVector::ZeroVector;      // original units
	FString Text;
	friend FArchive& operator<<(FArchive& A, FAshMapNote& N) { return A << N.Cell << N.At << N.Text; }
};

// A door to another place.
struct FAshPlanDoor
{
	FVector At = FVector::ZeroVector;  // original units
	FString To;
};

// The pictures of the plan, taken from the place as it stands: a tile and storey each, a few a frame while the map is open.
class FAshPlanPictures
{
public:
	static constexpr int32 kSide = 512;
	static constexpr int32 kMost = 96;
	FAshPlanPictures();
	~FAshPlanPictures();
	const FSlateBrush* Find(const FIntVector& Tile) const;
	// Takes what is wanted and not there, the first first.
	void Tick(UWorld* W, const APawn* Pawn, const TArray<FIntVector>& Wanted, bool bOutside);


private:
	struct FPicture
	{
		TStrongObjectPtr<UTexture2D> Texture;
		TSharedPtr<FSlateBrush> Brush;
		uint64 Used = 0;
	};
	TMap<FIntVector, FPicture> Taken;
	TStrongObjectPtr<UTextureRenderTarget2D> Target;  // each is taken here
};

namespace AshPlan
{
// Indoors: adds what can be seen from where the player stands, as far as walls and shut doors let through.
void Look(const APawn* Pawn, FAshPlan& Plan);
// How far from there the farthest seen square is, along x or y.
double Reach(const FAshPlan& Plan, const FVector2D& From);
// The doors of the loaded place that lead elsewhere.
TArray<FAshPlanDoor> Doors(const UWorld* W);
// Whether a door has been seen: it stands in a wall, so a square beside it will do.
bool DoorSeen(const FAshPlan& Plan, const FVector& At);
}
