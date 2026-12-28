#include "AshImportCommandlet.h"

#include "AshMaterials.h"
#include "Materials/Material.h"
#include "Engine/Texture2D.h"
#include "Engine/Texture2DArray.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshImportCommandlet, Log, All);

UAshImportCommandlet::UAshImportCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 UAshImportCommandlet::Main(const FString& Params)
{
	// -Masters, the one thing this does: our own master materials (no original data) into /Game/Ashlands/Materials, which is committed.
	// The game builds every original material as a dynamic instance of these (docs/architecture.md §3.1).
	if (FParse::Param(*Params, TEXT("Masters")))
	{
		bool bOk = true;
		// -OnlyMasters=A+B writes just those: the others stay byte for byte.
		FString Listed;
		FParse::Value(*Params, TEXT("OnlyMasters="), Listed);
		TArray<FString> Names;
		Listed.ParseIntoArray(Names, TEXT("+"));
		auto Save = [&](UPackage* Package, UObject* Asset) {
			if (Names.Num() > 0 && !Names.Contains(Asset->GetName())) return;
			FSavePackageArgs Args;
			Args.TopLevelFlags = RF_Public | RF_Standalone;
			Args.Error = GError;
			const FString File = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
			bOk &= UPackage::SavePackage(Package, Asset, *File, Args);
			UE_LOG(LogAshImportCommandlet, Display, TEXT("Master asset %s"), *File);
		};
		auto NewPackage = [](const TCHAR* Name) {
			UPackage* P = CreatePackage(*(FString(TEXT("/Game/Ashlands/Materials/")) + Name));
			P->MarkAsFullyLoaded();
			return P;
		};
		// The terrain master's sampler defaults: one grey slice and an all-zero index, no original data. The game sets
		// the real land textures (built from the player's files) on each cell's instance.
		UPackage* ArrayPackage = NewPackage(TEXT("T_AshLandDefaultArray"));
		UTexture2DArray* DefaultArray = NewObject<UTexture2DArray>(ArrayPackage, TEXT("T_AshLandDefaultArray"), RF_Public | RF_Standalone);
		{
			TArray<uint8> Grey;
			Grey.Init(128, 4 * 4 * 4);
			DefaultArray->Source.Init(4, 4, 1, 1, TSF_BGRA8, Grey.GetData());
			DefaultArray->SRGB = true;
			DefaultArray->PostEditChange();
		}
		UPackage* IndexPackage = NewPackage(TEXT("T_AshLandDefaultIndex"));
		UTexture2D* DefaultIndex = NewObject<UTexture2D>(IndexPackage, TEXT("T_AshLandDefaultIndex"), RF_Public | RF_Standalone);
		{
			TArray<uint8> Zero;
			Zero.SetNumZeroed(18 * 18 * 4);
			DefaultIndex->Source.Init(18, 18, 1, 1, TSF_BGRA8, Zero.GetData());
			DefaultIndex->SRGB = false;
			DefaultIndex->CompressionSettings = TC_VectorDisplacementmap;
			DefaultIndex->MipGenSettings = TMGS_NoMipmaps;
			DefaultIndex->Filter = TF_Nearest;
			DefaultIndex->AddressX = TA_Clamp;
			DefaultIndex->AddressY = TA_Clamp;
			DefaultIndex->PostEditChange();
		}
		UPackage* LinearPackage = NewPackage(TEXT("T_AshLinearDefaultArray"));
		UTexture2DArray* LinearArray = NewObject<UTexture2DArray>(LinearPackage, TEXT("T_AshLinearDefaultArray"), RF_Public | RF_Standalone);
		{
			TArray<uint8> Grey;
			Grey.Init(128, 4 * 4 * 4);
			LinearArray->Source.Init(4, 4, 1, 1, TSF_BGRA8, Grey.GetData());
			LinearArray->SRGB = false;
			LinearArray->PostEditChange();
		}
		Save(LinearPackage, LinearArray);
		Save(ArrayPackage, DefaultArray);
		Save(IndexPackage, DefaultIndex);
		{
			UPackage* P = NewPackage(TEXT("M_AshWater"));
			Save(P, AshMaterials::Build(P, FName(TEXT("M_AshWater")), AshMaterials::EKind::Water));
		}
		for (const auto& [Name, Kind] : {TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshPackOpaque"), AshMaterials::EKind::PackOpaque},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshPackMasked"), AshMaterials::EKind::PackMasked},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshPackFoliage"), AshMaterials::EKind::PackFoliage},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshPackTranslucent"), AshMaterials::EKind::PackTranslucent},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshPackTerrain"), AshMaterials::EKind::PackTerrain}})
		{
			UPackage* P = NewPackage(Name);
			Save(P, AshMaterials::Build(P, FName(Name), Kind, DefaultArray, DefaultIndex, LinearArray));
		}
		if (FParse::Param(*Params, TEXT("PackMasters"))) return bOk ? 0 : 1;  // only these: the others stay byte for byte
		{
			UPackage* P = NewPackage(TEXT("M_AshTerrain"));
			Save(P, AshMaterials::Build(P, FName(TEXT("M_AshTerrain")), AshMaterials::EKind::Terrain, DefaultArray, DefaultIndex));
		}
		for (const auto& [Name, Kind] : {TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshMeshOpaque"), AshMaterials::EKind::Opaque},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshMeshMasked"), AshMaterials::EKind::Masked},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshFoliage"), AshMaterials::EKind::Foliage},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshMeshTranslucent"), AshMaterials::EKind::Translucent},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshFlame"), AshMaterials::EKind::Flame},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshSmoke"), AshMaterials::EKind::Smoke},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshMapOver"), AshMaterials::EKind::MapOver},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshDistantLand"), AshMaterials::EKind::DistantLand},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshPrecipitation"), AshMaterials::EKind::Precipitation}})
		{
			const FString PackageName = FString(TEXT("/Game/Ashlands/Materials/")) + Name;
			UPackage* Package = CreatePackage(*PackageName);
			Package->MarkAsFullyLoaded();
			Save(Package, AshMaterials::Build(Package, FName(Name), Kind));
		}
		return bOk ? 0 : 1;  // a run of its own: it needs no game data
	}
	UE_LOG(LogAshImportCommandlet, Error, TEXT("Nothing to do: pass -Masters"));
	return 1;
}
