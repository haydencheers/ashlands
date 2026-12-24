#include "AshImportCommandlet.h"

#include "AshImporter.h"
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
	// -Masters: our own master materials (no original data) into /Game/Ashlands/Materials, which is committed.
	// The game builds every original material as a dynamic instance of these (docs/architecture.md §3.1).
	if (FParse::Param(*Params, TEXT("Masters")))
	{
		bool bOk = true;
		auto Save = [&](UPackage* Package, UObject* Asset) {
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
		Save(ArrayPackage, DefaultArray);
		Save(IndexPackage, DefaultIndex);
		{
			UPackage* P = NewPackage(TEXT("M_AshWater"));
			Save(P, AshMaterials::Build(P, FName(TEXT("M_AshWater")), AshMaterials::EKind::Water));
		}
		{
			UPackage* P = NewPackage(TEXT("M_AshTerrain"));
			Save(P, AshMaterials::Build(P, FName(TEXT("M_AshTerrain")), AshMaterials::EKind::Terrain, DefaultArray, DefaultIndex));
		}
		for (const auto& [Name, Kind] : {TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshMeshOpaque"), AshMaterials::EKind::Opaque},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshMeshMasked"), AshMaterials::EKind::Masked},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshMeshTranslucent"), AshMaterials::EKind::Translucent},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshDistantLand"), AshMaterials::EKind::DistantLand},
				 TPair<const TCHAR*, AshMaterials::EKind>{TEXT("M_AshPrecipitation"), AshMaterials::EKind::Precipitation}})
		{
			const FString PackageName = FString(TEXT("/Game/Ashlands/Materials/")) + Name;
			UPackage* Package = CreatePackage(*PackageName);
			Package->MarkAsFullyLoaded();
			UMaterial* M = AshMaterials::Build(Package, FName(Name), Kind);
			FSavePackageArgs Args;
			Args.TopLevelFlags = RF_Public | RF_Standalone;
			Args.Error = GError;
			const FString File = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
			bOk &= UPackage::SavePackage(Package, M, *File, Args);
			UE_LOG(LogAshImportCommandlet, Display, TEXT("Master material %s"), *File);
		}
		return bOk ? 0 : 1;  // a run of its own: it needs no game data
	}
	FAshImporter Importer;
	FString Error;
	if (!Importer.Initialize(FAshImportSettings::FromCommandLine(*Params), Error))
	{
		UE_LOG(LogAshImportCommandlet, Error, TEXT("%s"), *Error);
		return 1;
	}

	bool bDidSomething = false;
	FString Value;
	if (FParse::Value(*Params, TEXT("Mesh="), Value))
	{
		bDidSomething = true;
		if (!Importer.ImportStaticMesh(TCHAR_TO_UTF8(*Value)))
			UE_LOG(LogAshImportCommandlet, Warning, TEXT("Mesh %s produced no static mesh"), *Value);
	}
	if (FParse::Value(*Params, TEXT("Interior="), Value, /*bShouldStopOnSeparator*/ false))
	{
		bDidSomething = true;
		Importer.ImportInterior(Value);
	}
	// -World=minX,minY,maxX,maxY: the streamed world (one level per cell), optionally -WithInteriors.
	const bool bWorld = FParse::Value(*Params, TEXT("World="), Value, false);
	if (bWorld || FParse::Value(*Params, TEXT("Exterior="), Value, /*bShouldStopOnSeparator*/ false))
	{
		TArray<FString> Parts;
		Value.ParseIntoArray(Parts, TEXT(","));
		if (Parts.Num() != 4)
		{
			UE_LOG(LogAshImportCommandlet, Error, TEXT("-Exterior=minX,minY,maxX,maxY or -World=minX,minY,maxX,maxY"));
			return 1;
		}
		bDidSomething = true;
		const int32 X0 = FCString::Atoi(*Parts[0]), Y0 = FCString::Atoi(*Parts[1]), X1 = FCString::Atoi(*Parts[2]), Y1 = FCString::Atoi(*Parts[3]);
		// -NoCells: only the persistent level (sky, sea, distant land, streamer), keeping the cell levels.
		if (bWorld) Importer.ImportWorld(X0, Y0, X1, Y1, !FParse::Param(*Params, TEXT("NoCells")));
		else Importer.ImportExterior(X0, Y0, X1, Y1);
		// -WithInteriors[=depth]: also every interior its doors lead to (default depth 3: house, cellar, beyond).
		FString DepthText;
		const bool bWith = FParse::Param(*Params, TEXT("WithInteriors")) || FParse::Value(*Params, TEXT("WithInteriors="), DepthText);
		if (bWith)
		{
			const int32 Depth = DepthText.IsEmpty() ? 3 : FCString::Atoi(*DepthText);
			const TArray<FString> Cells = Importer.DoorDestinations(FCString::Atoi(*Parts[0]), FCString::Atoi(*Parts[1]), FCString::Atoi(*Parts[2]), FCString::Atoi(*Parts[3]), Depth);
			UE_LOG(LogAshImportCommandlet, Display, TEXT("Importing %d interiors reachable through doors"), Cells.Num());
			// Saved in batches: a whole-world import reaches a few thousand interiors.
			int32 Done = 0;
			for (const FString& Cell : Cells)
			{
				Importer.ImportInterior(Cell);
				if (++Done % 32 == 0)
				{
					Importer.SaveAll();
					UE_LOG(LogAshImportCommandlet, Display, TEXT("Interiors: %d of %d"), Done, Cells.Num());
				}
			}
		}
	}
	// -Items: every weapon model as a static mesh (the equipped weapon in hand).
	if (FParse::Param(*Params, TEXT("Items")))
	{
		bDidSomething = true;
		Importer.ImportItemMeshes();
	}
	// -Voices: every voice file named by dialogue and scripts (AshVoice.h).
	if (FParse::Param(*Params, TEXT("Voices")))
	{
		bDidSomething = true;
		Importer.ImportVoices();
	}
	if (!bDidSomething)
	{
		UE_LOG(LogAshImportCommandlet, Error, TEXT("Nothing to do: pass -World=, -Exterior=, -Interior=, -Mesh=, -Items or -Voices"));
		return 1;
	}
	const bool bSaved = Importer.SaveAll();
	UE_LOG(LogAshImportCommandlet, Display, TEXT("Done: %s"), *Importer.GetStats().ToString());
	return bSaved ? 0 : 1;
}
