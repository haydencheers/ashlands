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

class FAshMapTown : public FGCObject
{
public:
	static constexpr double kFrom = 260.0, kFull = 150.0;  // map distance at which it begins to show, and shows fully

	FAshMapTown(const UGameInstance* InGI, FAshMapPaint& InPaint, FIntPoint InMinCell, FIntPoint InMaxCell);
	virtual ~FAshMapTown() override;

	struct FView { FVector2D Centre, Size; double Distance = 0, Yaw = 0, Pitch = 0; };  // as SAshMapWindow has them; Size in dots of the screen
	void Tick(const FView& View, float Delta);
	const FSlateBrush* Picture() const { return Shown > 0.f ? &Brush : nullptr; }
	int32 Things() const { return Placed; }
	int32 CellsReady() const { return Ready; }

	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override { return TEXT("FAshMapTown"); }

private:
	struct FCell { bool bThings = false; int32 Ground = 0; };  // Ground: how fine its picture is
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
	TMap<TObjectPtr<UStaticMesh>, TObjectPtr<UInstancedStaticMeshComponent>> Models;
	TMap<FIntPoint, FCell> Cells;
	TMap<FIntPoint, TObjectPtr<UStaticMeshComponent>> Grounds;
	int32 Next = 0;            // the thing to go on with in the cell under way
	FIntPoint Under = FIntPoint(MAX_int32, MAX_int32);
	TMap<UStaticMesh*, TArray<FTransform>> Waiting;
	int32 Placed = 0, Ready = 0, Pictures = 0;
	double Worked = 0.0, Longest = 0.0;
	float Shown = 0.f;
	double Changed = 0.0, Taken = 0.0;
	FView Last;
	FSlateBrush Brush;
};
