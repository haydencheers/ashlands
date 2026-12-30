// Water by region (docs/packs-and-mods.md, "Water"): an art pack says how the water of a region looks; the material needs to know where that is.
// A small picture of the world tells it, one point for each land cell, so the look changes over the width of a cell (108 m).
#include "AshAssets.h"

#include "AshUnits.h"
#include "AshSky.h"
#include "AshWorld.h"
#include "Engine/Texture2D.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ash/esm/WorldRecords.h"
#include "ash/pack/Pack.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshWater, Log, All);

void UAshAssetSubsystem::MapWater(UWorld* World)
{
	WaterKinds.Reset();
	WaterSeen.Reset();
	if (!Water) return;
	Water->SetScalarParameterValue(TEXT("WaterMapOn"), 0.f);  // rooms, and packs without water of their own
	if (!World || !bPacksOn || !Packs) return;
	TActorIterator<AAshWorldStreamer> It(World);
	const AAshWorldStreamer* Land = It ? *It : nullptr;
	if (!Land || !Land->Sky || Land->CellRegions.IsEmpty()) return;

	TArray<const ash::pack::PackWater*> Kinds;
	TArray<int32> KindOf;  // of each region
	for (const FAshRegionWeather& R : Land->Sky->Regions)
	{
		const ash::pack::PackWater* W = Packs->water(std::string(TCHAR_TO_UTF8(*R.Id)));
		if (W && !Kinds.Contains(W) && Kinds.Num() == 4)
		{
			UE_LOG(LogAshWater, Warning, TEXT("Only four kinds of water at once: %s keeps the game's own"), *R.Name);
			W = nullptr;
		}
		KindOf.Add(W ? Kinds.AddUnique(W) : INDEX_NONE);
	}
	if (Kinds.IsEmpty()) return;

	FIntPoint Least(MAX_int32, MAX_int32), Most(MIN_int32, MIN_int32);
	for (const auto& [Cell, Region] : Land->CellRegions) { Least = Least.ComponentMin(Cell); Most = Most.ComponentMax(Cell); }
	Least -= FIntPoint(1, 1);  // a rim of the game's own, which goes on for ever outside
	Most += FIntPoint(1, 1);
	WaterMapSize = Most - Least + FIntPoint(1, 1);
	WaterKinds.Init(FColor(0, 0, 0, 0), WaterMapSize.X * WaterMapSize.Y);
	int32 Cells = 0;
	for (const auto& [Cell, Region] : Land->CellRegions)
	{
		const int32 K = KindOf.IsValidIndex(Region) ? KindOf[Region] : INDEX_NONE;
		if (K == INDEX_NONE) continue;
		FColor& C = WaterKinds[(Cell.Y - Least.Y) * WaterMapSize.X + Cell.X - Least.X];
		(K == 0 ? C.R : K == 1 ? C.G : K == 2 ? C.B : C.A) = 255;
		++Cells;
	}
	// World to picture: the south-west corner of the first cell, and how much of the picture one centimetre is. North is -Y here.
	const float Side = ash::esm::kCellSize * AshConvert::DefaultUnitScale;
	WaterMapPlace = FLinearColor(Least.X * Side, -Least.Y * Side, 1.f / (Side * WaterMapSize.X), -1.f / (Side * WaterMapSize.Y));

	WaterMap = UTexture2D::CreateTransient(WaterMapSize.X, WaterMapSize.Y, PF_B8G8R8A8);
	WaterMap->SRGB = false;
	WaterMap->Filter = TF_Bilinear;
	WaterMap->AddressX = WaterMap->AddressY = TA_Clamp;
	if (FTexture2DMipMap& Mip = WaterMap->GetPlatformData()->Mips[0]; void* To = Mip.BulkData.Lock(LOCK_READ_WRITE))
	{
		FMemory::Memcpy(To, WaterKinds.GetData(), WaterKinds.Num() * sizeof(FColor));
		Mip.BulkData.Unlock();
	}
	WaterMap->UpdateResource();
	Water->SetTextureParameterValue(TEXT("WaterMap"), WaterMap);
	Water->SetVectorParameterValue(TEXT("WaterMapPlace"), WaterMapPlace);
	for (int32 I = 0; I < Kinds.Num(); ++I)
	{
		const ash::pack::PackWater& W = *Kinds[I];
		const FLinearColor Dim(W.absorption[0], W.absorption[1], W.absorption[2], W.roughness), Glow(W.scattering[0], W.scattering[1], W.scattering[2], W.swell);
		Water->SetVectorParameterValue(*FString::Printf(TEXT("WaterDim%d"), I), Dim);
		Water->SetVectorParameterValue(*FString::Printf(TEXT("WaterGlow%d"), I), Glow);
		// From within: the colour of what is scattered before it is lost. Thickness by green, where the game's own is 0.00216.
		FLinearColor Seen(Glow.R / FMath::Max(Glow.R + Dim.R, 1e-6f), Glow.G / FMath::Max(Glow.G + Dim.G, 1e-6f), Glow.B / FMath::Max(Glow.B + Dim.B, 1e-6f));
		Seen *= 1.f / FMath::Max(Seen.GetMax(), 1e-6f);
		Seen.A = 1.f;
		WaterSeen.Emplace(Seen, FMath::Clamp((Glow.G + Dim.G) / 0.00216f, 0.5f, 4.f));
	}
	Water->SetScalarParameterValue(TEXT("WaterMapOn"), 1.f);
	UE_LOG(LogAshWater, Display, TEXT("Water of art packs: %d kinds in %d cells"), Kinds.Num(), Cells);
}

float UAshAssetSubsystem::PackWaterAt(const FVector& At, FLinearColor& Colour, float& Thick) const
{
	Colour = FLinearColor::Black;
	Thick = 1.f;
	if (WaterKinds.IsEmpty()) return 0.f;
	// As the graphics card reads the picture between its points.
	const float X = float(At.X - WaterMapPlace.R) * WaterMapPlace.B * WaterMapSize.X - 0.5f, Y = float(At.Y - WaterMapPlace.G) * WaterMapPlace.A * WaterMapSize.Y - 0.5f;
	const int32 X0 = FMath::FloorToInt(X), Y0 = FMath::FloorToInt(Y);
	float Of[4] = {0.f, 0.f, 0.f, 0.f};
	for (int32 K = 0; K < 4; ++K)
	{
		const int32 I = X0 + (K & 1), J = Y0 + (K >> 1);
		const FColor& C = WaterKinds[FMath::Clamp(J, 0, WaterMapSize.Y - 1) * WaterMapSize.X + FMath::Clamp(I, 0, WaterMapSize.X - 1)];
		const float Share = (K & 1 ? X - X0 : 1.f - (X - X0)) * (K >> 1 ? Y - Y0 : 1.f - (Y - Y0)) / 255.f;
		Of[0] += C.R * Share; Of[1] += C.G * Share; Of[2] += C.B * Share; Of[3] += C.A * Share;
	}
	float Sum = 0.f, Times = 0.f;
	for (int32 K = 0; K < WaterSeen.Num(); ++K) { Sum += Of[K]; Colour += WaterSeen[K].Key * Of[K]; Times += WaterSeen[K].Value * Of[K]; }
	if (Sum <= 0.f) return 0.f;
	Colour *= 1.f / Sum;
	Thick = Times / Sum;
	return FMath::Min(Sum, 1.f);
}
