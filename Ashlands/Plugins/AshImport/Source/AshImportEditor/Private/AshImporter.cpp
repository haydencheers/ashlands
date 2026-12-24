#include "AshImporter.h"

#include "AshConvert.h"
#include "AshMaterials.h"

#include "ash/esm/Actors.h"
#include "ash/esm/WorldRecords.h"
#include "ash/image/Image.h"
#include "ash/nif/NifFile.h"

#include "Animation/SkeletalMeshActor.h"
#include "Animation/Skeleton.h"
#include "Animation/AnimSequence.h"
#include "AshCombatComponent.h"
#include "AshWanderComponent.h"
#include "AshSoundGen.h"
#include "AshDoors.h"
#include "AshSky.h"
#include "AshWorld.h"
#include "AshReference.h"
#include "AshVoice.h"
#include "StaticMeshCompiler.h"
#include "Internationalization/Regex.h"
#include "Misc/PackageName.h"
#pragma push_macro("check")  // DialogueDatabase::check
#undef check
#include "ash/dialogue/Dialogue.h"
#pragma pop_macro("check")
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Components/AudioComponent.h"
#include "Engine/CollisionProfile.h"
#include "Components/CapsuleComponent.h"
#include "AssetImportTask.h"
#include "AssetToolsModule.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundWave.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "BoneWeights.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "ReferenceSkeleton.h"
#include "SkeletalMeshAttributes.h"
#include "StaticToSkeletalMeshConverter.h"
#include "Camera/CameraActor.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PointLight.h"
#include "Engine/SkyLight.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/TextureCube.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Texture2D.h"
#include "Engine/Texture2DArray.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshAttributes.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshImport, Log, All);

// ---------------------------------------------------------------------------------------------
// Helpers

namespace AshConvert
{
FString ToF(const std::string& S)
{
	return FString(UTF8_TO_TCHAR(ash::esm::toUtf8(S).c_str()));
}

FString SafePath(const FString& In)
{
	FString Out;
	Out.Reserve(In.Len());
	for (TCHAR C : In.ToLower())
	{
		if (C == TEXT('\\') || C == TEXT('/')) Out.AppendChar(TEXT('/'));
		else if ((C >= TEXT('a') && C <= TEXT('z')) || (C >= TEXT('0') && C <= TEXT('9')) || C == TEXT('_')) Out.AppendChar(C);
		else Out.AppendChar(TEXT('_'));
	}
	while (Out.StartsWith(TEXT("/"))) Out.RightChopInline(1);
	return Out;
}
}  // namespace AshConvert

using namespace AshConvert;

namespace
{
FString StripExtension(const FString& Path)
{
	int32 Dot;
	return Path.FindLastChar(TEXT('.'), Dot) ? Path.Left(Dot) : Path;
}

FString AssetNameOf(const FString& LongPackageName)
{
	return FPackageName::GetLongPackageAssetName(LongPackageName);
}

// Converts decoded RGBA to the BGRA8 layout FTextureSource expects.
TArray<uint8> ToBGRA(const ash::image::Image& Img)
{
	TArray<uint8> Out;
	Out.SetNumUninitialized(Img.rgba.size());
	for (size_t I = 0; I + 3 < Img.rgba.size(); I += 4)
	{
		Out[I + 0] = Img.rgba[I + 2];
		Out[I + 1] = Img.rgba[I + 1];
		Out[I + 2] = Img.rgba[I + 0];
		Out[I + 3] = Img.rgba[I + 3];
	}
	return Out;
}

// Index textures hold exact slot numbers: uncompressed, linear, nearest-filtered, no mips.
UTexture2D* NewIndexTexture(UPackage* Package, const FString& Name, int32 N, const TArray<uint8>& BGRA)
{
	UTexture2D* Tex = NewObject<UTexture2D>(Package, *Name, RF_Public | RF_Standalone);
	Tex->Source.Init(N, N, 1, 1, TSF_BGRA8, BGRA.GetData());
	Tex->SRGB = false;
	Tex->CompressionSettings = TC_VectorDisplacementmap;
	Tex->MipGenSettings = TMGS_NoMipmaps;
	Tex->Filter = TF_Nearest;
	Tex->AddressX = TA_Clamp;
	Tex->AddressY = TA_Clamp;
	Tex->PostEditChange();
	FAssetRegistryModule::AssetCreated(Tex);
	return Tex;
}

// Light flag bits (LHDT, spec/esm.md §4.2, I).
constexpr uint32 LightNegative = 0x0004;
constexpr uint32 LightOffByDefault = 0x0020;

// NiAlphaProperty flag bits (spec/nif.md §5, I): bit 0 alpha blending, bit 9 alpha test.
constexpr uint16 AlphaBlend = 0x0001;
constexpr uint16 AlphaTest = 0x0200;
}  // namespace

FString FAshImportStats::ToString() const
{
	return FString::Printf(TEXT("textures %d (missing %d), materials %d, meshes %d (empty %d, failed %d, no collision %d), actors %d, lights %d, skipped refs %d, terrain cells %d, skeletal meshes %d, animations %d, sound notifies %d, sounds %d (missing %d), wanderers %d, fighters %d, load doors %d, swinging doors %d, locked doors %d, loop sounds %d, NPCs %d, creatures %d, actor warnings %d, references %d (scripted %d)"),
		Textures, MissingTextures, Materials, Meshes, EmptyMeshes, FailedMeshes, NoCollisionMeshes, Actors, Lights, SkippedRefs, TerrainCells,
		SkeletalMeshes, Animations, SoundNotifies, Sounds, MissingSounds, Wanderers, Fighters, Doors, SwingDoors, LockedDoors, LoopSounds, Npcs, Creatures, ActorWarnings, References, ScriptedReferences);
}

FAshImportSettings FAshImportSettings::FromCommandLine(const TCHAR* Params)
{
	FAshImportSettings S;
	FString Value;
	if (Params && FParse::Value(Params, TEXT("Data="), Value)) S.DataDir = Value;
	if (S.DataDir.IsEmpty()) S.DataDir = FPlatformMisc::GetEnvironmentVariable(TEXT("ASH_MW_DATA"));
	if (S.DataDir.IsEmpty()) S.DataDir = TEXT("D:/SteamLibrary/steamapps/common/Morrowind/Data Files");
	float Scale;
	if (Params && FParse::Value(Params, TEXT("Scale="), Scale) && Scale > 0) S.UnitScale = Scale;
	if (Params && FParse::Value(Params, TEXT("Root="), Value)) S.ContentRoot = Value;
	return S;
}

// ---------------------------------------------------------------------------------------------
// Setup and saving

bool FAshImporter::Initialize(const FAshImportSettings& InSettings, FString& OutError)
{
	Settings = InSettings;
	// The same ownership check as the game (spec/vfs.md §5), then one file system over the archives and loose files.
	{
		std::vector<std::string> Required = ash::vfs::requiredMasters();
		Required.insert(Required.end(), ash::vfs::requiredArchives().begin(), ash::vfs::requiredArchives().end());
		ash::vfs::HashMemo Memo;
		const std::string Cache = ash::vfs::userCacheDir();
		const std::string MemoPath = Cache.empty() ? std::string() : Cache + "/hashes.txt";
		if (!MemoPath.empty()) Memo.load(MemoPath);
		const ash::vfs::OwnershipResult Owned = ash::vfs::checkOwnership(TCHAR_TO_UTF8(*Settings.DataDir), Required, MemoPath.empty() ? nullptr : &Memo);
		if (!Owned.ok) { OutError = UTF8_TO_TCHAR(Owned.message.c_str()); return false; }
		if (!MemoPath.empty()) Memo.save(MemoPath);
		std::vector<std::string> ArchiveNames;
		for (const FString& Archive : Settings.Archives) ArchiveNames.push_back(TCHAR_TO_UTF8(*Archive));
		std::string Err;
		if (!Archives.openDataFiles(TCHAR_TO_UTF8(*Settings.DataDir), ArchiveNames, Err))
		{
			OutError = UTF8_TO_TCHAR(Err.c_str());
			return false;
		}
	}
	for (const FString& Master : Settings.Masters)
	{
		std::string Err;
		const FString Path = FPaths::Combine(Settings.DataDir, Master);
		if (!Db.addFile(TCHAR_TO_UTF8(*Path), Err))
		{
			OutError = FString::Printf(TEXT("%s: %s"), *Path, UTF8_TO_TCHAR(Err.c_str()));
			return false;
		}
	}
	// Land texture slots in load order; 0 is the default land texture.
	int32 Slot = 1;
	for (const auto& [Key, Tex] : Db.landTextures()) LandSlots[&Tex] = Slot++;
	UE_LOG(LogAshImport, Display, TEXT("Loaded %d masters, %d archives, %d land textures"), Settings.Masters.Num(), Settings.Archives.Num(), Slot - 1);
	return true;
}

UPackage* FAshImporter::MakePackage(const FString& LongName)
{
	// A fresh in-memory package: re-import overwrites the file on disk rather than loading it.
	UPackage* Package = CreatePackage(*LongName);
	Package->MarkAsFullyLoaded();  // new content, nothing to load (required to save maps)
	Packages.AddUnique(Package);
	return Package;
}

bool FAshImporter::SaveAll()
{
	bool bOk = true;
	for (UPackage* Package : Packages)
	{
		UObject* Asset = Package->FindAssetInPackage();
		if (!Asset) continue;
		const bool bIsMap = Asset->IsA<UWorld>();
		const FString File = FPackageName::LongPackageNameToFilename(Package->GetName(),
			bIsMap ? FPackageName::GetMapPackageExtension() : FPackageName::GetAssetPackageExtension());
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		Args.Error = GError;
		if (!UPackage::SavePackage(Package, Asset, *File, Args))
		{
			UE_LOG(LogAshImport, Error, TEXT("Failed to save %s"), *File);
			bOk = false;
		}
	}
	UE_LOG(LogAshImport, Display, TEXT("Saved %d packages"), Packages.Num());
	Packages.Reset();
	// Levels were created with CreateWorld (rooted, initialized): tear them down now they are saved.
	for (UWorld* World : Worlds)
	{
		World->DestroyWorld(false);
		World->RemoveFromRoot();
	}
	Worlds.Reset();
	return bOk;
}

// ---------------------------------------------------------------------------------------------
// Textures

UTexture2D* FAshImporter::ImportTexture(const std::string& NameAsReferenced)
{
	const std::string Resolved = Archives.resolveTexture(NameAsReferenced);
	const FString Key = ToF(Resolved);
	if (UTexture2D** Found = Textures.Find(Key)) return *Found;
	if (Resolved.empty())
	{
		++Stats.MissingTextures;
		UE_LOG(LogAshImport, Warning, TEXT("Texture not found: %s"), *ToF(NameAsReferenced));
		Textures.Add(Key, nullptr);
		return nullptr;
	}

	std::vector<uint8_t> Bytes;
	std::string Err;
	ash::image::Image Img;
	if (!Archives.read(Resolved, Bytes, Err) || !ash::image::decodeTexture(Resolved, Bytes.data(), Bytes.size(), Img, Err))
	{
		++Stats.MissingTextures;
		UE_LOG(LogAshImport, Warning, TEXT("Texture %s: %s"), *Key, UTF8_TO_TCHAR(Err.c_str()));
		Textures.Add(Key, nullptr);
		return nullptr;
	}

	// textures\foo\bar.dds -> <root>/Textures/foo/bar
	FString Rel = StripExtension(Key);
	Rel.RemoveFromStart(TEXT("textures\\"));
	const FString PackageName = Settings.ContentRoot / TEXT("Textures") / SafePath(Rel);
	UPackage* Package = MakePackage(PackageName);
	UTexture2D* Tex = NewObject<UTexture2D>(Package, *AssetNameOf(PackageName), RF_Public | RF_Standalone);
	// Cut-out friendly: almost every pixel fully clear or fully solid (leaves, grass, railings), as opposed to soft
	// transparency (glass, smoke). Blended materials on such textures render as cut-outs (GetMeshMaterial).
	if (Img.hasAlpha)
	{
		size_t Mid = 0;
		const size_t N = size_t(Img.width) * Img.height;
		for (size_t I = 0; I < N; ++I)
		{
			const uint8_t A = Img.rgba[I * 4 + 3];
			if (A > 24 && A < 231) ++Mid;
		}
		if (N && double(Mid) / double(N) < CutoutMidFraction) CutoutTextures.Add(Key);
	}
	const TArray<uint8> BGRA = ToBGRA(Img);
	Tex->Source.Init(Img.width, Img.height, 1, 1, TSF_BGRA8, BGRA.GetData());
	Tex->SRGB = true;
	Tex->CompressionNoAlpha = !Img.hasAlpha;
	Tex->LODGroup = TEXTUREGROUP_World;
	Tex->PostEditChange();
	FAssetRegistryModule::AssetCreated(Tex);
	Textures.Add(Key, Tex);
	++Stats.Textures;
	return Tex;
}

// ---------------------------------------------------------------------------------------------
// Materials

UMaterialInterface* FAshImporter::GetMeshMaterial(const ash::nif::MeshMaterial& M)
{
	EnsureMasterMaterials();
	// Blending on a texture with hard-edged alpha (tree leaves, grass: flags 0x00ED with no alpha test) renders as a
	// cut-out: translucent foliage writes no depth, so it sorts badly and looks see-through (remaster rule, I).
	if (!M.baseTexture.empty()) ImportTexture(M.baseTexture);
	const bool bCutout = M.hasAlphaProperty && (M.alphaFlags & AlphaBlend) && !(M.alphaFlags & AlphaTest) &&
		CutoutTextures.Contains(ToF(Archives.resolveTexture(M.baseTexture)));
	const bool bTest = M.hasAlphaProperty && ((M.alphaFlags & AlphaTest) || bCutout);
	const bool bBlend = M.hasAlphaProperty && (M.alphaFlags & AlphaBlend) && !bTest;
	const TCHAR* Mode = bTest ? TEXT("m") : bBlend ? TEXT("t") : TEXT("o");
	const FLinearColor Diffuse(M.diffuse[0], M.diffuse[1], M.diffuse[2]);
	const FLinearColor Emissive(M.emissive[0], M.emissive[1], M.emissive[2]);

	const FString TexKey = ToF(Archives.resolveTexture(M.baseTexture));
	const FString Key = FString::Printf(TEXT("%s|%s|%d|%s|%s|%.3f|%d"), *TexKey, Mode, int(M.vertexColors),
		*Diffuse.ToString(), *Emissive.ToString(), M.alpha, int(M.alphaThreshold));
	if (UMaterialInterface** Found = Materials.Find(Key)) return *Found;

	UTexture2D* Tex = M.baseTexture.empty() ? nullptr : ImportTexture(M.baseTexture);
	FString Stem = TexKey.IsEmpty() ? FString(TEXT("untextured")) : FPaths::GetBaseFilename(TexKey);
	const FString PackageName = Settings.ContentRoot / TEXT("Materials") /
		FString::Printf(TEXT("MI_%s_%s_%08x"), *SafePath(Stem), Mode, GetTypeHash(Key));
	UPackage* Package = MakePackage(PackageName);
	UMaterialInstanceConstant* MI = NewObject<UMaterialInstanceConstant>(Package, *AssetNameOf(PackageName), RF_Public | RF_Standalone);
	MI->SetParentEditorOnly(bTest ? MasterMasked : bBlend ? MasterTranslucent : MasterOpaque);
	if (Tex) MI->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("BaseTexture")), Tex);
	MI->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("VertexColorAmount")), M.vertexColors ? 1.f : 0.f);
	MI->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Alpha")), M.alpha);
	MI->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Diffuse")), Diffuse);
	MI->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Emissive")), Emissive);
	if (bTest)
	{
		MI->BasePropertyOverrides.bOverride_OpacityMaskClipValue = true;
		MI->BasePropertyOverrides.OpacityMaskClipValue = bCutout ? 0.5f : FMath::Max(1, int(M.alphaThreshold)) / 255.f;
	}
	MI->PostEditChange();
	FAssetRegistryModule::AssetCreated(MI);
	Materials.Add(Key, MI);
	++Stats.Materials;
	return MI;
}

void FAshImporter::EnsureMasterMaterials()
{
	if (MasterOpaque) return;
	EnsureLandTextureArray();  // the terrain master needs it as its sampler default
	const FString DefaultIndexName = Settings.ContentRoot / TEXT("Terrain") / TEXT("T_LandIndex_Default");
	TArray<uint8> Zero;
	Zero.SetNumZeroed(18 * 18 * 4);
	UTexture2D* DefaultIndex = NewIndexTexture(MakePackage(DefaultIndexName), AssetNameOf(DefaultIndexName), 18, Zero);
	auto Make = [&](const TCHAR* Name, AshMaterials::EKind Kind) {
		const FString PackageName = Settings.ContentRoot / TEXT("Materials") / TEXT("Master") / Name;
		UMaterial* M = AshMaterials::Build(MakePackage(PackageName), FName(Name), Kind, LandArray, DefaultIndex);
		FAssetRegistryModule::AssetCreated(M);
		return M;
	};
	MasterOpaque = Make(TEXT("M_AshOpaque"), AshMaterials::EKind::Opaque);
	MasterMasked = Make(TEXT("M_AshMasked"), AshMaterials::EKind::Masked);
	MasterTranslucent = Make(TEXT("M_AshTranslucent"), AshMaterials::EKind::Translucent);
	MasterTerrain = Make(TEXT("M_AshTerrain"), AshMaterials::EKind::Terrain);
	MasterPrecipitation = Make(TEXT("M_AshPrecipitation"), AshMaterials::EKind::Precipitation);
	MasterDistantLand = Make(TEXT("M_AshDistantLand"), AshMaterials::EKind::DistantLand);
	MasterWater = Make(TEXT("M_AshWater"), AshMaterials::EKind::Water);
}

// ---------------------------------------------------------------------------------------------
// Static meshes

UStaticMesh* FAshImporter::ImportStaticMesh(const std::string& ModelPath)
{
	const std::string Full = "meshes\\" + ash::bsa::BsaArchive::normalize(ModelPath);
	const FString Key = ToF(Full);
	if (UStaticMesh** Found = Meshes.Find(Key)) return *Found;
	Meshes.Add(Key, nullptr);

	std::vector<uint8_t> Bytes;
	std::string Err;
	ash::nif::NifFile Nif;
	ash::nif::NifError NifErr;
	if (!Archives.read(Full, Bytes, Err) || !Nif.parse(Bytes.data(), Bytes.size(), NifErr))
	{
		++Stats.FailedMeshes;
		UE_LOG(LogAshImport, Warning, TEXT("Mesh %s: %s%s"), *Key, UTF8_TO_TCHAR(Err.c_str()), UTF8_TO_TCHAR(NifErr.message.c_str()));
		return nullptr;
	}

	const std::vector<ash::nif::MeshPart> Parts = ash::nif::extractMeshes(Nif);
	std::vector<const ash::nif::MeshPart*> Visual, Collision, EditorOnly;
	for (const auto& P : Parts)
	{
		// Skinned meshes: a later phase. Hidden shapes are skipped, except collision: RootCollisionNode shapes are
		// nearly always flagged hidden (the bush and tree hulls, O), and skipping them made every leaf card collide.
		if (P.skinned || (P.hidden && !P.collision) || P.triangles.empty()) continue;
		(P.collision ? Collision : P.editorMarker ? EditorOnly : Visual).push_back(&P);
	}
	// Editor-only meshes (invisible walls): import the marker geometry; actors using it are hidden in
	// game but keep collision (docs/importer.md "Markers").
	bool bEditorOnly = false;
	if (Visual.empty() && !EditorOnly.empty())
	{
		Visual = EditorOnly;
		bEditorOnly = true;
	}
	if (Visual.empty())
	{
		++Stats.EmptyMeshes;
		return nullptr;
	}

	FString Rel = StripExtension(Key);
	Rel.RemoveFromStart(TEXT("meshes\\"));
	const FString PackageName = Settings.ContentRoot / TEXT("Meshes") / SafePath(Rel);
	// No collision: an empty RootCollisionNode or an "NC" string marker (grass, bushes; spec/nif.md §10.1). The visible
	// sections stop colliding, and resting actors do not stand on it.
	const ash::nif::CollisionHint Hint = ash::nif::collisionHint(Nif);
	// Floating swamp scum (meshes\f\terrain_*_scum_*, a quad just above the water with its own collision quad, O) does
	// not hold the player up: you wade or swim through it (remaster rule, I).
	const bool bScum = Key.Contains(TEXT("_scum_"));
	const bool bNoCollision = !bEditorOnly && (bScum || Hint.noCollision || (Hint.hasCollisionRoot && Collision.empty()));
	UStaticMesh* Mesh = BuildStaticMesh(PackageName, Visual, false, bNoCollision);
	if (Mesh && bNoCollision) ++Stats.NoCollisionMeshes;
	if (Mesh && !Collision.empty() && !bNoCollision)
	{
		// The game's dedicated collision geometry (RootCollisionNode) becomes the complex collision mesh.
		if (UStaticMesh* Col = BuildStaticMesh(PackageName + TEXT("_collision"), Collision, true))
		{
			// Both meshes build asynchronously; linking them mid-build races the build (engine ensure on SectionInfoMap).
			FStaticMeshCompilingManager::Get().FinishCompilation({Mesh, Col});
			Mesh->ComplexCollisionMesh = Col;
			Mesh->PostEditChange();
		}
	}
	if (bEditorOnly && Mesh) EditorOnlyMeshes.Add(Mesh);
	if (Mesh && !bEditorOnly && !bNoCollision)
	{
		// Ground geometry for resting actors: the collision mesh if there is one, else the visible mesh.
		auto G = std::make_shared<ash::esm::GroundMesh>();
		for (const ash::nif::MeshPart* P : (Collision.empty() ? Visual : Collision))
		{
			const uint32 Base = uint32(G->positions.size());
			G->positions.insert(G->positions.end(), P->positions.begin(), P->positions.end());
			for (const auto& T : P->triangles) G->triangles.push_back({Base + T[0], Base + T[1], Base + T[2]});
		}
		G->computeRadius();
		GroundMeshes.Add(Key, G);
	}
	Meshes.Add(Key, Mesh);
	++Stats.Meshes;
	return Mesh;
}

UStaticMesh* FAshImporter::BuildStaticMesh(const FString& PackageName, const std::vector<const ash::nif::MeshPart*>& Parts, bool bForCollision, bool bNoCollision)
{
	FMeshDescription Desc;
	FStaticMeshAttributes Attr(Desc);
	Attr.Register();
	auto Positions = Attr.GetVertexPositions();
	auto Normals = Attr.GetVertexInstanceNormals();
	auto UVs = Attr.GetVertexInstanceUVs();
	auto Colors = Attr.GetVertexInstanceColors();
	auto SlotNames = Attr.GetPolygonGroupMaterialSlotNames();
	UVs.SetNumChannels(1);

	TArray<FStaticMaterial> StaticMaterials;
	TMap<UMaterialInterface*, FPolygonGroupID> Groups;
	const float S = Settings.UnitScale;

	for (const ash::nif::MeshPart* P : Parts)
	{
		UMaterialInterface* Mat = bForCollision ? nullptr : GetMeshMaterial(P->material);
		FPolygonGroupID Group;
		if (FPolygonGroupID* G = Groups.Find(Mat)) Group = *G;
		else
		{
			Group = Desc.CreatePolygonGroup();
			const FName Slot(*FString::Printf(TEXT("slot%d"), StaticMaterials.Num()));
			SlotNames[Group] = Slot;
			StaticMaterials.Add(FStaticMaterial(Mat, Slot, Slot));
			Groups.Add(Mat, Group);
		}

		TArray<FVertexInstanceID> Instances;
		Instances.Reserve(int32(P->positions.size()));
		const bool bHasNormals = P->normals.size() == P->positions.size();
		const bool bHasColors = P->colors.size() == P->positions.size();
		const bool bHasUV = !P->uvSets.empty() && P->uvSets[0].size() == P->positions.size();
		for (size_t I = 0; I < P->positions.size(); ++I)
		{
			const auto& V = P->positions[I];
			const FVertexID Vertex = Desc.CreateVertex();
			Positions[Vertex] = Position3f(V[0], V[1], V[2], S);
			const FVertexInstanceID Inst = Desc.CreateVertexInstance(Vertex);
			Normals[Inst] = bHasNormals ? Direction3f(P->normals[I][0], P->normals[I][1], P->normals[I][2]) : FVector3f::UpVector;
			FVector2f UV = bHasUV ? FVector2f(P->uvSets[0][I][0], P->uvSets[0][I][1]) : FVector2f::ZeroVector;
			if (!FMath::IsFinite(UV.X) || !FMath::IsFinite(UV.Y)) UV = FVector2f::ZeroVector;  // spec/nif.md §9
			UVs.Set(Inst, 0, UV);
			Colors[Inst] = bHasColors ? FVector4f(P->colors[I][0], P->colors[I][1], P->colors[I][2], P->colors[I][3]) : FVector4f(1, 1, 1, 1);
			Instances.Add(Inst);
		}
		for (const auto& T : P->triangles)
		{
			if (T[0] == T[1] || T[1] == T[2] || T[0] == T[2]) continue;
			if (T[0] >= Instances.Num() || T[1] >= Instances.Num() || T[2] >= Instances.Num()) continue;
			// Original front faces are counter-clockwise (right-handed, spec/nif.md §8). The Y mirror
			// makes them clockwise, which is what Unreal treats as front-facing: keep the stored order.
			Desc.CreateTriangle(Group, TArray<FVertexInstanceID>{Instances[T[0]], Instances[T[1]], Instances[T[2]]});
		}
	}
	if (Desc.Triangles().Num() == 0) return nullptr;

	UPackage* Package = MakePackage(PackageName);
	UStaticMesh* Mesh = NewObject<UStaticMesh>(Package, *AssetNameOf(PackageName), RF_Public | RF_Standalone);
	FStaticMeshSourceModel& Source = Mesh->AddSourceModel();
	Source.BuildSettings.bRecomputeNormals = false;
	Source.BuildSettings.bRecomputeTangents = true;
	Source.BuildSettings.bUseMikkTSpace = true;
	Source.BuildSettings.bGenerateLightmapUVs = false;
	Source.BuildSettings.bRemoveDegenerates = true;
	Mesh->SetStaticMaterials(StaticMaterials);
	Mesh->CreateMeshDescription(0, MoveTemp(Desc));
	Mesh->CommitMeshDescription(0);
	Mesh->CreateBodySetup();
	Mesh->GetBodySetup()->CollisionTraceFlag = CTF_UseComplexAsSimple;
	if (bNoCollision)  // set before Build: the section map may not be touched while the mesh builds asynchronously
		for (int32 Sec = 0; Sec < StaticMaterials.Num(); ++Sec)
		{
			FMeshSectionInfo Info(Sec);
			Info.bEnableCollision = false;
			Mesh->GetSectionInfoMap().Set(0, Sec, Info);
		}
	Mesh->Build(true);
	Mesh->PostEditChange();
	FAssetRegistryModule::AssetCreated(Mesh);
	return Mesh;
}

// ---------------------------------------------------------------------------------------------
// Terrain (spec/esm.md §6, docs/importer.md "Terrain")

void FAshImporter::EnsureLandTextureArray()
{
	if (LandArray) return;
	constexpr int32 Size = 256;
	const int32 Slices = int32(LandSlots.size()) + 1;
	TArray<uint8> Data;
	Data.SetNumZeroed(Size * Size * 4 * Slices);

	LandAverage.Init(FLinearColor(0.2f, 0.2f, 0.2f), Slices);
	auto Fill = [&](int32 Slice, const std::string& Name) {
		std::vector<uint8_t> Bytes;
		std::string Err;
		ash::image::Image Img;
		const std::string Path = Archives.resolveTexture(Name);
		uint8* Dst = Data.GetData() + size_t(Slice) * Size * Size * 4;
		if (Path.empty() || !Archives.read(Path, Bytes, Err) || !ash::image::decodeTexture(Path, Bytes.data(), Bytes.size(), Img, Err))
		{
			UE_LOG(LogAshImport, Warning, TEXT("Land texture %s missing; using grey"), *ToF(Name));
			for (int32 I = 0; I < Size * Size; ++I) { Dst[I * 4] = Dst[I * 4 + 1] = Dst[I * 4 + 2] = 128; Dst[I * 4 + 3] = 255; }
			return;
		}
		// Average colour, for distant land (sRGB average, then linear).
		{
			double Sum[3] = {0, 0, 0};
			const size_t N = size_t(Img.width) * Img.height;
			for (size_t I = 0; I < N; ++I) for (int C = 0; C < 3; ++C) Sum[C] += Img.rgba[I * 4 + C];
			if (N) LandAverage[Slice] = FLinearColor(FColor(uint8(Sum[0] / N), uint8(Sum[1] / N), uint8(Sum[2] / N)));
		}
		// Nearest resample to Size x Size (all shipped land textures are already 256x256).
		for (int32 Y = 0; Y < Size; ++Y)
			for (int32 X = 0; X < Size; ++X)
			{
				const uint32 SX = uint32(X) * Img.width / Size, SY = uint32(Y) * Img.height / Size;
				const uint8_t* Src = &Img.rgba[(size_t(SY) * Img.width + SX) * 4];
				uint8* D = Dst + (size_t(Y) * Size + X) * 4;
				D[0] = Src[2]; D[1] = Src[1]; D[2] = Src[0]; D[3] = 255;
			}
	};
	Fill(0, "_land_default.dds");
	for (const auto& [Tex, Slot] : LandSlots) Fill(Slot, Tex->texture);

	const FString PackageName = Settings.ContentRoot / TEXT("Terrain") / TEXT("T_LandTextures");
	UPackage* Package = MakePackage(PackageName);
	LandArray = NewObject<UTexture2DArray>(Package, *AssetNameOf(PackageName), RF_Public | RF_Standalone);
	LandArray->Source.Init(Size, Size, Slices, 1, TSF_BGRA8, Data.GetData());
	LandArray->SRGB = true;
	LandArray->CompressionNoAlpha = true;
	LandArray->PostEditChange();
	FAssetRegistryModule::AssetCreated(LandArray);
}

int32 FAshImporter::LandSlot(uint16 SourceFile, uint16 VtexValue) const
{
	if (VtexValue == 0) return 0;
	const ash::esm::LandTexture* Tex = Db.findLandTexture(SourceFile, VtexValue);
	if (!Tex) return 0;
	auto It = LandSlots.find(Tex);
	return It == LandSlots.end() ? 0 : It->second;
}

UTexture2D* FAshImporter::MakeLandIndexTexture(int32 CX, int32 CY)
{
	// 18x18: the cell's 16x16 tiles plus a one-tile border from the neighbouring cells, so blending
	// across cell edges matches. Row r holds tile row y = r - 1 (y north), column c tile x = c - 1.
	constexpr int32 N = 18;
	TArray<uint8> Pixels;
	Pixels.SetNumZeroed(N * N * 4);
	const ash::esm::MergedLand* Self = Db.findLand(CX, CY);
	for (int32 R = 0; R < N; ++R)
		for (int32 C = 0; C < N; ++C)
		{
			int32 TX = C - 1, TY = R - 1, GX = CX, GY = CY;
			if (TX < 0) { TX += 16; --GX; } else if (TX > 15) { TX -= 16; ++GX; }
			if (TY < 0) { TY += 16; --GY; } else if (TY > 15) { TY -= 16; ++GY; }
			const ash::esm::MergedLand* L = Db.findLand(GX, GY);
			if (!L || !L->land.hasTextures)
			{
				L = Self;  // clamp to our own edge
				TX = FMath::Clamp(C - 1, 0, 15);
				TY = FMath::Clamp(R - 1, 0, 15);
			}
			int32 Slot = 0;
			if (L && L->land.hasTextures) Slot = LandSlot(L->sourceFile, ash::esm::landTextureAt(L->land, TX, TY));
			uint8* P = &Pixels[(R * N + C) * 4];
			P[2] = uint8(Slot);  // BGRA: red channel holds the slot
			P[3] = 255;
		}
	const FString PackageName = Settings.ContentRoot / TEXT("Terrain") / TEXT("Index") / FString::Printf(TEXT("T_LandIndex_%d_%d"), CX, CY).Replace(TEXT("-"), TEXT("m"));
	return NewIndexTexture(MakePackage(PackageName), AssetNameOf(PackageName), N, Pixels);
}

UStaticMesh* FAshImporter::BuildTerrainCell(int32 CX, int32 CY)
{
	const ash::esm::MergedLand* L = Db.findLand(CX, CY);
	if (!L || !L->land.hasHeights) return nullptr;
	EnsureMasterMaterials();
	EnsureLandTextureArray();

	const auto& Land = L->land;
	const auto Heights = ash::esm::accumulateHeights(Land);
	constexpr int32 V = ash::esm::kLandVerts;
	const float S = Settings.UnitScale;

	FMeshDescription Desc;
	FStaticMeshAttributes Attr(Desc);
	Attr.Register();
	auto Positions = Attr.GetVertexPositions();
	auto Normals = Attr.GetVertexInstanceNormals();
	auto UVs = Attr.GetVertexInstanceUVs();
	auto Colors = Attr.GetVertexInstanceColors();
	UVs.SetNumChannels(1);
	const FPolygonGroupID Group = Desc.CreatePolygonGroup();
	Attr.GetPolygonGroupMaterialSlotNames()[Group] = FName(TEXT("terrain"));

	TArray<FVertexInstanceID> Inst;
	Inst.SetNum(V * V);
	for (int32 Y = 0; Y < V; ++Y)
		for (int32 X = 0; X < V; ++X)
		{
			const int32 I = Y * V + X;
			const float WX = CX * ash::esm::kCellSize + X * ash::esm::kLandVertexSpacing;
			const float WY = CY * ash::esm::kCellSize + Y * ash::esm::kLandVertexSpacing;
			const FVertexID Vert = Desc.CreateVertex();
			Positions[Vert] = Position3f(WX, WY, Heights[I] * ash::esm::kLandHeightScale, S);
			Inst[I] = Desc.CreateVertexInstance(Vert);
			if (Land.hasNormals)
				Normals[Inst[I]] = Direction3f(Land.normals[I * 3], Land.normals[I * 3 + 1], Land.normals[I * 3 + 2]).GetSafeNormal();
			else
				Normals[Inst[I]] = FVector3f::UpVector;
			// UV in tile units: 16 texture tiles per cell, one texture repeat per tile (docs/importer.md).
			UVs.Set(Inst[I], 0, FVector2f(X / 4.f, Y / 4.f));
			Colors[Inst[I]] = Land.hasColors
				? FVector4f(Land.colors[I * 3] / 255.f, Land.colors[I * 3 + 1] / 255.f, Land.colors[I * 3 + 2] / 255.f, 1.f)
				: FVector4f(1, 1, 1, 1);
		}
	for (int32 Y = 0; Y < V - 1; ++Y)
		for (int32 X = 0; X < V - 1; ++X)
		{
			const FVertexInstanceID A = Inst[Y * V + X], B = Inst[Y * V + X + 1], C = Inst[(Y + 1) * V + X + 1], D = Inst[(Y + 1) * V + X];
			// Counter-clockwise from above in original space; the Y mirror makes it Unreal front-facing.
			Desc.CreateTriangle(Group, TArray<FVertexInstanceID>{A, B, C});
			Desc.CreateTriangle(Group, TArray<FVertexInstanceID>{A, C, D});
		}

	const FString Suffix = FString::Printf(TEXT("%d_%d"), CX, CY).Replace(TEXT("-"), TEXT("m"));
	UTexture2D* Index = MakeLandIndexTexture(CX, CY);
	const FString MIName = Settings.ContentRoot / TEXT("Terrain") / TEXT("Materials") / (TEXT("MI_Land_") + Suffix);
	UMaterialInstanceConstant* MI = NewObject<UMaterialInstanceConstant>(MakePackage(MIName), *AssetNameOf(MIName), RF_Public | RF_Standalone);
	MI->SetParentEditorOnly(MasterTerrain);
	MI->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("LandIndex")), Index);
	MI->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("LandTextures")), LandArray);
	MI->PostEditChange();
	FAssetRegistryModule::AssetCreated(MI);

	const FString PackageName = Settings.ContentRoot / TEXT("Terrain") / TEXT("Cells") / (TEXT("SM_Land_") + Suffix);
	UStaticMesh* Mesh = NewObject<UStaticMesh>(MakePackage(PackageName), *AssetNameOf(PackageName), RF_Public | RF_Standalone);
	FStaticMeshSourceModel& Source = Mesh->AddSourceModel();
	Source.BuildSettings.bRecomputeNormals = !Land.hasNormals;
	Source.BuildSettings.bRecomputeTangents = true;
	Source.BuildSettings.bGenerateLightmapUVs = false;
	Mesh->SetStaticMaterials({FStaticMaterial(MI, TEXT("terrain"), TEXT("terrain"))});
	Mesh->CreateMeshDescription(0, MoveTemp(Desc));
	Mesh->CommitMeshDescription(0);
	Mesh->CreateBodySetup();
	Mesh->GetBodySetup()->CollisionTraceFlag = CTF_UseComplexAsSimple;
	Mesh->Build(true);
	Mesh->PostEditChange();
	FAssetRegistryModule::AssetCreated(Mesh);
	++Stats.TerrainCells;
	return Mesh;
}

// Distant land (docs/importer.md "Distant land", remaster presentation, I): every land cell at a quarter of its
// vertex resolution (17 x 17), in chunks of 8 x 8 cells. Vertex colour is the average colour of the land
// textures around the vertex times VCLR. No collision, no shadows; the material hides it inside the loaded cells.
TArray<AActor*> FAshImporter::BuildDistantLand(UWorld* World)
{
	EnsureMasterMaterials();
	EnsureLandTextureArray();
	constexpr int32 V = ash::esm::kLandVerts, Step = 4, N = (V - 1) / Step + 1, ChunkCells = 8;
	const float S = Settings.UnitScale;
	TMap<FIntPoint, TArray<FIntPoint>> Chunks;
	for (const auto& [K, L] : Db.lands())
		if (L.land.hasHeights)
			Chunks.FindOrAdd(FIntPoint(FMath::FloorToInt(K.first / float(ChunkCells)), FMath::FloorToInt(K.second / float(ChunkCells)))).Add(FIntPoint(K.first, K.second));
	// Heights and texture tiles sampled across cell borders, so edge vertices get the same normal and colour on
	// both sides (per-cell normals and clamped tiles drew a grid of lines over the sea floor).
	TMap<FIntPoint, std::vector<float>> HeightCache;
	auto CellHeights = [&](int32 X, int32 Y) -> const std::vector<float>* {
		if (std::vector<float>* H = HeightCache.Find(FIntPoint(X, Y))) return H->empty() ? nullptr : H;
		const ash::esm::MergedLand* L = Db.findLand(X, Y);
		std::vector<float>& H = HeightCache.Add(FIntPoint(X, Y));
		if (L && L->land.hasHeights) { const auto A = ash::esm::accumulateHeights(L->land); H.assign(A.begin(), A.end()); }
		return H.empty() ? nullptr : &H;
	};
	// Global vertex (64 per cell); a missing neighbour falls back to the clamped vertex of the home cell.
	auto HeightAt = [&](int32 HomeX, int32 HomeY, int32 GX, int32 GY) -> float {
		const int32 CX = FMath::FloorToInt(GX / 64.f), CY = FMath::FloorToInt(GY / 64.f);
		if (const std::vector<float>* H = CellHeights(CX, CY)) return (*H)[(GY - CY * 64) * V + (GX - CX * 64)];
		const std::vector<float>& Home = *CellHeights(HomeX, HomeY);
		return Home[FMath::Clamp(GY - HomeY * 64, 0, V - 1) * V + FMath::Clamp(GX - HomeX * 64, 0, V - 1)];
	};
	auto TileColour = [&](int32 HomeX, int32 HomeY, int32 TX, int32 TY) -> FLinearColor {
		int32 CX = FMath::FloorToInt(TX / 16.f), CY = FMath::FloorToInt(TY / 16.f);
		const ash::esm::MergedLand* L = Db.findLand(CX, CY);
		if (!L || !L->land.hasTextures) { CX = HomeX; CY = HomeY; L = Db.findLand(HomeX, HomeY); }
		if (!L || !L->land.hasTextures) return LandAverage.IsValidIndex(0) ? LandAverage[0] : FLinearColor::Gray;
		const int32 LX = FMath::Clamp(TX - CX * 16, 0, 15), LY = FMath::Clamp(TY - CY * 16, 0, 15);
		const int32 Slot = LandSlot(L->sourceFile, ash::esm::landTextureAt(L->land, LX, LY));
		return LandAverage.IsValidIndex(Slot) ? LandAverage[Slot] : FLinearColor::Gray;
	};
	TArray<AActor*> Out;
	for (const auto& [ChunkKey, Cells] : Chunks)
	{
		FMeshDescription Desc;
		FStaticMeshAttributes Attr(Desc);
		Attr.Register();
		auto Positions = Attr.GetVertexPositions();
		auto Normals = Attr.GetVertexInstanceNormals();
		auto Colors = Attr.GetVertexInstanceColors();
		const FPolygonGroupID Group = Desc.CreatePolygonGroup();
		Attr.GetPolygonGroupMaterialSlotNames()[Group] = FName(TEXT("distant"));
		for (const FIntPoint& Cell : Cells)
		{
			const ash::esm::MergedLand* ML = Db.findLand(Cell.X, Cell.Y);
			const auto& Land = ML->land;
			const auto Heights = ash::esm::accumulateHeights(Land);
			TArray<FVertexInstanceID> Inst;
			Inst.SetNum(N * N);
			for (int32 GY = 0; GY < N; ++GY)
				for (int32 GX = 0; GX < N; ++GX)
				{
					const int32 X = GX * Step, Y = GY * Step, I = Y * V + X;
					const FVertexID Vert = Desc.CreateVertex();
					Positions[Vert] = Position3f(Cell.X * ash::esm::kCellSize + X * ash::esm::kLandVertexSpacing,
						Cell.Y * ash::esm::kCellSize + Y * ash::esm::kLandVertexSpacing, Heights[I] * ash::esm::kLandHeightScale, S);
					const FVertexInstanceID VI = Desc.CreateVertexInstance(Vert);
					const int32 VX = Cell.X * 64 + X, VY = Cell.Y * 64 + Y;
					const float D = 2.f * Step * ash::esm::kLandVertexSpacing / ash::esm::kLandHeightScale;  // in height units
					const float DHX = (HeightAt(Cell.X, Cell.Y, VX + Step, VY) - HeightAt(Cell.X, Cell.Y, VX - Step, VY)) / D;
					const float DHY = (HeightAt(Cell.X, Cell.Y, VX, VY + Step) - HeightAt(Cell.X, Cell.Y, VX, VY - Step)) / D;
					Normals[VI] = Direction3f(-DHX, -DHY, 1.f).GetSafeNormal();
					// The four texture tiles that meet at this vertex (16 x 16 tiles of 4 x 4 vertex quads).
					FLinearColor Col(0, 0, 0, 0);
					for (int32 DY = -1; DY <= 0; ++DY)
						for (int32 DX = -1; DX <= 0; ++DX)
						{
							Col += TileColour(Cell.X, Cell.Y, Cell.X * 16 + X / 4 + DX, Cell.Y * 16 + Y / 4 + DY);
						}
					Col *= 0.25f;
					if (Land.hasColors)
						Col *= FLinearColor(FColor(Land.colors[I * 3], Land.colors[I * 3 + 1], Land.colors[I * 3 + 2]));
					Colors[VI] = FVector4f(Col.R, Col.G, Col.B, 1.f);
					Inst[GY * N + GX] = VI;
				}
			for (int32 Y = 0; Y < N - 1; ++Y)
				for (int32 X = 0; X < N - 1; ++X)
				{
					const FVertexInstanceID A = Inst[Y * N + X], B = Inst[Y * N + X + 1], C = Inst[(Y + 1) * N + X + 1], D = Inst[(Y + 1) * N + X];
					Desc.CreateTriangle(Group, TArray<FVertexInstanceID>{A, B, C});
					Desc.CreateTriangle(Group, TArray<FVertexInstanceID>{A, C, D});
				}
		}
		const FString Suffix = FString::Printf(TEXT("%d_%d"), ChunkKey.X, ChunkKey.Y).Replace(TEXT("-"), TEXT("m"));
		const FString PackageName = Settings.ContentRoot / TEXT("Terrain") / TEXT("Distant") / (TEXT("SM_Distant_") + Suffix);
		UStaticMesh* Mesh = NewObject<UStaticMesh>(MakePackage(PackageName), *AssetNameOf(PackageName), RF_Public | RF_Standalone);
		FStaticMeshSourceModel& Source = Mesh->AddSourceModel();
		Source.BuildSettings.bRecomputeNormals = false;
		Source.BuildSettings.bRecomputeTangents = true;
		Source.BuildSettings.bGenerateLightmapUVs = false;
		Source.BuildSettings.bUseFullPrecisionUVs = false;
		Mesh->SetStaticMaterials({FStaticMaterial(MasterDistantLand, TEXT("distant"), TEXT("distant"))});
		Mesh->CreateMeshDescription(0, MoveTemp(Desc));
		Mesh->CommitMeshDescription(0);
		Mesh->Build(true);
		Mesh->PostEditChange();
		FAssetRegistryModule::AssetCreated(Mesh);
		AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>();
		Actor->GetStaticMeshComponent()->SetStaticMesh(Mesh);
		Actor->GetStaticMeshComponent()->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
		Actor->GetStaticMeshComponent()->SetCastShadow(false);
		Actor->SetActorEnableCollision(false);
		Actor->SetActorLabel(TEXT("Distant_") + Suffix);
		Actor->SetFolderPath(TEXT("DistantLand"));
		Actor->Tags.Add(TEXT("AshDistant"));
		Out.Add(Actor);
	}
	UE_LOG(LogAshImport, Display, TEXT("Distant land: %d chunks"), Out.Num());
	return Out;
}

// ---------------------------------------------------------------------------------------------
// Levels

// ---------------------------------------------------------------------------------------------
// Actors: creatures and NPCs as skeletal meshes (docs/importer.md "Actors", spec/nif.md §11)

bool FAshImporter::LoadNif(const std::string& ModelPath, ash::nif::NifFile& Out)
{
	const std::string Full = "meshes\\" + ash::bsa::BsaArchive::normalize(ModelPath);
	std::vector<uint8_t> Bytes;
	std::string Err;
	ash::nif::NifError NifErr;
	if (Archives.read(Full, Bytes, Err) && Out.parse(Bytes.data(), Bytes.size(), NifErr)) return true;
	UE_LOG(LogAshImport, Warning, TEXT("Mesh %s: %s%s"), *ToF(Full), UTF8_TO_TCHAR(Err.c_str()), UTF8_TO_TCHAR(NifErr.message.c_str()));
	return false;
}

USkeletalMesh* FAshImporter::BuildSkeletalMesh(const FString& PackageName, const ash::nif::SkinnedModel& Model, const FString& SkeletonName)
{
	const float S = Settings.UnitScale;

	// Reference skeleton. Unreal needs exactly one root, so a synthetic "AshRoot" (identity, at the actor's
	// origin) parents the file's root nodes; model bone i becomes Unreal bone i + 1.
	FReferenceSkeleton RefSkel;
	{
		FReferenceSkeletonModifier Mod(RefSkel, nullptr);
		Mod.Add(FMeshBoneInfo(TEXT("AshRoot"), TEXT("AshRoot"), INDEX_NONE), FTransform::Identity);
		for (const ash::nif::SkelBone& B : Model.bones)
		{
			const ash::nif::Transform Local = B.parent >= 0 ? Model.bones[size_t(B.parent)].refPose.inverse() * B.refPose : B.refPose;
			const FTransform T(AshConvert::Rotation(Local.rotation), Position(Local.translation, S), FVector(Local.scale));
			const FString Name = ToF(B.name);
			Mod.Add(FMeshBoneInfo(FName(*Name), Name, B.parent + 1), T);
		}
	}

	FMeshDescription Desc;
	FSkeletalMeshAttributes Attr(Desc);
	Attr.Register();
	auto Positions = Attr.GetVertexPositions();
	auto Normals = Attr.GetVertexInstanceNormals();
	auto UVs = Attr.GetVertexInstanceUVs();
	auto Colors = Attr.GetVertexInstanceColors();
	auto SlotNames = Attr.GetPolygonGroupMaterialSlotNames();
	auto Weights = Attr.GetVertexSkinWeights();
	UVs.SetNumChannels(1);

	TArray<FSkeletalMaterial> SkelMaterials;
	TMap<UMaterialInterface*, FPolygonGroupID> Groups;
	TArray<UE::AnimationCore::FBoneWeight> VW;
	for (const ash::nif::ModelPart& MP : Model.parts)
	{
		const ash::nif::MeshPart& P = MP.mesh;
		if (P.triangles.empty()) continue;
		UMaterialInterface* Mat = GetMeshMaterial(P.material);
		FPolygonGroupID Group;
		if (FPolygonGroupID* G = Groups.Find(Mat)) Group = *G;
		else
		{
			Group = Desc.CreatePolygonGroup();
			const FName Slot(*FString::Printf(TEXT("slot%d"), SkelMaterials.Num()));
			SlotNames[Group] = Slot;
			SkelMaterials.Add(FSkeletalMaterial(Mat, Slot, Slot));
			Groups.Add(Mat, Group);
		}
		TArray<FVertexInstanceID> Instances;
		Instances.Reserve(int32(P.positions.size()));
		const bool bHasNormals = P.normals.size() == P.positions.size();
		const bool bHasColors = P.colors.size() == P.positions.size();
		const bool bHasUV = !P.uvSets.empty() && P.uvSets[0].size() == P.positions.size();
		for (size_t I = 0; I < P.positions.size(); ++I)
		{
			const auto& V = P.positions[I];
			const FVertexID Vertex = Desc.CreateVertex();
			Positions[Vertex] = Position3f(V[0], V[1], V[2], S);
			VW.Reset();
			for (const auto& [Bone, W] : MP.weights[I]) VW.Add(UE::AnimationCore::FBoneWeight(FBoneIndexType(Bone + 1), W));
			Weights.Set(Vertex, VW);
			const FVertexInstanceID Inst = Desc.CreateVertexInstance(Vertex);
			Normals[Inst] = bHasNormals ? Direction3f(P.normals[I][0], P.normals[I][1], P.normals[I][2]) : FVector3f::UpVector;
			FVector2f UV = bHasUV ? FVector2f(P.uvSets[0][I][0], P.uvSets[0][I][1]) : FVector2f::ZeroVector;
			if (!FMath::IsFinite(UV.X) || !FMath::IsFinite(UV.Y)) UV = FVector2f::ZeroVector;
			UVs.Set(Inst, 0, UV);
			Colors[Inst] = bHasColors ? FVector4f(P.colors[I][0], P.colors[I][1], P.colors[I][2], P.colors[I][3]) : FVector4f(1, 1, 1, 1);
			Instances.Add(Inst);
		}
		for (const auto& T : P.triangles)
		{
			if (T[0] == T[1] || T[1] == T[2] || T[0] == T[2]) continue;
			if (T[0] >= Instances.Num() || T[1] >= Instances.Num() || T[2] >= Instances.Num()) continue;
			// Same winding rule as static meshes (spec/nif.md §8); mirrored parts were re-wound by the builder.
			Desc.CreateTriangle(Group, TArray<FVertexInstanceID>{Instances[T[0]], Instances[T[1]], Instances[T[2]]});
		}
	}
	if (Desc.Triangles().Num() == 0) return nullptr;

	UPackage* Package = MakePackage(PackageName);
	USkeletalMesh* Mesh = NewObject<USkeletalMesh>(Package, *AssetNameOf(PackageName), RF_Public | RF_Standalone);
	FStaticToSkeletalMeshConverter::FInitializationParams Params;
	Params.Materials = SkelMaterials;
	Params.bRecomputeNormals = false;
	Params.bRecomputeTangents = true;
	TArray<const FMeshDescription*> Descs{&Desc};
	if (!FStaticToSkeletalMeshConverter::InitializeSkeletalMeshFromMeshDescriptions(Mesh, Descs, RefSkel, Params))
	{
		UE_LOG(LogAshImport, Warning, TEXT("Skeletal mesh %s: conversion failed"), *PackageName);
		return nullptr;
	}

	USkeleton*& Skel = Skeletons.FindOrAdd(SkeletonName);
	if (!Skel)
	{
		const FString SkelPackage = Settings.ContentRoot / TEXT("Actors/Skeletons") / SkeletonName;
		Skel = NewObject<USkeleton>(MakePackage(SkelPackage), *AssetNameOf(SkelPackage), RF_Public | RF_Standalone);
		FAssetRegistryModule::AssetCreated(Skel);
	}
	if (!Skel->MergeAllBonesToBoneTree(Mesh))
		UE_LOG(LogAshImport, Warning, TEXT("Skeletal mesh %s: bone hierarchy does not match skeleton %s"), *PackageName, *SkeletonName);
	Mesh->SetSkeleton(Skel);
	if (!Skel->GetPreviewMesh()) Skel->SetPreviewMesh(Mesh);
	Mesh->PostEditChange();
	FAssetRegistryModule::AssetCreated(Mesh);
	++Stats.SkeletalMeshes;
	return Mesh;
}

USkeletalMesh* FAshImporter::ImportCreature(const ash::esm::BaseObject& Creature)
{
	if (Creature.model.empty()) return nullptr;
	const std::string Rel = ash::bsa::BsaArchive::normalize(Creature.model);
	const FString Key = ToF(Rel);
	if (USkeletalMesh** Found = SkeletalMeshes.Find(Key)) return *Found;
	SkeletalMeshes.Add(Key, nullptr);

	ash::nif::NifFile Nif;
	if (!LoadNif(Rel, Nif)) return nullptr;
	// The creature file is its own skeleton; its shapes bind to it by name (spec/nif.md §11.2).
	ash::nif::SkinnedModelBuilder Builder;
	Builder.setSkeleton(Nif, Rel);
	Builder.addMeshes(Nif, {}, Rel);
	std::vector<std::string> Warn;
	const ash::nif::SkinnedModel Model = Builder.build(&Warn);
	for (const std::string& W : Warn) UE_LOG(LogAshImport, Warning, TEXT("Creature %s: %s"), *ToF(Creature.id), *ToF(W));
	Stats.ActorWarnings += int32(Warn.size());

	const FString Name = SafePath(StripExtension(Key));
	USkeletalMesh* Mesh = BuildSkeletalMesh(Settings.ContentRoot / TEXT("Actors/Creatures") / Name, Model, TEXT("SK_") + FPaths::GetCleanFilename(Name));
	if (Mesh)
		MeshAnims.Add(Mesh, ImportActorAnims(Rel, TEXT("SK_") + FPaths::GetCleanFilename(Name)));
	SkeletalMeshes.Add(Key, Mesh);
	return Mesh;
}

USkeletalMesh* FAshImporter::ImportNpc(const ash::esm::BaseObject& Npc)
{
	const FString Key = TEXT("npc:") + ToF(ash::esm::toLowerAscii(Npc.id));
	if (USkeletalMesh** Found = SkeletalMeshes.Find(Key)) return *Found;
	SkeletalMeshes.Add(Key, nullptr);

	std::vector<std::string> Warn;
	const ash::esm::NpcLook Look = ash::esm::resolveNpc(Db, Npc, &Warn);
	ash::nif::NifFile SkelNif;
	if (!LoadNif(Look.skeleton, SkelNif)) return nullptr;
	ash::nif::SkinnedModelBuilder Builder;
	Builder.setSkeleton(SkelNif, Look.skeleton);
	for (const ash::esm::ActorPart& Part : Look.parts)
	{
		ash::nif::NifFile PartNif;
		if (!LoadNif(Part.model, PartNif)) continue;
		ash::nif::SkinnedModelBuilder::AddOptions O;
		O.attachBone = Part.node;
		O.mirrorX = Part.left;                       // only applies to rigid shapes (spec/nif.md §11.1)
		O.shapePrefix = std::string("Tri ") + Part.node;  // multi-slot skinned files (Skins.nif: chest + hands)
		Builder.addMeshes(PartNif, O, Part.model);
	}
	const ash::nif::SkinnedModel Model = Builder.build(&Warn);
	for (const std::string& W : Warn) UE_LOG(LogAshImport, Warning, TEXT("NPC %s: %s"), *ToF(Npc.id), *ToF(W));
	Stats.ActorWarnings += int32(Warn.size());

	const FString SkelName = TEXT("SK_") + FPaths::GetBaseFilename(SafePath(ToF(Look.skeleton)));
	USkeletalMesh* Mesh = BuildSkeletalMesh(Settings.ContentRoot / TEXT("Actors/NPC") / SafePath(ToF(Npc.id)), Model, SkelName);
	if (Mesh)
		MeshAnims.Add(Mesh, ImportActorAnims(Look.skeleton, SkelName));
	SkeletalMeshes.Add(Key, Mesh);
	return Mesh;
}

// ---------------------------------------------------------------------------------------------
// Animation (docs/importer.md "Animation", spec/nif.md §12)

FAshImporter::FActorAnims FAshImporter::ImportActorAnims(const std::string& SkeletonModel, const FString& SkeletonName)
{
	FActorAnims A;
	A.Idle = ImportClip(SkeletonModel, SkeletonName, "Idle").Seq;
	const FClip Walk = ImportClip(SkeletonModel, SkeletonName, "WalkForward");
	A.Walk = Walk.Seq;
	A.WalkSpeed = Walk.Speed;
	A.TurnLeft = ImportClip(SkeletonModel, SkeletonName, "TurnLeft").Seq;
	A.TurnRight = ImportClip(SkeletonModel, SkeletonName, "TurnRight").Seq;
	for (int32 I = 0; I < 8; ++I)
		A.IdleVariants[I] = ImportClip(SkeletonModel, SkeletonName, TCHAR_TO_UTF8(*FString::Printf(TEXT("Idle%d"), I + 2)), true).Seq;
	// Combat clips (M5). Creatures: Attack1..3. Humanoids: attacks inside the weapon groups (text-key sub-ranges).
	A.Run = ImportClip(SkeletonModel, SkeletonName, "RunForward");
	A.Hit = ImportClip(SkeletonModel, SkeletonName, "Hit1", true).Seq;
	A.Death = ImportClip(SkeletonModel, SkeletonName, "Death1", true).Seq;
	A.Knockdown = ImportClip(SkeletonModel, SkeletonName, "Knockdown", true).Seq;
	static const char* const Subs[3] = {"Chop", "Slash", "Thrust"};
	for (int32 I = 0; I < 3; ++I)
	{
		A.Attacks[I] = ImportClip(SkeletonModel, SkeletonName, TCHAR_TO_UTF8(*FString::Printf(TEXT("Attack%d"), I + 1)), true);
		if (!A.Attacks[I].Seq) A.Attacks[I] = ImportClip(SkeletonModel, SkeletonName, "WeaponOneHand", true, Subs[I]);
		A.HandToHand[I] = ImportClip(SkeletonModel, SkeletonName, "HandToHand", true, Subs[I]);
		A.TwoHand[I] = ImportClip(SkeletonModel, SkeletonName, "WeaponTwoHand", true, Subs[I]);
	}
	A.Idle1h = ImportClip(SkeletonModel, SkeletonName, "Idle1h").Seq;
	A.IdleHh = ImportClip(SkeletonModel, SkeletonName, "Idlehh").Seq;
	A.Idle2c = ImportClip(SkeletonModel, SkeletonName, "Idle2c").Seq;
	return A;
}

FAshImporter::FClip FAshImporter::ImportClip(const std::string& SkeletonModel, const FString& SkeletonName, const char* ClipName, bool bWhole, const char* Sub)
{
	const FString AssetName = Sub ? FString(ClipName) + TEXT("_") + FString(Sub) : FString(ClipName);
	const FString Key = SkeletonName + TEXT("/") + AssetName;
	if (const FClip* Found = Anims.Find(Key)) return *Found;
	Anims.Add(Key, FClip{});
	USkeleton** Skel = Skeletons.Find(SkeletonName);
	if (!Skel || !*Skel) return {};

	// Animation file: same folder, "x" + skeleton file name, .kf (spec/nif.md §12.1).
	const std::string Norm = ash::bsa::BsaArchive::normalize(SkeletonModel);
	const size_t Slash = Norm.find_last_of('\\');
	const std::string Dir = Slash == std::string::npos ? "" : Norm.substr(0, Slash + 1);
	std::string File = Slash == std::string::npos ? Norm : Norm.substr(Slash + 1);
	if (const size_t Dot = File.find_last_of('.'); Dot != std::string::npos) File.resize(Dot);
	ash::nif::NifFile KfNif, SkelNif;
	if (!LoadNif(Dir + "x" + File + ".kf", KfNif) || !LoadNif(SkeletonModel, SkelNif)) return {};
	const ash::nif::Animation Anim = ash::nif::extractAnimation(KfNif);
	float T0 = -1.f, T1 = -1.f, THit = -1.f;
	if (Sub)
	{
		// Attack inside a weapon group (spec/nif.md §12.1): "<Group>: <Sub> Start" .. "<Sub> Small Follow Stop".
		const FString S(Sub);
		for (const ash::nif::AnimEvent& E : Anim.events)
		{
			if (!FString(E.group.c_str()).Equals(ClipName, ESearchCase::IgnoreCase)) continue;
			const FString Ev(E.event.c_str());
			if (T0 < 0.f && Ev.Equals(S + TEXT(" Start"), ESearchCase::IgnoreCase)) T0 = E.time;
			else if (T0 >= 0.f && THit < 0.f && Ev.Equals(S + TEXT(" Hit"), ESearchCase::IgnoreCase)) THit = E.time;
			else if (T0 >= 0.f && (Ev.Equals(S + TEXT(" Small Follow Stop"), ESearchCase::IgnoreCase) || Ev.Equals(S + TEXT(" Stop"), ESearchCase::IgnoreCase))) { T1 = E.time; break; }
		}
	}
	else
	{
		const ash::nif::AnimClip* Clip = Anim.findClip(ClipName);
		if (!Clip) return {};
		// With loop markers only the loop part is kept, so the sequence can repeat seamlessly (I).
		ash::nif::clipLoopRange(*Clip, T0, T1);
		if (bWhole) { T0 = Clip->start; T1 = Clip->stop; }
		for (const ash::nif::AnimEvent& E : Anim.events)
			if (E.time >= T0 && E.time <= T1 && FString(E.group.c_str()).Equals(ClipName, ESearchCase::IgnoreCase) && FString(E.event.c_str()).Equals(TEXT("Hit"), ESearchCase::IgnoreCase)) { THit = E.time; break; }
	}
	if (T0 < 0.f || T1 <= T0) return {};
	constexpr int32 Fps = 30;
	const int32 Frames = FMath::Max(1, FMath::CeilToInt((T1 - T0) * Fps));

	// Stored local transforms of the skeleton file are the rest values for channels without keys.
	ash::nif::SkinnedModelBuilder B;
	B.setSkeleton(SkelNif, SkeletonModel);
	const ash::nif::SkinnedModel Rest = B.build();

	// Root motion (spec/nif.md §12.4): the root bone's displacement across the loop is removed linearly, so the
	// sequence plays in place (sway and bob stay) and the actor is moved by code at the matching speed.
	std::vector<std::string> Names;
	std::vector<int> Parents;
	for (const auto& Bone : Rest.bones) { Names.push_back(Bone.name); Parents.push_back(Bone.parent); }
	const int RootBone = ash::nif::rootMotionBone(Anim, Names, Parents);
	ash::nif::Vec3 Drift{0, 0, 0};
	if (RootBone >= 0) Drift = ash::nif::trackDisplacement(*Anim.findTrack(Names[size_t(RootBone)]), T0, T1);
	const float S = Settings.UnitScale;
	FClip Out;
	Out.HitTime = THit >= 0.f ? THit - T0 : -1.f;
	Out.Speed = std::sqrt(Drift[0] * Drift[0] + Drift[1] * Drift[1]) / (T1 - T0) * S;

	const FString Package = Settings.ContentRoot / TEXT("Actors/Animations") / SkeletonName / AssetName;
	UAnimSequence* Seq = NewObject<UAnimSequence>(MakePackage(Package), *AssetNameOf(Package), RF_Public | RF_Standalone);
	Seq->SetSkeleton(*Skel);
	IAnimationDataController& C = Seq->GetController();
	C.InitializeModel();
	C.OpenBracket(FText::FromString(TEXT("Ash import")), false);
	C.SetFrameRate(FFrameRate(Fps, 1), false);
	C.SetNumberOfFrames(FFrameNumber(Frames), false);
	const FReferenceSkeleton& Ref = (*Skel)->GetReferenceSkeleton();
	for (int32 BI = 0; BI < Ref.GetRawBoneNum(); ++BI)
	{
		const FName BoneName = Ref.GetBoneName(BI);
		TArray<FVector3f> Pos;
		TArray<FQuat4f> Rot;
		TArray<FVector3f> Scl;
		const int32 RI = Rest.findBone(TCHAR_TO_UTF8(*BoneName.ToString()));
		if (RI < 0)  // AshRoot: identity
		{
			Pos.Init(FVector3f::ZeroVector, Frames + 1);
			Rot.Init(FQuat4f::Identity, Frames + 1);
			Scl.Init(FVector3f::OneVector, Frames + 1);
		}
		else
		{
			const ash::nif::Transform& RestLocal = Rest.bones[size_t(RI)].local;
			const ash::nif::AnimTrack* Track = Anim.findTrack(Rest.bones[size_t(RI)].name);
			for (int32 F = 0; F <= Frames; ++F)
			{
				const float T = FMath::Min(T0 + float(F) / Fps, T1);
				ash::nif::Transform L = Track ? ash::nif::sampleTrack(*Track, T, RestLocal) : RestLocal;
				if (RI == RootBone)
				{
					const float U = (T - T0) / (T1 - T0);
					for (int K = 0; K < 3; ++K) L.translation[size_t(K)] -= Drift[size_t(K)] * U;
				}
				Pos.Add(FVector3f(Position(L.translation, S)));
				Rot.Add(FQuat4f(AshConvert::Rotation(L.rotation)));
				Scl.Add(FVector3f(L.scale));
			}
		}
		C.AddBoneCurve(BoneName, false);
		C.SetBoneTrackKeys(BoneName, Pos, Rot, Scl, false);
	}
	C.NotifyPopulated();
	C.CloseBracket(false);
	// Sound events (spec/nif.md §12.1): SoundGen keys inside the sampled range become notifies. A key exactly at
	// the loop end is moved to the start, where the loop repeats it (I).
	for (const ash::nif::AnimEvent& E : Anim.events)
	{
		const std::optional<ash::nif::SoundGenEvent> SG = ash::nif::parseSoundGenEvent(E);
		if (!SG) continue;
		float T = E.time - T0;
		if (FMath::IsNearlyEqual(E.time, T1, 1e-3f)) T = 0.f;
		else if (E.time < T0 || E.time >= T1) continue;
		UAshSoundGenNotify* N = NewObject<UAshSoundGenNotify>(Seq);
		N->Kind = EAshSoundGen(SG->type);
		N->Volume = SG->volume;
		N->Pitch = SG->pitch;
		FAnimNotifyEvent& NE = Seq->Notifies.AddDefaulted_GetRef();
		NE.Notify = N;
		NE.NotifyName = FName(*N->GetNotifyName_Implementation());
		NE.Link(Seq, T);
		NE.TriggerTimeOffset = GetTriggerTimeOffsetForType(Seq->CalculateOffsetForNotify(T));
		++Stats.SoundNotifies;
	}
	Seq->RefreshCacheData();
	Seq->PostEditChange();
	FAssetRegistryModule::AssetCreated(Seq);
	Out.Seq = Seq;
	Anims.Add(Key, Out);
	++Stats.Animations;
	return Out;
}

// ---------------------------------------------------------------------------------------------
// Sounds (docs/importer.md "Sounds and footsteps", spec/esm.md §4.8)

USoundWave* FAshImporter::ImportSound(const std::string& SoundId)
{
	const FString Key = ToF(ash::esm::toLowerAscii(SoundId));
	if (USoundWave** Found = Sounds.Find(Key)) return *Found;
	Sounds.Add(Key, nullptr);
	const ash::esm::SoundData* S = Db.findSound(SoundId);
	if (!S) { ++Stats.MissingSounds; return nullptr; }
	FString Rel = ToF(S->file);
	Rel.ReplaceInline(TEXT("\\"), TEXT("/"));
	// Found through the file system, so case does not matter on any platform (spec/vfs.md §2). Unreal's importer needs
	// a file on disk: sounds are loose files in every known release.
	ash::vfs::Hit SoundHit;
	const FString File = Archives.find("sound/" + S->file, SoundHit) ? UTF8_TO_TCHAR(SoundHit.layer->diskPath(SoundHit.ref).c_str()) : FString();
	if (File.IsEmpty()) { ++Stats.MissingSounds; return nullptr; }

	// Imported with Unreal's own WAV importer; the path keeps the original folders (Fx/FOOT/walkl_br).
	const FString Dest = Settings.ContentRoot / TEXT("Sound") / FPaths::GetPath(SafePath(Rel));
	UAssetImportTask* Task = NewObject<UAssetImportTask>();
	Task->Filename = File;
	Task->DestinationPath = Dest;
	Task->DestinationName = FPaths::GetBaseFilename(SafePath(Rel));
	Task->bAutomated = true;
	Task->bReplaceExisting = true;
	Task->bSave = false;
	FAssetToolsModule::GetModule().Get().ImportAssetTasks({Task});
	USoundWave* Wave = nullptr;
	for (UObject* O : Task->GetObjects())
		if ((Wave = Cast<USoundWave>(O))) break;
	if (!Wave) { ++Stats.MissingSounds; return nullptr; }
	Wave->Volume = float(S->volume) / 255.f;
	Wave->AttenuationSettings = ActorAttenuation();
	Wave->PostEditChange();
	Packages.AddUnique(Wave->GetPackage());  // saved with the rest (SaveAll)
	Sounds.Add(Key, Wave);
	++Stats.Sounds;
	return Wave;
}

void FAshImporter::ImportPlayerSounds()
{
	if (bPlayerSoundsDone) return;
	bPlayerSoundsDone = true;
	// The player's footsteps are bare until equipment exists (spec/esm.md §4.11 rules applied to the player, I);
	// swimming uses "Swim Left/Right", wading the shared water steps, landing DefaultLand and DefaultLandWater.
	const FString Package = Settings.ContentRoot / TEXT("Sound/PlayerSounds");
	UAshSoundSet* Set = NewObject<UAshSoundSet>(MakePackage(Package), *AssetNameOf(Package), RF_Public | RF_Standalone);
	Set->Sounds.SetNum(int32(EAshSoundGen::Count));
	Set->Sounds[int32(EAshSoundGen::LeftFoot)] = ImportSound(ash::esm::footstepSound(ash::esm::FootstepClass::Bare, true));
	Set->Sounds[int32(EAshSoundGen::RightFoot)] = ImportSound(ash::esm::footstepSound(ash::esm::FootstepClass::Bare, false));
	Set->Sounds[int32(EAshSoundGen::SwimLeft)] = ImportSound("Swim Left");
	Set->Sounds[int32(EAshSoundGen::SwimRight)] = ImportSound("Swim Right");
	Set->Sounds[int32(EAshSoundGen::Land)] = ImportSound("DefaultLand");
	Set->WadeLeft = ImportSound("FootWaterLeft");
	Set->WadeRight = ImportSound("FootWaterRight");
	Set->Splash = ImportSound("DefaultLandWater");
	FAssetRegistryModule::AssetCreated(Set);
	Packages.AddUnique(Set->GetPackage());
}

USoundAttenuation* FAshImporter::ActorAttenuation()
{
	if (Attenuation) return Attenuation;
	// One attenuation for actor sounds (I): full volume within 2 m, silent beyond 25 m. SOUN ranges are mostly 0
	// (engine default) and their units are not known yet (spec/esm.md §4.8).
	const FString Package = Settings.ContentRoot / TEXT("Sound/SA_Actor");
	Attenuation = NewObject<USoundAttenuation>(MakePackage(Package), *AssetNameOf(Package), RF_Public | RF_Standalone);
	Attenuation->Attenuation.bAttenuate = true;
	Attenuation->Attenuation.bSpatialize = true;
	Attenuation->Attenuation.AttenuationShape = EAttenuationShape::Sphere;
	Attenuation->Attenuation.AttenuationShapeExtents = FVector(200.f, 0.f, 0.f);
	Attenuation->Attenuation.FalloffDistance = 2300.f;
	FAssetRegistryModule::AssetCreated(Attenuation);
	return Attenuation;
}

void FAshImporter::AddLoopSound(AActor* A, const std::string& SoundId)
{
	USoundWave* Wave = ImportSound(SoundId);
	const ash::esm::SoundData* SD = Db.findSound(SoundId);
	if (!Wave || !SD) return;
	Wave->bLooping = true;  // light sounds are only used as loops (fire, lava, Dwemer machinery)
	UAudioComponent* C = NewObject<UAudioComponent>(A, TEXT("LoopSound"));
	C->SetupAttachment(A->GetRootComponent());
	C->SetSound(Wave);
	C->VolumeMultiplier = SD->volume / 255.f;
	C->bAutoActivate = true;
	// SOUN ranges (units unknown, spec/esm.md §4.8). Guess (I): full volume within min x 50 cm, silent at
	// max x 100 cm, clamped to 5-50 m; ranges of 0 use the actor attenuation (2 m, 25 m).
	if (SD->maxRange > 0)
	{
		C->bOverrideAttenuation = true;
		C->AttenuationOverrides = ActorAttenuation()->Attenuation;
		const float Inner = SD->minRange * 50.f;
		const float Outer = FMath::Clamp(SD->maxRange * 100.f, 500.f, 5000.f);
		C->AttenuationOverrides.AttenuationShapeExtents = FVector(Inner, 0.f, 0.f);
		C->AttenuationOverrides.FalloffDistance = FMath::Max(Outer - Inner, 100.f);
	}
	A->AddInstanceComponent(C);
	C->RegisterComponent();
	++Stats.LoopSounds;
}

AActor* FAshImporter::AddWaterPlane(UWorld* World, const FString& PackageName, float X0, float Y0, float X1, float Y1, float Level)
{
	// Placeholder plane (raw units) with the first frame of the original animated water texture, one repeat per
	// 1024 units. Tagged "AshWater": the player swims below its top (docs/importer.md "Player").
	ash::nif::MeshPart Water;
	Water.positions = {{X0, Y0, Level}, {X1, Y0, Level}, {X1, Y1, Level}, {X0, Y1, Level}};
	Water.normals.assign(4, {0, 0, 1});
	Water.uvSets = {{{0, 0}, {(X1 - X0) / 1024.f, 0}, {(X1 - X0) / 1024.f, (Y1 - Y0) / 1024.f}, {0, (Y1 - Y0) / 1024.f}}};
	Water.triangles = {{0, 1, 2}, {0, 2, 3}};  // counter-clockwise from above
	Water.material.baseTexture = "water\\water00.dds";
	Water.material.hasAlphaProperty = true;
	Water.material.alphaFlags = AlphaBlend;
	Water.material.alpha = 0.7f;
	AActor* WaterActor = nullptr;
	if (UStaticMesh* WaterMesh = BuildStaticMesh(PackageName, {&Water}, false))
	{
		AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>();
		Actor->GetStaticMeshComponent()->SetStaticMesh(WaterMesh);
		Actor->GetStaticMeshComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Actor->SetActorLabel(TEXT("Water"));
		Actor->Tags.Add(TEXT("AshWater"));
		WaterActor = Actor;
		// The depth-faded water master with the original water texture as detail (docs/importer.md "Water").
		if (!WaterMaterial)
		{
			EnsureMasterMaterials();
			const FString MIName = Settings.ContentRoot / TEXT("Materials") / TEXT("MI_Water");
			UMaterialInstanceConstant* MI = NewObject<UMaterialInstanceConstant>(MakePackage(MIName), *AssetNameOf(MIName), RF_Public | RF_Standalone);
			MI->SetParentEditorOnly(MasterWater);
			if (UTexture2D* T = ImportTexture("water\\water00.dds")) MI->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("BaseTexture")), T);
			MI->PostEditChange();
			FAssetRegistryModule::AssetCreated(MI);
			WaterMaterial = MI;
		}
		Actor->GetStaticMeshComponent()->SetMaterial(0, WaterMaterial);
		// The profile, not just the enabled flag: the mesh's own body setup otherwise still blocks traces and the player.
		Actor->GetStaticMeshComponent()->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
		Actor->SetActorEnableCollision(false);
	}
	return WaterActor;
}

void FAshImporter::AddActorCapsule(AActor* A, USkeletalMesh* Mesh)
{
	// Blocks the player (docs/importer.md "Player"). Sized from the mesh's bounds in mesh space, so the actor's
	// race or creature scale applies through the component hierarchy. Ignores the visibility and camera channels:
	// ground and wall traces (wander, doors) look past actors.
	const FBox B = Mesh->GetImportedBounds().GetBox();
	const FVector Ext = B.GetExtent();
	UCapsuleComponent* C = NewObject<UCapsuleComponent>(A, TEXT("Collision"));
	const float Radius = FMath::Clamp(float(FMath::Min(Ext.X, Ext.Y)) * 0.8f, 28.f, 250.f);
	C->InitCapsuleSize(Radius, FMath::Max(Radius, float(Ext.Z)));
	C->SetupAttachment(A->GetRootComponent());
	C->SetRelativeLocation(B.GetCenter());
	C->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	C->SetCollisionObjectType(ECC_Pawn);
	C->SetCollisionResponseToAllChannels(ECR_Block);
	C->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
	C->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	C->SetCanEverAffectNavigation(false);
	A->AddInstanceComponent(C);
	C->RegisterComponent();
	// The skeletal mesh itself has no physics asset; make sure it does not collide on its own.
	if (USkeletalMeshComponent* SC = Cast<USkeletalMeshComponent>(A->GetRootComponent())) SC->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void FAshImporter::AddSoundGen(AActor* A, const ash::esm::BaseObject& Actor)
{
	TArray<TObjectPtr<USoundBase>> List;
	List.SetNum(int32(EAshSoundGen::Count));
	using ash::esm::SoundGenType;
	if (Actor.type == ash::esm::BaseType::Npc)
	{
		// NPCs: footsteps by boots weight class (spec/esm.md §4.11); swimming and landing use the shared sounds (I).
		const ash::esm::FootstepClass FC = ash::esm::npcFootstepClass(Db, Actor);
		List[int32(EAshSoundGen::LeftFoot)] = ImportSound(ash::esm::footstepSound(FC, true));
		List[int32(EAshSoundGen::RightFoot)] = ImportSound(ash::esm::footstepSound(FC, false));
		List[int32(EAshSoundGen::SwimLeft)] = ImportSound("FootWaterLeft");
		List[int32(EAshSoundGen::SwimRight)] = ImportSound("FootWaterRight");
	}
	else
	{
		// Creatures: SNDG for the creature, its sound-generator creature, or the DEFAULT set (spec/esm.md §4.9).
		// Flyers (flag 0x20) get no footsteps: their animations carry Left/Right keys, but they are in the air (I).
		const bool bFlies = Actor.actor && (Actor.actor->flags & 0x20);
		for (int32 I = 0; I < int32(EAshSoundGen::Count); ++I)
		{
			if (bFlies && (I == int32(EAshSoundGen::LeftFoot) || I == int32(EAshSoundGen::RightFoot))) continue;
			if (const ash::esm::SoundData* S = Db.findCreatureSound(Actor, SoundGenType(I))) List[I] = ImportSound(S->id);
		}
	}
	bool bAny = false;
	for (const auto& S : List) bAny |= S != nullptr;
	if (!bAny) return;
	UAshSoundGenComponent* G = NewObject<UAshSoundGenComponent>(A, TEXT("SoundGen"));
	G->Sounds = List;
	A->AddInstanceComponent(G);
	G->RegisterComponent();
}

// ---------------------------------------------------------------------------------------------
// Doors (docs/importer.md "Doors", spec/esm.md §5.3 DODT/DNAM)

FTransform FAshImporter::DoorArrival(const ash::esm::DoorDestination& D) const
{
	// Pawn 100 cm above the stored point; yaw from the stored z rotation (clockwise from north, spec/esm.md §5.3).
	const FVector Loc = Position(D.pos, Settings.UnitScale) + FVector(0, 0, 100);
	return FTransform(FRotator(0.f, FMath::RadiansToDegrees(D.rot[2]) - 90.f, 0.f), Loc);
}

void FAshImporter::AddDoor(AActor* A, const ash::esm::CellRef& Ref, const ash::esm::BaseObject& Base)
{
	UAshDoorComponent* C = NewObject<UAshDoorComponent>(A, TEXT("Door"));
	// Lock and trap (REFR FLTV / KNAM / TNAM, spec/esm.md §5.2).
	C->LockLevel = FMath::Clamp(Ref.lockLevel.value_or(0), 0, 100);
	C->KeyId = ToF(Ref.key);
	C->TrapSpell = ToF(Ref.trap);
	if (C->LockLevel > 0)
	{
		C->LockedSound = ImportSound("LockedDoor");
		C->UnlockSound = ImportSound("Open Lock");
		++Stats.LockedDoors;
	}
	if (!Base.sound.empty()) C->OpenSound = ImportSound(Base.sound);
	if (!Base.closeSound.empty()) C->CloseSound = ImportSound(Base.closeSound);
	if (!Ref.door)
	{
		// Swinging door: it rotates at run time, so its mesh must be movable.
		C->bSwing = true;
		if (auto* SM = A->FindComponentByClass<UStaticMeshComponent>()) SM->SetMobility(EComponentMobility::Movable);
		A->SetActorEnableCollision(true);
		A->AddInstanceComponent(C);
		C->RegisterComponent();
		++Stats.SwingDoors;
		return;
	}
	const ash::esm::DoorDestination& D = *Ref.door;
	const FTransform T = DoorArrival(D);
	C->DestLocation = T.GetLocation();
	C->DestYaw = float(T.Rotator().Yaw);
	if (D.cell.empty())
	{
		C->DestGrid = FIntPoint(FMath::FloorToInt(D.pos[0] / ash::esm::kCellSize), FMath::FloorToInt(D.pos[1] / ash::esm::kCellSize));
		C->DestCellName = FString::Printf(TEXT("exterior %d,%d"), C->DestGrid.X, C->DestGrid.Y);
	}
	else
	{
		C->DestMap = Settings.ContentRoot / TEXT("Maps") / TEXT("Interiors") / SafePath(ToF(D.cell));
		C->DestCellName = ToF(D.cell);
	}
	A->AddInstanceComponent(C);
	C->RegisterComponent();
	++Stats.Doors;
}

void FAshImporter::PlaceCellRefs(UWorld* World, const ash::esm::MergedCell& Cell, const FString& Folder)
{
	using ash::esm::BaseType;
	const float S = Settings.UnitScale;
	const FString CellName = Cell.header.isInterior() ? ToF(Cell.header.name) : FString::Printf(TEXT("%d,%d"), Cell.header.gridX, Cell.header.gridY);
	for (const ash::esm::PlacedRef& P : Cell.refs)
	{
		const ash::esm::CellRef& Ref = P.ref;
		const ash::esm::BaseObject* Base = Db.findBase(Ref.baseId);
		if (!Base) { ++Stats.SkippedRefs; continue; }
		// Actors: skeletal meshes playing their idle, wandering where AI_W allows. Leveled creature lists resolve
		// deterministically (ash::esm::resolveLeveledCreature).
		if (Base->type == BaseType::Npc || Base->type == BaseType::Creature || Base->type == BaseType::LeveledCreature)
		{
			const ash::esm::BaseObject* Actor = Base->type == BaseType::LeveledCreature ? ash::esm::resolveLeveledCreature(Db, *Base) : Base;
			USkeletalMesh* Mesh = nullptr;
			FVector Scale(Ref.scale);
			if (Actor && Actor->type == BaseType::Npc)
			{
				Mesh = ImportNpc(*Actor);
				// Race height and weight (I): height along z, weight along x and y.
				const ash::esm::NpcLook Look = ash::esm::resolveNpc(Db, *Actor);
				Scale *= FVector(Look.weight, Look.weight, Look.height);
			}
			else if (Actor && Actor->type == BaseType::Creature)
			{
				Mesh = ImportCreature(*Actor);
				if (Actor->actor) Scale *= Actor->actor->scale;
			}
			if (!Mesh) { ++Stats.SkippedRefs; continue; }
			FActorSpawnParameters Params;
			Params.bNoFail = true;
			ASkeletalMeshActor* A = World->SpawnActor<ASkeletalMeshActor>(Position(Ref.pos, S), FRotator::ZeroRotator, Params);
			A->SetActorRotation(AshConvert::Rotation(ash::esm::refRotationMatrix(Ref.rot)));
			A->SetActorScale3D(Scale);
			A->GetSkeletalMeshComponent()->SetSkeletalMeshAsset(Mesh);
			const FActorAnims* Anims_ = MeshAnims.Find(Mesh);
			if (Anims_ && Anims_->Idle)
			{
				UAnimSequence* const* Idle = &Anims_->Idle;
				// Loop the idle from a random point so neighbours do not move in step.
				USkeletalMeshComponent* SC = A->GetSkeletalMeshComponent();
				SC->SetAnimationMode(EAnimationMode::AnimationSingleNode);
				SC->AnimationData.AnimToPlay = *Idle;
				SC->AnimationData.bSavedLooping = true;
				SC->AnimationData.bSavedPlaying = true;
				SC->AnimationData.SavedPosition = FMath::FRandRange(0.f, (*Idle)->GetPlayLength());
			}
			// Swimming (0x10) and flying (0x20) creatures keep their stored height (spec/esm.md §4.2).
			const bool bAirOrWater = Actor->type == BaseType::Creature && Actor->actor && (Actor->actor->flags & 0x30);
			if (!bAirOrWater) PendingSnap.Add({A, Ref.pos});
			// Wandering (docs/importer.md "Walking"): AI_W distance from the start point; flyers and swimmers stay put.
			if (Anims_ && Anims_->Idle && !bAirOrWater)
			{
				UAshWanderComponent* W = NewObject<UAshWanderComponent>(A, TEXT("Wander"));
				W->Idle = Anims_->Idle;
				W->Walk = Anims_->Walk;
				W->WalkSpeed = Anims_->WalkSpeed;
				W->TurnLeft = Anims_->TurnLeft;
				W->TurnRight = Anims_->TurnRight;
				for (int32 I = 0; I < 8; ++I)
				{
					W->IdleVariants.Add(Anims_->IdleVariants[I]);
					W->IdleChances.Add(Actor->actor && Actor->actor->wanders ? Actor->actor->idleChances[I] : 0);
				}
				W->WanderDistance = Actor->actor && Actor->actor->wanders ? float(Actor->actor->wanderDistance) * S : 0.f;
				// Water: exteriors at height 0; interiors with the water flag (0x2) at their stored height (spec/esm.md).
				const ash::esm::Cell& CH = Cell.header;
				if (!CH.isInterior() || ((CH.flags & 0x2) && CH.waterHeight))
				{
					W->bHasWaterLevel = true;
					W->WaterLevel = (CH.isInterior() ? *CH.waterHeight : 0.f) * S;
				}
				A->AddInstanceComponent(W);
				W->RegisterComponent();
				if (W->WanderDistance > 0.f && W->Walk) ++Stats.Wanderers;
			}
			// Combat (M5, docs/importer.md §10.12): every actor with clips can fight, be hit and die.
			if (Anims_ && Anims_->Idle)
			{
				UAshCombatComponent* CC = NewObject<UAshCombatComponent>(A, TEXT("Combat"));
				CC->Run = Anims_->Run.Seq;
				CC->RunSpeed = Anims_->Run.Speed;
				CC->Hit = Anims_->Hit;
				CC->Death = Anims_->Death;
				CC->Knockdown = Anims_->Knockdown;
				for (int32 I = 0; I < 3; ++I)
				{
					CC->Attacks.Add(Anims_->Attacks[I].Seq);
					CC->AttackHitTimes.Add(Anims_->Attacks[I].HitTime);
					CC->HandToHand.Add(Anims_->HandToHand[I].Seq);
					CC->HandToHandHitTimes.Add(Anims_->HandToHand[I].HitTime);
					CC->TwoHand.Add(Anims_->TwoHand[I].Seq);
					CC->TwoHandHitTimes.Add(Anims_->TwoHand[I].HitTime);
				}
				CC->IdleOneHand = Anims_->Idle1h;
				CC->IdleHandToHand = Anims_->IdleHh;
				CC->IdleTwoHand = Anims_->Idle2c;
				CC->bCreature = Actor->type == BaseType::Creature;
				A->AddInstanceComponent(CC);
				CC->RegisterComponent();
				++Stats.Fighters;
			}
			AddSoundGen(A, *Actor);
			AddActorCapsule(A, Mesh);
			AddReference(A, Ref, *Base, CellName);
			A->SetActorLabel(ToF(Actor->id));
			A->SetFolderPath(FName(*(Folder / TEXT("Actors"))));
			++(Actor->type == BaseType::Npc ? Stats.Npcs : Stats.Creatures);
			++Stats.Actors;
			continue;
		}
		if (Base->type == BaseType::LeveledItem || Base->type == BaseType::BodyPart || Base->type == BaseType::Unknown)
		{
			++Stats.SkippedRefs;
			continue;
		}

		const FVector Location = Position(Ref.pos, S);
		const FQuat Rotation = AshConvert::Rotation(ash::esm::refRotationMatrix(Ref.rot));
		const FString Label = ToF(Base->id);
		const FName SubFolder(*(Folder / UTF8_TO_TCHAR(ash::esm::baseTypeName(Base->type))));

		// Logic markers (door, travel, north, prison...) use marker_*.nif: data for gameplay, not scenery.
		const std::string ModelLower = ash::esm::toLowerAscii(Base->model);
		if (ModelLower.rfind("marker_", 0) == 0)
		{
			++Stats.SkippedRefs;
			continue;
		}
		if (!Base->model.empty())
		{
			if (UStaticMesh* Mesh = ImportStaticMesh(Base->model))
			{
				FActorSpawnParameters Params;
				Params.bNoFail = true;
				AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(Location, Rotation.Rotator(), Params);
				Actor->SetActorRotation(Rotation);
				Actor->SetActorScale3D(FVector(Ref.scale));
				Actor->GetStaticMeshComponent()->SetStaticMesh(Mesh);
				Actor->SetActorLabel(Label);
				if (EditorOnlyMeshes.Contains(Mesh)) Actor->SetActorHiddenInGame(true);
				if (auto* G = GroundMeshes.Find(ToF("meshes\\" + ash::bsa::BsaArchive::normalize(Base->model))))
					Ground.addInstance(*G, Ref.pos, ash::esm::refRotationMatrix(Ref.rot), Ref.scale);
				Actor->SetFolderPath(SubFolder);
				if (Base->type == BaseType::Door) AddDoor(Actor, Ref, *Base);
				AddReference(Actor, Ref, *Base, CellName);
				++Stats.Actors;
			}
			else
				++Stats.SkippedRefs;
		}

		if (Base->type == BaseType::Light && Base->light && !(Base->light->flags & LightNegative))
		{
			const auto& LD = *Base->light;
			FActorSpawnParameters Params;
			Params.bNoFail = true;
			APointLight* Light = World->SpawnActor<APointLight>(Location, FRotator::ZeroRotator, Params);
			UPointLightComponent* C = Cast<UPointLightComponent>(Light->GetLightComponent());
			C->SetMobility(EComponentMobility::Stationary);
			C->SetLightColor(FColor(LD.r, LD.g, LD.b));
			C->SetAttenuationRadius(FMath::Max(1, LD.radius) * S * Ref.scale);
			// Gentle falloff across the light radius, like the original lights (I), instead of inverse-square,
			// which leaves hot spots on walls next to candles.
			C->bUseInverseSquaredFalloff = false;
			C->SetLightFalloffExponent(Settings.LightFalloffExponent);
			C->SetIntensityUnits(ELightUnits::Unitless);
			C->SetIntensity(Settings.LightBrightness);  // tuned visually (docs/importer.md)
			C->SetCastShadows(false);
			C->SetVisibility(!(LD.flags & LightOffByDefault));
			// Loop sound (LIGH SNAM, spec/esm.md §4.13), only for lights that start on.
			if (!Base->sound.empty() && !(LD.flags & LightOffByDefault)) AddLoopSound(Light, Base->sound);
			Light->SetActorLabel(Label + TEXT("_light"));
			AddReference(Light, Ref, *Base, CellName);
			Light->SetFolderPath(FName(*(Folder / TEXT("Lights"))));
			++Stats.Lights;
		}
	}
}

static UWorld* CreateLevel(const FString& PackageName, UPackage* Package)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Editor, false, FName(*FPackageName::GetLongPackageAssetName(PackageName)), Package);
	World->SetFlags(RF_Public | RF_Standalone);
	FAssetRegistryModule::AssetCreated(World);
	return World;
}

// ---------------------------------------------------------------------------------------------
// Interior environment (docs/importer.md "Lights and environment", spec/esm.md CELL AMBI)

namespace
{
// AMBI colours are stored as R, G, B, unused bytes (little-endian 0x00BBGGRR).
FLinearColor AmbiColour(uint32 V)
{
	return FLinearColor(FColor(uint8(V & 0xff), uint8((V >> 8) & 0xff), uint8((V >> 16) & 0xff)));
}
}

UTextureCube* FAshImporter::MakeAmbientCube(const FString& PackageName, FLinearColor Colour)
{
	// A uniform cubemap: the sky light then adds the same ambient from every direction, like the original's
	// flat ambient term (I).
	constexpr int32 Size = 16;
	UTextureCube* Cube = NewObject<UTextureCube>(MakePackage(PackageName), *AssetNameOf(PackageName), RF_Public | RF_Standalone);
	TArray<FFloat16Color> Pixels;
	Pixels.Init(FFloat16Color(Colour), Size * Size * 6);
	Cube->Source.Init(Size, Size, 6, 1, TSF_RGBA16F, reinterpret_cast<const uint8*>(Pixels.GetData()));
	Cube->SRGB = false;
	Cube->CompressionSettings = TC_HDR;
	Cube->MipGenSettings = TMGS_NoMipmaps;
	Cube->PostEditChange();
	FAssetRegistryModule::AssetCreated(Cube);
	return Cube;
}

void FAshImporter::BuildInteriorEnvironment(UWorld* World, const ash::esm::Cell& Header, const FString& CellName)
{
	// Defaults for cells without AMBI (I): a dim neutral ambient.
	FLinearColor Ambient(0.05f, 0.05f, 0.05f), Sunlight(0.f, 0.f, 0.f), Fog(0.1f, 0.1f, 0.1f);
	float FogDensity = 0.f;
	if (Header.ambient)
	{
		Ambient = AmbiColour(Header.ambient->ambient);
		Sunlight = AmbiColour(Header.ambient->sunlight);
		Fog = AmbiColour(Header.ambient->fog);
		FogDensity = Header.ambient->fogDensity;
	}

	// Readability floor (remaster rule): caves and tombs store ambients around 10-20 of 255, near black once
	// converted; lift them to a minimum luminance, keeping their colour cast.
	{
		const float Lum = Ambient.GetLuminance() * Settings.InteriorAmbientScale;
		if (Lum < Settings.InteriorMinAmbient)
		{
			const FLinearColor Base = Lum > 1e-5f ? Ambient : FLinearColor(1.f, 1.f, 1.f);
			const float BaseLum = Base.GetLuminance() * Settings.InteriorAmbientScale;
			Ambient = Base * (Settings.InteriorMinAmbient / FMath::Max(BaseLum, 1e-5f));
			Ambient.A = 1.f;
		}
	}
	// Ambient: sky light from a uniform cubemap of the cell's ambient colour.
	const FString CubePackage = Settings.ContentRoot / TEXT("Maps/Interiors/Ambient") / (SafePath(CellName) + TEXT("_ambient"));
	ASkyLight* Sky = World->SpawnActor<ASkyLight>();
	USkyLightComponent* SC = Sky->GetLightComponent();
	SC->SetMobility(EComponentMobility::Movable);
	SC->bRealTimeCapture = false;
	SC->SourceType = ESkyLightSourceType::SLS_SpecifiedCubemap;
	SC->Cubemap = MakeAmbientCube(CubePackage, Ambient);
	SC->SetIntensity(Settings.InteriorAmbientScale);
	SC->bLowerHemisphereIsBlack = false;
	Sky->SetActorLabel(TEXT("Ambient"));

	// "Sunlight": the original lights interiors with an unshadowed directional light of this colour (I). Kept
	// weak and shadowless so it tints rather than floods.
	if (Sunlight.GetLuminance() > 0.001f)
	{
		ADirectionalLight* Sun = World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-60.f, 45.f, 0.f));
		Sun->GetComponent()->SetMobility(EComponentMobility::Movable);
		Sun->GetComponent()->SetLightColor(Sunlight);
		Sun->GetComponent()->SetIntensity(Settings.InteriorSunlightLux);
		Sun->GetComponent()->SetCastShadows(false);
		Sun->SetActorLabel(TEXT("Interior sunlight"));
	}

	// Fog colour and density (density 0..1 as stored; the mapping to Unreal density is a guess).
	if (FogDensity > 0.f)
	{
		AExponentialHeightFog* F = World->SpawnActor<AExponentialHeightFog>();
		UExponentialHeightFogComponent* FC = F->GetComponent();
		FC->SetFogInscatteringColor(Fog);
		FC->SetFogDensity(0.002f * FogDensity);
		FC->SetFogHeightFalloff(0.001f);
		F->SetActorLabel(TEXT("Fog"));
	}

	// Fixed exposure: auto-exposure brightened dark rooms until they looked washed out.
	APostProcessVolume* PP = World->SpawnActor<APostProcessVolume>();
	PP->bUnbound = true;
	FPostProcessSettings& P = PP->Settings;
	P.bOverride_AutoExposureMethod = true;
	P.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
	P.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	P.AutoExposureApplyPhysicalCameraExposure = false;
	P.bOverride_AutoExposureBias = true;
	P.AutoExposureBias = Settings.InteriorExposureBias;
	PP->SetActorLabel(TEXT("Interior exposure"));
}

UWorld* FAshImporter::ImportInterior(const FString& CellName)
{
	const ash::esm::MergedCell* Cell = Db.findInterior(TCHAR_TO_UTF8(*CellName));
	if (!Cell)
	{
		UE_LOG(LogAshImport, Error, TEXT("No interior cell named '%s'"), *CellName);
		return nullptr;
	}
	const FString PackageName = Settings.ContentRoot / TEXT("Maps") / TEXT("Interiors") / SafePath(CellName);
	UWorld* World = CreateLevel(PackageName, MakePackage(PackageName));
	Ground = ash::esm::GroundQuery();
	PlaceCellRefs(World, *Cell, TEXT("Cell"));
	ImportPlayerSounds();

	BuildInteriorEnvironment(World, Cell->header, CellName);
	// Interior water (flag 0x2, height WHGT/INTV; spec/esm.md): a plane over the area the references cover, 20 m margin.
	if ((Cell->header.flags & 0x2) && Cell->header.waterHeight && !Cell->refs.empty())
	{
		float X0 = FLT_MAX, Y0 = FLT_MAX, X1 = -FLT_MAX, Y1 = -FLT_MAX;
		for (const ash::esm::PlacedRef& P : Cell->refs)
		{
			X0 = FMath::Min(X0, P.ref.pos[0]); X1 = FMath::Max(X1, P.ref.pos[0]);
			Y0 = FMath::Min(Y0, P.ref.pos[1]); Y1 = FMath::Max(Y1, P.ref.pos[1]);
		}
		AddWaterPlane(World, PackageName + TEXT("_water"), X0 - 1500.f, Y0 - 1500.f, X1 + 1500.f, Y1 + 1500.f, *Cell->header.waterHeight);
	}
	// Start where a load door into this cell puts the player (its DODT destination). Doors only: markers such as
	// PrisonMarker also carry DODT, and the census office one points outside its rooms.
	FVector StartLoc = FVector::ZeroVector;
	FRotator StartRot = FRotator::ZeroRotator;
	const std::string Wanted = ash::esm::toLowerAscii(TCHAR_TO_UTF8(*CellName));
	auto FindArrival = [&](const ash::esm::MergedCell& C) {
		for (const auto& P : C.refs)
			if (P.ref.door && ash::esm::toLowerAscii(P.ref.door->cell) == Wanted)
				if (const ash::esm::BaseObject* B = Db.findBase(P.ref.baseId); B && B->type == ash::esm::BaseType::Door &&
					ash::esm::toLowerAscii(B->model).rfind("marker_", 0) != 0)  // PrisonMarker is a DOOR with a marker model
			{
				const FTransform T = DoorArrival(*P.ref.door);
				StartLoc = T.GetLocation();
				StartRot = T.Rotator();
				UE_LOG(LogAshImport, Verbose, TEXT("Interior start from door %s in %s: %s"), *ToF(P.ref.baseId), *ToF(C.header.name), *StartLoc.ToString());
				return true;
			}
		return false;
	};
	bool bFound = false;
	for (const auto& [K, C] : Db.exteriors()) if ((bFound = FindArrival(C))) break;
	if (!bFound) for (const auto& [K, C] : Db.interiors()) if ((bFound = FindArrival(C))) break;
	// A new game starts below deck on the prison ship, woken by Jiub (the "chargen name" NPC): stand about a metre in
	// front of him, facing him (I: the original start point lies there).
	if (Wanted == "imperial prison ship")
		for (const ash::esm::PlacedRef& P : Cell->refs)
			if (ash::esm::toLowerAscii(P.ref.baseId) == "chargen name")
			{
				const float Th = P.ref.rot[2];
				ash::esm::DoorDestination D;
				D.pos = {P.ref.pos[0] + 100.f * FMath::Sin(Th), P.ref.pos[1] + 100.f * FMath::Cos(Th), P.ref.pos[2]};
				D.rot = {0.f, 0.f, Th + PI};
				const FTransform T = DoorArrival(D);
				StartLoc = T.GetLocation();
				StartRot = T.Rotator();
				break;
			}
	World->SpawnActor<APlayerStart>(StartLoc, StartRot);
	SnapActorsToGround(World);
	Worlds.Add(World);
	UE_LOG(LogAshImport, Display, TEXT("Interior '%s': %s"), *CellName, *Stats.ToString());
	return World;
}

// Terrain and references of one exterior cell, in folder Cell_<x>_<y>.
void FAshImporter::PlaceExteriorCell(UWorld* World, int32 X, int32 Y)
{
	const FString Folder = FString::Printf(TEXT("Cell_%d_%d"), X, Y);
	if (UStaticMesh* Terrain = BuildTerrainCell(X, Y))
	{
		AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>();
		Actor->GetStaticMeshComponent()->SetStaticMesh(Terrain);
		Actor->SetActorLabel(FString::Printf(TEXT("Land_%d_%d"), X, Y));
		Actor->SetFolderPath(FName(*(Folder / TEXT("Terrain"))));
	}
	if (const ash::esm::MergedCell* Cell = Db.findExterior(X, Y)) PlaceCellRefs(World, *Cell, Folder);
}

// A region's weather chances and ambient sounds (REGN, spec/esm.md §8), for AAshSky.
FAshRegionWeather FAshImporter::RegionWeather(const ash::esm::Region& Rg)
{
	FAshRegionWeather R;
	R.Name = ToF(Rg.name.empty() ? Rg.id : Rg.name);
	R.Chances.Init(0, int32(EAshWeather::Count));
	for (size_t I = 0; I < Rg.weatherChances.size() && I < size_t(EAshWeather::Count); ++I) R.Chances[int32(I)] = Rg.weatherChances[I];
	for (const ash::esm::RegionSound& RS : Rg.sounds)
		if (USoundWave* W = ImportSound(RS.sound)) { R.Sounds.Add(W); R.SoundChances.Add(RS.chance); }
	return R;
}

// Sun, moon, sky, fog, clouds, precipitation and weather sounds for an exterior level (no region yet).
AAshSky* FAshImporter::AddSky(UWorld* World)
{
	ImportPlayerSounds();

	// Sky, sun and moon, driven by the game clock through AAshSky (docs/importer.md "Time of day").
	ADirectionalLight* Sun = World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-40.f, 30.f, 0.f));
	Sun->SetActorLabel(TEXT("Sun"));
	Sun->SetMobility(EComponentMobility::Movable);
	Sun->GetComponent()->SetAtmosphereSunLight(true);
	Sun->GetComponent()->SetAtmosphereSunLightIndex(0);
	Sun->GetComponent()->SetIntensity(8.f);
	ADirectionalLight* Moon = World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-40.f, 210.f, 0.f));
	Moon->SetActorLabel(TEXT("Moon"));
	Moon->SetMobility(EComponentMobility::Movable);
	Moon->GetComponent()->SetAtmosphereSunLight(true);
	Moon->GetComponent()->SetAtmosphereSunLightIndex(1);
	Moon->GetComponent()->SetLightColor(FLinearColor(0.62f, 0.72f, 1.f));
	Moon->GetComponent()->SetIntensity(0.f);
	World->SpawnActor<ASkyAtmosphere>();
	ASkyLight* Sky = World->SpawnActor<ASkyLight>();
	Sky->GetLightComponent()->bRealTimeCapture = true;
	Sky->GetLightComponent()->SetMobility(EComponentMobility::Movable);
	AAshSky* Clock = World->SpawnActor<AAshSky>();
	Clock->SetActorLabel(TEXT("AshSky"));
	Clock->StartHour = Db.globalValue("GameHour", 9.f);
	Clock->TimeScale = Db.globalValue("TimeScale", 30.f);
	Clock->EditorHour = Clock->StartHour;
	Clock->Sun = Sun;
	Clock->Moon = Moon;
	Clock->SkyLight = Sky;
	{
		APostProcessVolume* PP = World->SpawnActor<APostProcessVolume>();
		PP->SetActorLabel(TEXT("ExteriorPostProcess"));
		PP->bUnbound = true;
		Clock->PostProcess = PP;
	}
	Clock->Apply(Clock->StartHour);
	// Fog and clouds; the weather itself comes from the region (SetRegion), REGN spec/esm.md §8.
	Clock->Fog = World->SpawnActor<AExponentialHeightFog>();
	Clock->Clouds = World->SpawnActor<AVolumetricCloud>();  // engine default cloud material; coverage set by AAshSky
	EnsureMasterMaterials();
	Clock->PrecipitationMaterial = MasterPrecipitation;
	// Weather loops (I: the SOUN ids the weather would use; Blight and the snow weathers reuse the ash storm wind).
	{
		const char* Loops[] = {nullptr, nullptr, nullptr, nullptr, "Rain", "rain heavy", "Ashstorm", "Ashstorm", nullptr, "Ashstorm"};
		Clock->WeatherLoops.Init(nullptr, int32(EAshWeather::Count));
		for (int32 I = 0; I < int32(EAshWeather::Count); ++I)
			if (Loops[I])
				if (USoundWave* W = ImportSound(Loops[I])) { W->bLooping = true; Clock->WeatherLoops[I] = W; }
		for (const char* T : {"Thunder0", "Thunder1", "Thunder2", "Thunder3"})
			if (USoundWave* W = ImportSound(T)) Clock->ThunderSounds.Add(W);
	}
	return Clock;
}

UWorld* FAshImporter::ImportExterior(int32 MinX, int32 MinY, int32 MaxX, int32 MaxY)
{
	const FString Name = FString::Printf(TEXT("Exterior_%d_%d_%d_%d"), MinX, MinY, MaxX, MaxY).Replace(TEXT("-"), TEXT("m"));
	const FString PackageName = Settings.ContentRoot / TEXT("Maps") / Name;
	UWorld* World = CreateLevel(PackageName, MakePackage(PackageName));
	Ground = ash::esm::GroundQuery();
	for (int32 Y = MinY; Y <= MaxY; ++Y)
		for (int32 X = MinX; X <= MaxX; ++X)
			if (const ash::esm::MergedLand* L = Db.findLand(X, Y)) Ground.addLand(L->land);
	const float S = Settings.UnitScale;

	for (int32 Y = MinY; Y <= MaxY; ++Y)
		for (int32 X = MinX; X <= MaxX; ++X) PlaceExteriorCell(World, X, Y);

	// Sea: the original renders water itself at height 0 (no mesh in the data).
	// Many shore vertices are exactly 0 (spec/units.md §3): sit the sea 10 units lower so the two surfaces do
	// not z-fight. Remaster choice; the original draws water at 0.
	AddWaterPlane(World, Settings.ContentRoot / TEXT("Maps") / (Name + TEXT("_water")),
		(MinX - 1) * ash::esm::kCellSize, (MinY - 1) * ash::esm::kCellSize,
		(MaxX + 2) * ash::esm::kCellSize, (MaxY + 2) * ash::esm::kCellSize, -10.f);

	// Weather (docs/importer.md "Weather"): the region of the area's centre cell.
	AAshSky* Clock = AddSky(World);
	if (const ash::esm::MergedCell* CC = Db.findExterior((MinX + MaxX) / 2, (MinY + MaxY) / 2))
		if (const ash::esm::Region* Rg = Db.findRegion(CC->header.region))
		{
			Clock->Regions.Add(RegionWeather(*Rg));
			Clock->SetRegion(0);
		}

	// A start point and a camera: above the area centre, set back to the south, looking down at it.
	const int32 CX = (MinX + MaxX) / 2, CY = (MinY + MaxY) / 2;
	float GroundRaw = 0.f;
	if (const ash::esm::MergedLand* CL = Db.findLand(CX, CY); CL && CL->land.hasHeights)
		GroundRaw = ash::esm::accumulateHeights(CL->land)[32 * ash::esm::kLandVerts + 32];
	const float CentreGround = GroundRaw * ash::esm::kLandHeightScale;
	const float MidX = (CX + 0.5f) * ash::esm::kCellSize, MidY = (CY + 0.5f) * ash::esm::kCellSize;
	const FVector Corner = Position({MidX, MidY - 6000.f, CentreGround + 3000.f}, S);
	const FVector Center = Position({MidX, MidY, CentreGround}, S);
	const FRotator Look = (Center - Corner).Rotation();
	World->SpawnActor<APlayerStart>(Corner, Look);
	ACameraActor* Cam = World->SpawnActor<ACameraActor>(Corner, Look);
	Cam->SetActorLabel(TEXT("OverviewCamera"));
	SnapActorsToGround(World);
	Worlds.Add(World);
	UE_LOG(LogAshImport, Display, TEXT("Exterior %s: %s"), *Name, *Stats.ToString());
	return World;
}

// Distant statics (docs/importer.md "Distant statics", remaster presentation, I): every exterior static whose mesh
// bounds radius times its scale is at least DistantStaticRadius, as an instance of one hierarchical instanced
// component per mesh in the persistent level. No collision, no shadows. The streamer hides a cell's instances
// while the real cell is visible.
void FAshImporter::BuildDistantStatics(UWorld* World, AAshWorldStreamer* Streamer)
{
	using ash::esm::BaseType;
	const float S = Settings.UnitScale;
	AActor* Holder = World->SpawnActor<AActor>();
	USceneComponent* Root = NewObject<USceneComponent>(Holder, TEXT("Root"));
	Holder->SetRootComponent(Root);
	Holder->AddInstanceComponent(Root);
	Root->RegisterComponent();
	Holder->SetActorLabel(TEXT("DistantStatics"));
	TMap<UStaticMesh*, int32> CompOf;
	int32 Instances = 0, Considered = 0;
	for (const auto& [K, C] : Db.exteriors())
	{
		const FIntPoint Cell(K.first, K.second);
		for (const ash::esm::PlacedRef& P : C.refs)
		{
			const ash::esm::CellRef& Ref = P.ref;
			const ash::esm::BaseObject* Base = Db.findBase(Ref.baseId);
			if (!Base || Base->type != BaseType::Static || Base->model.empty()) continue;
			if (ash::esm::toLowerAscii(Base->model).rfind("marker_", 0) == 0) continue;
			++Considered;
			UStaticMesh* Mesh = ImportStaticMesh(Base->model);
			if (!Mesh || EditorOnlyMeshes.Contains(Mesh)) continue;
			if (Mesh->GetBounds().SphereRadius * Ref.scale < DistantStaticRadius) continue;
			int32* Index = CompOf.Find(Mesh);
			if (!Index)
			{
				UHierarchicalInstancedStaticMeshComponent* Comp = NewObject<UHierarchicalInstancedStaticMeshComponent>(Holder);
				Comp->SetStaticMesh(Mesh);
				Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Comp->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
				Comp->SetCastShadow(false);
				Comp->SetMobility(EComponentMobility::Movable);  // instances are hidden and shown at run time
				Comp->SetupAttachment(Root);
				Holder->AddInstanceComponent(Comp);
				Comp->RegisterComponent();
				Index = &CompOf.Add(Mesh, Streamer->DistantComponents.Add(Comp));
			}
			const FTransform T(AshConvert::Rotation(ash::esm::refRotationMatrix(Ref.rot)), Position(Ref.pos, S), FVector(Ref.scale));
			UHierarchicalInstancedStaticMeshComponent* Comp = Streamer->DistantComponents[*Index];
			FAshCellInstances& CI = Streamer->DistantCells.FindOrAdd(Cell);
			CI.Components.Add(*Index);
			CI.Instances.Add(Comp->AddInstance(T, /*bWorldSpace*/ true));
			CI.Transforms.Add(T);
			++Instances;
		}
	}
	UE_LOG(LogAshImport, Display, TEXT("Distant statics: %d instances of %d meshes (of %d static references, radius >= %.0f cm)"),
		Instances, Streamer->DistantComponents.Num(), Considered, DistantStaticRadius);
}

// Streamed world (docs/importer.md "Streamed world"): one level per cell that has land or references, saved in
// batches to bound memory, then the persistent level with the sky, the sea and the streamer. Cells outside the
// range keep whatever an earlier import wrote, so the world can be imported in pieces.
void FAshImporter::ImportWorld(int32 MinX, int32 MinY, int32 MaxX, int32 MaxY, bool bCells)
{
	const float S = Settings.UnitScale;
	const double T0 = FPlatformTime::Seconds();
	int32 Cells = 0;
	for (int32 Y = MinY; Y <= MaxY; ++Y)
		for (int32 X = MinX; X <= MaxX; ++X)
		{
			if (!bCells || (!Db.findLand(X, Y) && !Db.findExterior(X, Y))) continue;
			const FString PackageName = AAshWorldStreamer::CellPackage(FIntPoint(X, Y));
			UWorld* World = CreateLevel(PackageName, MakePackage(PackageName));
			// Ground for resting actors: this cell and its neighbours, so actors near an edge find the land.
			Ground = ash::esm::GroundQuery();
			for (int32 DY = -1; DY <= 1; ++DY)
				for (int32 DX = -1; DX <= 1; ++DX)
					if (const ash::esm::MergedLand* L = Db.findLand(X + DX, Y + DY)) Ground.addLand(L->land);
			PlaceExteriorCell(World, X, Y);
			SnapActorsToGround(World);
			Worlds.Add(World);
			if (++Cells % 16 == 0)
			{
				SaveAll();
				UE_LOG(LogAshImport, Display, TEXT("World: %d cells, %.0f s"), Cells, FPlatformTime::Seconds() - T0);
			}
		}

	const FString PackageName = AAshWorldStreamer::WorldMap;
	UWorld* World = CreateLevel(PackageName, MakePackage(PackageName));
	// The sea: one plane round the origin that the streamer moves with the player (10 units below 0, as above),
	// 100 cells each way so it reaches the horizon behind the distant land.
	const float Half = 100.f * ash::esm::kCellSize;
	AActor* Water = AddWaterPlane(World, PackageName + TEXT("_water"), -Half, -Half, Half, Half, -10.f);
	if (Water) Water->GetRootComponent()->SetMobility(EComponentMobility::Movable);  // moved with the player
	AAshSky* Clock = AddSky(World);
	AAshWorldStreamer* Streamer = World->SpawnActor<AAshWorldStreamer>();
	Streamer->SetActorLabel(TEXT("WorldStreamer"));
	Streamer->UnitScale = S;
	Streamer->Water = Water;
	Streamer->Sky = Clock;
	for (AActor* A : BuildDistantLand(World)) Streamer->DistantLand.Add(A);
	BuildDistantStatics(World, Streamer);
	// Every region, and the region of every exterior cell, whatever the range.
	TMap<FString, int32> RegionIndex;
	for (const auto& [Id, Rg] : Db.regions())
	{
		RegionIndex.Add(ToF(ash::esm::toLowerAscii(Rg.id)), Clock->Regions.Num());
		Clock->Regions.Add(RegionWeather(Rg));
	}
	for (const auto& [K, C] : Db.exteriors())
		if (const int32* I = RegionIndex.Find(ToF(ash::esm::toLowerAscii(C.header.region))))
			Streamer->CellRegions.Add(FIntPoint(K.first, K.second), uint8(*I));
	const int32 CX = (MinX + MaxX) / 2, CY = (MinY + MaxY) / 2;
	if (const uint8* R = Streamer->CellRegions.Find(FIntPoint(CX, CY))) Clock->SetRegion(*R);

	// Start where the game starts outdoors: the Census Office exit into town ("CharGen Exit Door", past the captain; the
	// other exterior door leads to the yard whose way back in needs the ring from the barrel),
	// standing on the stored point. Without it (other data), the middle of the range, a little above the land.
	bool bStart = false;
	if (const ash::esm::MergedCell* Office = Db.findInterior("Seyda Neen, Census and Excise Office"))
		for (const ash::esm::PlacedRef& P : Office->refs)
			if (P.ref.door && P.ref.door->cell.empty() && ash::esm::toLowerAscii(P.ref.baseId) == "chargen exit door")
			{
				const FTransform T = DoorArrival(*P.ref.door);  // as a door arrival: location and facing
				World->SpawnActor<APlayerStart>(T.GetLocation(), FRotator(0.f, T.Rotator().Yaw, 0.f));
				bStart = true;
				break;
			}
	if (!bStart)
	{
		float GroundRaw = 0.f;
		if (const ash::esm::MergedLand* CL = Db.findLand(CX, CY); CL && CL->land.hasHeights)
			GroundRaw = ash::esm::accumulateHeights(CL->land)[32 * ash::esm::kLandVerts + 32];
		const float MidX = (CX + 0.5f) * ash::esm::kCellSize, MidY = (CY + 0.5f) * ash::esm::kCellSize;
		World->SpawnActor<APlayerStart>(Position({MidX, MidY, FMath::Max(GroundRaw * ash::esm::kLandHeightScale, 0.f) + 300.f}, S), FRotator::ZeroRotator);
	}
	Worlds.Add(World);
	UE_LOG(LogAshImport, Display, TEXT("World: %d cells in %.0f s, regions %d; %s"), Cells, FPlatformTime::Seconds() - T0, Clock->Regions.Num(), *Stats.ToString());
}

// Actors rest on whatever is below them (remaster rule, docs/importer.md "Actors"): the original drops actors
// onto the ground when a cell loads, so stored heights are only approximate. A geometric ray (terrain plus the
// triangles of placed statics, ash::esm::GroundQuery) replaces a physics trace, which finds nothing in a
// commandlet-created world. The mesh's lowest reference-pose point goes on the highest hit.
void FAshImporter::SnapActorsToGround(UWorld* World)
{
	const float S = Settings.UnitScale;
	int32 Snapped = 0, Missed = 0;
	for (const auto& [A, Pos] : PendingSnap)
	{
		if (!IsValid(A) || A->GetWorld() != World) continue;
		// Up to 100 units (about 1.3 m) above the stored position, down to 1000 units below it.
		const std::optional<float> G = Ground.groundBelow(Pos[0], Pos[1], Pos[2] + 100.f, 1100.f);
		if (!G) { ++Missed; continue; }
		const USkeletalMesh* Mesh = A->GetSkeletalMeshComponent()->GetSkeletalMeshAsset();
		const float MinZ = Mesh ? float(Mesh->GetImportedBounds().GetBox().Min.Z) * float(A->GetActorScale3D().Z) : 0.f;
		const FVector Loc = A->GetActorLocation();
		A->SetActorLocation(FVector(Loc.X, Loc.Y, *G * S - MinZ));
		++Snapped;
	}
	PendingSnap.Reset();
	UE_LOG(LogAshImport, Display, TEXT("Actors rested on the ground: %d (no ground found: %d)"), Snapped, Missed);
}

TArray<FString> FAshImporter::DoorDestinations(int32 MinX, int32 MinY, int32 MaxX, int32 MaxY, int32 MaxDepth) const
{
	TArray<FString> Out;
	TSet<FString> Seen;
	TArray<const ash::esm::MergedCell*> Frontier;
	for (int32 Y = MinY; Y <= MaxY; ++Y)
		for (int32 X = MinX; X <= MaxX; ++X)
			if (const ash::esm::MergedCell* C = Db.findExterior(X, Y)) Frontier.Add(C);
	for (int32 Depth = 0; Depth <= MaxDepth && Frontier.Num() > 0; ++Depth)
	{
		TArray<const ash::esm::MergedCell*> Next;
		for (const ash::esm::MergedCell* C : Frontier)
			for (const ash::esm::PlacedRef& P : C->refs)
			{
				if (!P.ref.door || P.ref.door->cell.empty()) continue;
				const FString Key = ToF(ash::esm::toLowerAscii(P.ref.door->cell));
				if (Seen.Contains(Key)) continue;
				Seen.Add(Key);
				if (const ash::esm::MergedCell* D = Db.findInterior(P.ref.door->cell))
				{
					Out.Add(ToF(P.ref.door->cell));
					Next.Add(D);
				}
			}
		Frontier = MoveTemp(Next);
	}
	return Out;
}

void FAshImporter::AddReference(AActor* A, const ash::esm::CellRef& Ref, const ash::esm::BaseObject& Base, const FString& CellName)
{
	if (Base.type == ash::esm::BaseType::Static && Base.script.empty() && !Ref.persistent) return;
	UAshReferenceComponent* C = NewObject<UAshReferenceComponent>(A, TEXT("Reference"));
	C->BaseId = FName(*ToF(ash::esm::toLowerAscii(Ref.baseId)));
	if (!Base.script.empty()) C->Script = FName(*ToF(ash::esm::toLowerAscii(Base.script)));
	C->Cell = CellName;
	C->RefNum = int32(Ref.refNum);
	C->bPersistent = Ref.persistent;
	A->AddInstanceComponent(C);
	C->RegisterComponent();
	++Stats.References;
	if (!Base.script.empty()) ++Stats.ScriptedReferences;
}

int32 FAshImporter::ImportVoices()
{
	// Sound paths below Sound\, as written (dialogue SNAM; Say's first argument, which names .wav for .mp3 files).
	TSet<FString> Wanted;
	ash::dialogue::DialogueDatabase Dialogue;
	uint16_t Index = 0;
	for (const FString& Master : Settings.Masters)
	{
		ash::esm::EsmFile File;
		ash::esm::EsmError EErr;
		std::string Err;
		if (File.load(TCHAR_TO_UTF8(*FPaths::Combine(Settings.DataDir, Master)), EErr)) Dialogue.addFile(File, Index++, Err);
	}
	for (const ash::dialogue::Topic& T : Dialogue.topics())
		for (const ash::dialogue::Response& R : T.responses)
			if (!R.sound.empty()) Wanted.Add(ToF(R.sound));
	const int32 FromDialogue = Wanted.Num();
	const FRegexPattern SayPattern(TEXT("\\bsay\\s*,?\\s*\"([^\"]+)\""), ERegexPatternFlags::CaseInsensitive);
	for (const auto& [Id, Rec] : Db.scripts())
	{
		FRegexMatcher M(SayPattern, ToF(Rec.source));
		while (M.FindNext()) Wanted.Add(M.GetCaptureGroup(1));
	}
	// Sound effects scripts play by SOUN id (PlaySound, PlaySound3D, PlayLoopSound3DVP ...): their files, under the same
	// asset scheme, so the runtime finds them from the record (AshVoiceAsset of SOUN FNAM).
	const int32 BeforeEffects = Wanted.Num();
	const FRegexPattern SoundPattern(TEXT("\\bplay(?:loop)?sound(?:3d)?(?:vp)?\\s*,?\\s*\"([^\"]+)\""), ERegexPatternFlags::CaseInsensitive);
	for (const auto& [Id, Rec] : Db.scripts())
	{
		FRegexMatcher M(SoundPattern, ToF(Rec.source));
		while (M.FindNext())
			if (const ash::esm::SoundData* S = Db.findSound(TCHAR_TO_UTF8(*M.GetCaptureGroup(1)))) Wanted.Add(ToF(S->file));
	}
	UE_LOG(LogAshImport, Display, TEXT("Voices: %d sound effect files named by scripts"), Wanted.Num() - BeforeEffects);
	// Every other sound effect (SOUN), for combat, creatures and magic (M5): looked up the same way, by record.
	const int32 BeforeAll = Wanted.Num();
	for (const auto& [Id, S] : Db.sounds())
		if (!S.file.empty()) Wanted.Add(ToF(S.file));
	UE_LOG(LogAshImport, Display, TEXT("Voices: %d more sound effect files (every SOUN)"), Wanted.Num() - BeforeAll);
	UE_LOG(LogAshImport, Display, TEXT("Voices: %d files named (%d by dialogue, %d more by scripts)"), Wanted.Num(), FromDialogue, Wanted.Num() - FromDialogue);

	int32 Imported = 0, Missing = 0, Done = 0;
	for (const FString& Path : Wanted)
	{
		// Through the file system (spec/vfs.md); a name ending .wav may be an .mp3 on disk.
		auto DiskFile = [this](const FString& Virtual) -> FString {
			ash::vfs::Hit H;
			return Archives.find(TCHAR_TO_UTF8(*Virtual), H) ? FString(UTF8_TO_TCHAR(H.layer->diskPath(H.ref).c_str())) : FString();
		};
		FString File = DiskFile(TEXT("sound/") + Path);
		if (File.IsEmpty()) File = DiskFile(FPaths::ChangeExtension(TEXT("sound/") + Path, TEXT("mp3")));
		if (File.IsEmpty()) { ++Missing; continue; }
		const FString Rel = AshVoiceRelative(Path);
		const FString Dest = Settings.ContentRoot / TEXT("Sound") / FPaths::GetPath(Rel);
		const FString Name = FPaths::GetCleanFilename(Rel);
		if (FPackageName::DoesPackageExist(Dest / Name)) { ++Imported; continue; }  // already there (re-runs)
		UAssetImportTask* Task = NewObject<UAssetImportTask>();
		Task->Filename = File;
		Task->DestinationPath = Dest;
		Task->DestinationName = Name;
		Task->bAutomated = true;
		Task->bReplaceExisting = true;
		Task->bSave = false;
		FAssetToolsModule::GetModule().Get().ImportAssetTasks({Task});
		USoundWave* Wave = nullptr;
		for (UObject* O : Task->GetObjects())
			if ((Wave = Cast<USoundWave>(O))) break;
		if (!Wave) { ++Missing; continue; }
		Wave->AttenuationSettings = ActorAttenuation();
		Wave->PostEditChange();
		Packages.AddUnique(Wave->GetPackage());
		++Imported;
		if (++Done % 250 == 0)
		{
			SaveAll();
			UE_LOG(LogAshImport, Display, TEXT("Voices: %d of %d"), Imported + Missing, Wanted.Num());
		}
	}
	UE_LOG(LogAshImport, Display, TEXT("Voices: %d imported or present, %d missing"), Imported, Missing);
	return Imported;
}

// Item meshes (M5): every weapon's model as a static mesh under Meshes/ (the same scheme as placed statics), so the
// game can put the equipped weapon in the player's or an NPC's hand. Armour and clothing on the body come later.
int32 FAshImporter::ImportItemMeshes()
{
	TSet<FString> Models;
	for (const auto& [Id, B] : Db.baseObjects())
		if (B.type == ash::esm::BaseType::Weapon && !B.model.empty()) Models.Add(ToF(B.model));
	int32 Done = 0, Built = 0;
	for (const FString& M : Models)
	{
		if (ImportStaticMesh(TCHAR_TO_UTF8(*M))) ++Built;
		if (++Done % 100 == 0) UE_LOG(LogAshImport, Display, TEXT("Items: %d of %d"), Done, Models.Num());
	}
	UE_LOG(LogAshImport, Display, TEXT("Items: %d weapon models, %d meshes"), Models.Num(), Built);
	return Built;
}
