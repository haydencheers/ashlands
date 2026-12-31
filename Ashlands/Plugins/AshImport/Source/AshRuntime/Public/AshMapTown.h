// The world map from close by, in three dimensions: the ground as the map paints it, with the game's own buildings,
// rocks and trees standing on it. A small world of its own, photographed from the map's viewpoint and only when that
// moves or something is added; the flat map (AshMapPaint.h) is under it and stays where there is nothing here.
#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"
#include "UObject/GCObject.h"

class FAshMapPaint;
class FPreviewScene;
class UGameInstance;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class USceneCaptureComponent2D;
class UStaticMesh;
class UTextureRenderTarget2D;

// Land nobody has seen yet is a dark shape (D116).
inline FColor AshMapShade(float Seen)
{
	const float S = FMath::SmoothStep(0.f, 1.f, Seen);
	return FColor(uint8(FMath::Lerp(20.f, 255.f, S)), uint8(FMath::Lerp(23.f, 255.f, S)), uint8(FMath::Lerp(28.f, 255.f, S)));
}

class FAshMapTown : public FGCObject
{
public:
	static constexpr double kFrom = 260.0, kFull = 150.0;  // map distance at which it begins to show, and shows fully
	static constexpr double kAhead = 1200.0;  // and at which it is made ready

	FAshMapTown(const UGameInstance* InGI, FAshMapPaint& InPaint, FIntPoint InMinCell, FIntPoint InMaxCell);
	virtual ~FAshMapTown() override;

	struct FView { FVector2D Centre, Size; double Distance = 0, Yaw = 0, Pitch = 0; };  // as SAshMapWindow has them; Size in dots of the screen
	void Tick(const FView& View, float Delta);
	void Look();  // the map has been opened: what has been explored or changed since is made anew
	bool IsUp() const { return bUp; }
	bool IsLarge() const { return Cells.Num() > 160; }
	TFunction<float(FVector2D)> Seen;  // original units; 0 to 1
	const FSlateBrush* Picture() const { return Shown > 0.f ? &Brush : nullptr; }
	int32 Things() const { return Placed; }
	int32 CellsReady() const { return Ready; }

	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override { return TEXT("FAshMapTown"); }

private:
	struct FCell { bool bThings = false; int32 Ground = 0; uint32 Look = 0; };  // Ground: how fine its picture is; Look: how it was explored then
	uint32 LookOf(FIntPoint Cell, float& Share, float* Most = nullptr) const;  // Share of it that has been seen; Most: where most is known of it
	TSet<const void*> Standing;  // things that are there already: each comes when its own place has been seen, not the whole cell
	bool AddThings(FIntPoint Cell, double Until);  // false: not all yet
	void AddGround(FIntPoint Cell, UTexture2D* Picture);
	void Photograph(const FView& View);

	const UGameInstance* GI;
	FAshMapPaint& Paint;
	FIntPoint Min, Max;
	TUniquePtr<FPreviewScene> Scene;
	TObjectPtr<USceneCaptureComponent2D> Camera;
	TObjectPtr<UTextureRenderTarget2D> Target;
	TObjectPtr<UMaterialInstanceDynamic> Over;
	// By quarters of eight by eight cells: one far from where one looks is taken down again.
	struct FQuarter { TMap<TObjectPtr<UStaticMesh>, TObjectPtr<UInstancedStaticMeshComponent>> Models; TArray<const void*> Things; };
	TMap<FIntPoint, FQuarter> Quarters;
	static FIntPoint QuarterOf(FIntPoint Cell) { return FIntPoint(FMath::FloorToInt32(Cell.X / 8.0), FMath::FloorToInt32(Cell.Y / 8.0)); }
	void Leave(FIntPoint Mid);
	FIntPoint LastMid = FIntPoint(MAX_int32, MAX_int32);
	TMap<FIntPoint, FCell> Cells;
	TMap<FIntPoint, TObjectPtr<UStaticMeshComponent>> Grounds;
	int32 Next = 0;            // the thing to go on with in the cell under way
	FIntPoint Under = FIntPoint(MAX_int32, MAX_int32);
	TMap<UStaticMesh*, TArray<FTransform>> Waiting;
	int32 Placed = 0, Ready = 0, Pictures = 0;
	bool bUp = false;
	double Opened = 0.0;
	double Worked = 0.0, Longest = 0.0;
	float Shown = 0.f;
	double Changed = 0.0, Taken = 0.0;
	FView Last, Before;
	double MovedAt = 0.0, Laid = 0.0;
	FSlateBrush Brush;
};
