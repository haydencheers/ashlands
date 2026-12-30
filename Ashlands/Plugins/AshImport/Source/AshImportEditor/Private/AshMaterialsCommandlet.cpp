#include "AshMaterialsCommandlet.h"

#include "AshMaterials.h"
#include "Interfaces/ITargetPlatform.h"
#include "Interfaces/ITargetPlatformManagerModule.h"
#include "MaterialShared.h"
#include "Materials/Material.h"
#include "ShaderCompiler.h"
#include "Engine/Texture2D.h"
#include "Engine/Texture2DArray.h"
#include "Engine/VolumeTexture.h"
#include "Math/RandomStream.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshMaterialsCommandlet, Log, All);

UAshMaterialsCommandlet::UAshMaterialsCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

// Compiles a material as a build for Windows would, which needs no graphics card, and says what the shader compiler had against it.
static bool CheckShaders(UMaterial* M)
{
	ITargetPlatform* Windows = GetTargetPlatformManagerRef().FindTargetPlatform(TEXT("Windows"));
	if (!Windows) { UE_LOG(LogAshMaterialsCommandlet, Error, TEXT("No platform to compile for")); return false; }
	const double T0 = FPlatformTime::Seconds();
	M->BeginCacheForCookedPlatformData(Windows);
	while (!M->IsCachedCookedPlatformDataLoaded(Windows)) { GShaderCompilingManager->ProcessAsyncResults(false, false); FPlatformProcess::Sleep(0.02f); }
	bool bGood = true;
	for (const auto Platform : {SP_PCD3D_SM6, SP_PCD3D_SM5})
		if (const FMaterialResource* R = M->GetMaterialResource(Platform))
			for (const FString& E : R->GetCompileErrors()) { bGood = false; UE_LOG(LogAshMaterialsCommandlet, Error, TEXT("%s: %s"), *M->GetName(), *E); }
	UE_LOG(LogAshMaterialsCommandlet, Display, TEXT("%s: shaders compiled in %.0f s%s"), *M->GetName(), FPlatformTime::Seconds() - T0, bGood ? TEXT("") : TEXT(", with errors"));
	M->ClearAllCachedCookedPlatformData();
	return bGood;
}

int32 UAshMaterialsCommandlet::Main(const FString& Params)
{
	// -Check=A+B: only tries whether these compile.
	if (FString Checked; FParse::Value(*Params, TEXT("Check="), Checked))
	{
		TArray<FString> Names;
		Checked.ParseIntoArray(Names, TEXT("+"));
		bool bGood = true;
		for (const FString& N : Names)
		{
			UMaterial* M = LoadObject<UMaterial>(nullptr, *FString::Printf(TEXT("/Game/Ashlands/Materials/%s.%s"), *N, *N));
			bGood &= M && CheckShaders(M);
		}
		return bGood ? 0 : 1;
	}
	// The one thing this does: our own master materials (no original data) into /Game/Ashlands/Materials, which is committed.
	// The game builds every original material as a dynamic instance of these (docs/architecture.md §3.1).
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
			UE_LOG(LogAshMaterialsCommandlet, Display, TEXT("Master asset %s"), *File);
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
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshPackTerrain"), AshMaterials::EKind::PackTerrain},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshLayerOpaque"), AshMaterials::EKind::LayerOpaque},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshLayerMasked"), AshMaterials::EKind::LayerMasked},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshLayerTranslucent"), AshMaterials::EKind::LayerTranslucent},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshMoveOpaque"), AshMaterials::EKind::MoveOpaque},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshMoveMasked"), AshMaterials::EKind::MoveMasked},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshMoveTranslucent"), AshMaterials::EKind::MoveTranslucent},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshMovePackOpaque"), AshMaterials::EKind::MovePackOpaque},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshMovePackMasked"), AshMaterials::EKind::MovePackMasked},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshMovePackTranslucent"), AshMaterials::EKind::MovePackTranslucent},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshSplash"), AshMaterials::EKind::Splash},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshGrass"), AshMaterials::EKind::Grass},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshGrassCut"), AshMaterials::EKind::GrassCut}})
		{
			UPackage* P = NewPackage(Name);
			Save(P, AshMaterials::Build(P, FName(Name), Kind, DefaultArray, DefaultIndex, LinearArray));
		}
		// Swirls for fire: smooth noise of three sizes, the same on opposite sides so that it repeats without a seam.
		UPackage* NoisePackage = NewPackage(TEXT("T_AshSwirl"));
		UVolumeTexture* Swirl = NewObject<UVolumeTexture>(NoisePackage, TEXT("T_AshSwirl"), RF_Public | RF_Standalone);
		{
			constexpr int32 Side = 32;
			FRandomStream Dice(20261228);
			TArray<uint8> Bytes;
			Bytes.Init(255, Side * Side * Side * 4);
			for (int32 Channel = 0; Channel < 3; ++Channel)
			{
				const int32 Cells = 4 << Channel;
				TArray<float> Points;
				for (int32 I = 0; I < Cells * Cells * Cells; ++I) Points.Add(Dice.FRand());
				const auto Point = [&](int32 X, int32 Y, int32 Z) { return Points[((Z % Cells) * Cells + Y % Cells) * Cells + X % Cells]; };
				for (int32 Z = 0; Z < Side; ++Z)
					for (int32 Y = 0; Y < Side; ++Y)
						for (int32 X = 0; X < Side; ++X)
						{
							const FVector3f P = FVector3f(X, Y, Z) * float(Cells) / float(Side);
							const FIntVector I(int32(P.X), int32(P.Y), int32(P.Z));
							const auto Ease = [](float T) { return T * T * (3.f - 2.f * T); };
							const float U = Ease(P.X - I.X), V = Ease(P.Y - I.Y), W = Ease(P.Z - I.Z);
							float Rows[2];
							for (int32 K = 0; K < 2; ++K)
								Rows[K] = FMath::Lerp(FMath::Lerp(Point(I.X, I.Y, I.Z + K), Point(I.X + 1, I.Y, I.Z + K), U), FMath::Lerp(Point(I.X, I.Y + 1, I.Z + K), Point(I.X + 1, I.Y + 1, I.Z + K), U), V);
							Bytes[((Z * Side + Y) * Side + X) * 4 + 2 - Channel] = uint8(FMath::Clamp(FMath::Lerp(Rows[0], Rows[1], W) * 255.f, 0.f, 255.f));
						}
			}
			Swirl->Source.Init(Side, Side, Side, 1, TSF_BGRA8, Bytes.GetData());
			Swirl->SRGB = false;
			Swirl->CompressionSettings = TC_VectorDisplacementmap;
			Swirl->MipGenSettings = TMGS_NoMipmaps;
			Swirl->PostEditChange();
		}
		Save(NoisePackage, Swirl);
		for (const auto& [Name, Kind] : {TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshSkyfall"), AshMaterials::EKind::Fall}, TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshDust"), AshMaterials::EKind::Dust},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshGround"), AshMaterials::EKind::Cover}, TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshGroundWet"), AshMaterials::EKind::Shine}, TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshPuddle"), AshMaterials::EKind::Puddle},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshSpell"), AshMaterials::EKind::Spell}, TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshSpellMist"), AshMaterials::EKind::SpellMist},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshSpellShell"), AshMaterials::EKind::SpellShell}, TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshGlow"), AshMaterials::EKind::Glow}, TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshMeshAdds"), AshMaterials::EKind::Adds},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshVeil"), AshMaterials::EKind::Veil}})
		{
			UPackage* P = NewPackage(Name);
			Save(P, AshMaterials::Build(P, FName(Name), Kind, Swirl));
		}
		{
			UPackage* P = NewPackage(TEXT("M_AshBlaze"));
			Save(P, AshMaterials::Build(P, FName(TEXT("M_AshBlaze")), AshMaterials::EKind::Blaze, Swirl));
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
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshPrecipitation"), AshMaterials::EKind::Precipitation},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshSky"), AshMaterials::EKind::Sky}})
		{
			const FString PackageName = FString(TEXT("/Game/Ashlands/Materials/")) + Name;
			UPackage* Package = CreatePackage(*PackageName);
			Package->MarkAsFullyLoaded();
			Save(Package, AshMaterials::Build(Package, FName(Name), Kind));
		}
		return bOk ? 0 : 1;  // a run of its own: it needs no game data
	}
}
