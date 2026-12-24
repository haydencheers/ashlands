#include "AshAssets.h"
#include "AshCells.h"
#include "AshSave.h"
#include "AshSkeletonAnim.h"

#include "AshData.h"
#include "AshUnits.h"

#include "Engine/GameInstance.h"
#include "Engine/Level.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshOperations.h"
#include "TextureResource.h"
#include "HAL/IConsoleManager.h"

#include "ash/image/Image.h"
#include "ash/nif/NifAnimation.h"
#include "ash/nif/NifFile.h"
#include "ash/nif/NifSkeleton.h"
#include "ash/nif/NifScene.h"
#include "ash/vfs/FileSystem.h"
#include "ash/esm/WorldDatabase.h"

#include <set>

DEFINE_LOG_CATEGORY_STATIC(LogAshAssets, Log, All);

void AshMarkRuntimeMesh(UStaticMesh* Mesh)
{
#if WITH_EDITORONLY_DATA
	// A mesh built at runtime has no derived-data key, and the physics cache key is made from it. Give each its own.
	if (Mesh && Mesh->GetRenderData()) Mesh->GetRenderData()->DerivedDataKey = TEXT("AshRuntime_") + FGuid::NewGuid().ToString();
#endif
}

namespace
{
FString AssetsFromUtf8(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
std::string AssetsUtf8(const FString& S) { return std::string(TCHAR_TO_UTF8(*S)); }

// NiAlphaProperty flags (spec/nif.md, as the importer reads them).
constexpr uint16 kAlphaBlend = 0x0001;
constexpr uint16 kAlphaTest = 0x0200;
// Hard-edged alpha: at most this share of partly transparent pixels (the importer's rule).
constexpr double kCutoutMidFraction = 0.1;
constexpr float kUnitScale = AshConvert::DefaultUnitScale;

// The importer's asset name for an original path (AshImporter.cpp SafePath): lower case, [a-z0-9_/] kept.
FString ImportedSafePath(const FString& In)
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

// A transient texture from mip levels already in GPU layout (DXT blocks, or BGRA8 pixels).
UTexture2D* NewRuntimeTexture(EPixelFormat Format, const TArray<TPair<FIntPoint, TArray64<uint8>>>& Mips, bool bHasAlpha)
{
	if (Mips.IsEmpty()) return nullptr;
	UTexture2D* T = NewObject<UTexture2D>(GetTransientPackage(), NAME_None, RF_Transient);
	FTexturePlatformData* PD = new FTexturePlatformData();
	PD->SizeX = Mips[0].Key.X;
	PD->SizeY = Mips[0].Key.Y;
	PD->PixelFormat = Format;
	PD->SetNumSlices(1);
	for (const auto& [Size, Bytes] : Mips)
	{
		FTexture2DMipMap* Mip = new FTexture2DMipMap(Size.X, Size.Y, 1);
		Mip->BulkData.Lock(LOCK_READ_WRITE);
		void* Dest = Mip->BulkData.Realloc(Bytes.Num());
		FMemory::Memcpy(Dest, Bytes.GetData(), Bytes.Num());
		Mip->BulkData.Unlock();
		PD->Mips.Add(Mip);
	}
	T->SetPlatformData(PD);
	T->SRGB = true;
	T->NeverStream = true;
	T->LODGroup = TEXTUREGROUP_World;
	T->CompressionNoAlpha = !bHasAlpha;
	T->UpdateResource();
	return T;
}
}  // namespace

UAshAssetSubsystem* UAshAssetSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UAshAssetSubsystem>() : nullptr;
}

void UAshAssetSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// Collision cooked from the player's files stays in memory: never fetch it from or store it in the on-disk derived
	// data cache (docs/architecture.md §3).
	if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("p.BodySetupSkipDDCThreshold"))) V->Set(MAX_int32, ECVF_SetByCode);
	Collection.InitializeDependency<UAshDataSubsystem>();
	// Our own masters (no original data): -run=AshImport -Masters writes them; they are committed.
	MasterOpaque = LoadObject<UMaterial>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshMeshOpaque.M_AshMeshOpaque"));
	MasterMasked = LoadObject<UMaterial>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshMeshMasked.M_AshMeshMasked"));
	MasterTranslucent = LoadObject<UMaterial>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshMeshTranslucent.M_AshMeshTranslucent"));
	MasterTerrain = LoadObject<UMaterial>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshTerrain.M_AshTerrain"));
	if (!MasterOpaque || !MasterMasked || !MasterTranslucent || !MasterTerrain)
		UE_LOG(LogAshAssets, Error, TEXT("Master materials missing in /Game/Ashlands/Materials: run -run=AshImport -Masters"));
	if (FParse::Param(FCommandLine::Get(), TEXT("AshRuntimeMeshes")))
		LevelAddedHandle = FWorldDelegates::LevelAddedToWorld.AddUObject(this, &UAshAssetSubsystem::OnLevelAdded);
	WorldReadyHandle = FWorldDelegates::OnWorldInitializedActors.AddUObject(this, &UAshAssetSubsystem::OnWorldReady);
}

void UAshAssetSubsystem::Deinitialize()
{
	FWorldDelegates::LevelAddedToWorld.Remove(LevelAddedHandle);
	FWorldDelegates::OnWorldInitializedActors.Remove(WorldReadyHandle);
	Super::Deinitialize();
}

void UAshAssetSubsystem::OnWorldReady(const UWorld::FActorsInitializedParams& Params)
{
	if (Params.World && Params.World->GetGameInstance() == GetGameInstance())
	{
		if (UAshSaveSubsystem* Save = GetGameInstance()->GetSubsystem<UAshSaveSubsystem>()) Save->ApplyPending(Params.World);
	FAshCellBuilder::BuildFromUrl(Params.World);  // a runtime interior, before its water gets the material
		for (ULevel* L : Params.World->GetLevels()) ApplyWater(L);
	}
}

void UAshAssetSubsystem::ApplyWater(ULevel* Level)
{
	if (!Level) return;
	for (AActor* A : Level->Actors)
	{
		if (!A || !A->ActorHasTag(TEXT("AshWater"))) continue;
		if (!Water)
		{
			UMaterial* Master = LoadObject<UMaterial>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshWater.M_AshWater"));
			if (!Master) return;
			Water = UMaterialInstanceDynamic::Create(Master, this);
			if (UTexture2D* T = Texture("water\\water00.dds")) Water->SetTextureParameterValue(TEXT("BaseTexture"), T);
		}
		if (UStaticMeshComponent* C = A->FindComponentByClass<UStaticMeshComponent>()) C->SetMaterial(0, Water);
	}
}

// ---------------------------------------------------------------------------------------------
// Textures

UTexture2D* UAshAssetSubsystem::Texture(const std::string& NameAsReferenced)
{
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	if (!Data || !Data->IsOwned()) return nullptr;
	const std::string Resolved = Data->Files().resolveTexture(NameAsReferenced);
	const FString Key = AssetsFromUtf8(Resolved);
	if (TObjectPtr<UTexture2D>* Found = Textures.Find(Key)) return *Found;
	Textures.Add(Key, nullptr);
	if (Resolved.empty())
	{
		++Stats.MissingTextures;
		UE_LOG(LogAshAssets, Warning, TEXT("Texture not found: %s"), *AssetsFromUtf8(NameAsReferenced));
		return nullptr;
	}
	const double T0 = FPlatformTime::Seconds();
	std::vector<uint8_t> Bytes;
	std::string Err;
	if (!Data->Files().read(Resolved, Bytes, Err))
	{
		++Stats.MissingTextures;
		UE_LOG(LogAshAssets, Warning, TEXT("Texture %s: %s"), *Key, *AssetsFromUtf8(Err));
		return nullptr;
	}

	UTexture2D* Tex = nullptr;
	ash::image::DdsInfo Info;
	std::vector<ash::image::DdsMip> DdsMips;
	const bool bDxt = ash::image::readDdsInfo(Bytes.data(), Bytes.size(), Info, Err) &&
		(Info.format == ash::image::DdsFormat::DXT1 || Info.format == ash::image::DdsFormat::DXT3 || Info.format == ash::image::DdsFormat::DXT5);
	if (bDxt && ash::image::ddsMips(Bytes.data(), Bytes.size(), Info, DdsMips, Err))
	{
		// DXT is a GPU format already: the stored blocks upload as they are, no decoding (architecture.md §3.1).
		TArray<TPair<FIntPoint, TArray64<uint8>>> Mips;
		for (const ash::image::DdsMip& M : DdsMips)
		{
			TArray64<uint8> Block;
			Block.Append(Bytes.data() + M.offset, int64(M.size));
			Mips.Add({FIntPoint(int32(M.width), int32(M.height)), MoveTemp(Block)});
		}
		const EPixelFormat Format = Info.format == ash::image::DdsFormat::DXT1 ? PF_DXT1 : Info.format == ash::image::DdsFormat::DXT3 ? PF_DXT3 : PF_DXT5;
		Tex = NewRuntimeTexture(Format, Mips, Info.format != ash::image::DdsFormat::DXT1);
	}
	else
	{
		// TGA, BMP-less fallbacks and uncompressed DDS: decode to pixels and build the mip chain here.
		ash::image::Image Img;
		if (!ash::image::decodeTexture(Resolved, Bytes.data(), Bytes.size(), Img, Err))
		{
			++Stats.MissingTextures;
			UE_LOG(LogAshAssets, Warning, TEXT("Texture %s: %s"), *Key, *AssetsFromUtf8(Err));
			return nullptr;
		}
		HardAlpha.Add(Key, ash::image::isHardAlpha(Img, kCutoutMidFraction));
		const bool bAlpha = Img.hasAlpha;
		TArray<TPair<FIntPoint, TArray64<uint8>>> Mips;
		for (;;)
		{
			TArray64<uint8> BGRA;
			BGRA.SetNumUninitialized(int64(Img.width) * Img.height * 4);
			for (int64 I = 0; I < int64(Img.width) * Img.height; ++I)
			{
				BGRA[I * 4 + 0] = Img.rgba[I * 4 + 2];
				BGRA[I * 4 + 1] = Img.rgba[I * 4 + 1];
				BGRA[I * 4 + 2] = Img.rgba[I * 4 + 0];
				BGRA[I * 4 + 3] = Img.rgba[I * 4 + 3];
			}
			Mips.Add({FIntPoint(int32(Img.width), int32(Img.height)), MoveTemp(BGRA)});
			if (Img.width == 1 && Img.height == 1) break;
			ash::image::downsample(Img, Img);
		}
		Tex = NewRuntimeTexture(PF_B8G8R8A8, Mips, bAlpha);
	}
	Textures.Add(Key, Tex);
	++Stats.Textures;
	Stats.Seconds += FPlatformTime::Seconds() - T0;
	return Tex;
}

bool UAshAssetSubsystem::IsHardAlpha(const FString& ResolvedPath)
{
	if (const bool* Found = HardAlpha.Find(ResolvedPath)) return *Found;
	// DXT textures are uploaded without decoding; their alpha is judged from a decoded top level, only when a
	// material asks (blended shapes without alpha test).
	bool bHard = false;
	if (const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>())
	{
		std::vector<uint8_t> Bytes;
		std::string Err;
		ash::image::Image Img;
		if (Data->Files().read(AssetsUtf8(ResolvedPath), Bytes, Err) &&
			ash::image::decodeTexture(AssetsUtf8(ResolvedPath), Bytes.data(), Bytes.size(), Img, Err))
			bHard = ash::image::isHardAlpha(Img, kCutoutMidFraction);
	}
	HardAlpha.Add(ResolvedPath, bHard);
	return bHard;
}

// ---------------------------------------------------------------------------------------------
// Materials (the importer's GetMeshMaterial, as dynamic instances)

UMaterialInterface* UAshAssetSubsystem::Material(const ash::nif::MeshMaterial& M)
{
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	if (!Data || !MasterOpaque) return nullptr;
	const FString TexKey = M.baseTexture.empty() ? FString() : AssetsFromUtf8(Data->Files().resolveTexture(M.baseTexture));
	// Blending on a texture with hard-edged alpha renders as a cut-out: translucent foliage writes no depth, so it
	// sorts badly and looks see-through (remaster rule, I; docs/importer.md "Materials").
	const bool bCutout = M.hasAlphaProperty && (M.alphaFlags & kAlphaBlend) && !(M.alphaFlags & kAlphaTest) && !TexKey.IsEmpty() && IsHardAlpha(TexKey);
	const bool bTest = M.hasAlphaProperty && ((M.alphaFlags & kAlphaTest) || bCutout);
	const bool bBlend = M.hasAlphaProperty && (M.alphaFlags & kAlphaBlend) && !bTest;
	const FLinearColor Diffuse(M.diffuse[0], M.diffuse[1], M.diffuse[2]);
	const FLinearColor Emissive(M.emissive[0], M.emissive[1], M.emissive[2]);
	const FString Key = FString::Printf(TEXT("%s|%s|%d|%s|%s|%.3f|%d"), *TexKey, bTest ? TEXT("m") : bBlend ? TEXT("t") : TEXT("o"),
		int(M.vertexColors), *Diffuse.ToString(), *Emissive.ToString(), M.alpha, int(M.alphaThreshold));
	if (TObjectPtr<UMaterialInterface>* Found = Materials.Find(Key)) return *Found;

	UMaterialInstanceDynamic* MI = UMaterialInstanceDynamic::Create(bTest ? MasterMasked : bBlend ? MasterTranslucent : MasterOpaque, this);
	if (UTexture2D* Tex = M.baseTexture.empty() ? nullptr : Texture(M.baseTexture)) MI->SetTextureParameterValue(TEXT("BaseTexture"), Tex);
	MI->SetScalarParameterValue(TEXT("VertexColorAmount"), M.vertexColors ? 1.f : 0.f);
	MI->SetScalarParameterValue(TEXT("Alpha"), M.alpha);
	MI->SetVectorParameterValue(TEXT("Diffuse"), Diffuse);
	MI->SetVectorParameterValue(TEXT("Emissive"), Emissive);
	if (bTest) MI->SetScalarParameterValue(TEXT("ClipValue"), bCutout ? 0.5f : FMath::Max(1, int(M.alphaThreshold)) / 255.f);
	Materials.Add(Key, MI);
	++Stats.Materials;
	return MI;
}

// ---------------------------------------------------------------------------------------------
// Static meshes (the importer's ImportStaticMesh / BuildStaticMesh, built in memory)

const FAshRuntimeMesh& UAshAssetSubsystem::StaticMesh(const std::string& ModelPath)
{
	const FString Key = AssetsFromUtf8(ash::vfs::FileSystem::normalize("meshes/" + ModelPath));
	if (const FAshRuntimeMesh* Found = Meshes.Find(Key)) return *Found;
	FAshRuntimeMesh& Out = Meshes.Add(Key);
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	if (!Data || !Data->IsOwned()) return Out;
	const double T0 = FPlatformTime::Seconds();

	std::vector<uint8_t> Bytes;
	std::string Err;
	ash::nif::NifFile Nif;
	ash::nif::NifError NifErr;
	if (!Data->Files().read(AssetsUtf8(Key), Bytes, Err) || !Nif.parse(Bytes.data(), Bytes.size(), NifErr))
	{
		++Stats.FailedMeshes;
		UE_LOG(LogAshAssets, Warning, TEXT("Mesh %s: %s%s"), *Key, *AssetsFromUtf8(Err), *AssetsFromUtf8(NifErr.message));
		return Out;
	}
	const std::vector<ash::nif::MeshPart> Parts = ash::nif::extractMeshes(Nif);
	std::vector<const ash::nif::MeshPart*> Visual, Collision, EditorOnly;
	for (const ash::nif::MeshPart& P : Parts)
	{
		// Skinned shapes belong to actors (move step 5). Hidden shapes are skipped except collision, which is nearly
		// always flagged hidden (docs/importer.md "Meshes and collision").
		if (P.skinned || (P.hidden && !P.collision) || P.triangles.empty()) continue;
		(P.collision ? Collision : P.editorMarker ? EditorOnly : Visual).push_back(&P);
	}
	if (Visual.empty() && !EditorOnly.empty())
	{
		Visual = EditorOnly;
		Out.bEditorOnly = true;
	}
	if (Visual.empty())
	{
		++Stats.EmptyMeshes;
		return Out;
	}
	const ash::nif::CollisionHint Hint = ash::nif::collisionHint(Nif);
	const bool bScum = Key.Contains(TEXT("_scum_"));  // swamp scum: wade through it (docs/importer.md)
	Out.bNoCollision = !Out.bEditorOnly && (bScum || Hint.noCollision || (Hint.hasCollisionRoot && Collision.empty()));
	Out.Mesh = BuildMesh(Visual, false, Out.bNoCollision);
	if (Out.Mesh && !Collision.empty() && !Out.bNoCollision)
		if (UStaticMesh* Col = BuildMesh(Collision, true, false))
		{
			// The dedicated collision geometry (RootCollisionNode) becomes the complex collision.
			Out.Mesh->ComplexCollisionMesh = Col;
			if (UBodySetup* Body = Out.Mesh->GetBodySetup())
			{
				Body->InvalidatePhysicsData();
				Body->CreatePhysicsMeshes();
			}
		}
	if (Out.Mesh) ++Stats.Meshes;
	Stats.Seconds += FPlatformTime::Seconds() - T0;
	return Out;
}

// A tangent at right angles to the normal. No original material has a normal map, so the direction does not matter;
// remaster materials that add one will need a real (MikkTSpace) solve for their meshes.
static FVector3f AshAnyTangent(const FVector3f& N)
{
	return FVector3f::CrossProduct(N, FMath::Abs(N.X) < 0.9f ? FVector3f::XAxisVector : FVector3f::YAxisVector).GetSafeNormal();
}

UStaticMesh* UAshAssetSubsystem::BuildMesh(const std::vector<const ash::nif::MeshPart*>& Parts, bool bForCollision, bool bNoCollision)
{
	FMeshDescription Desc;
	FStaticMeshAttributes Attr(Desc);
	Attr.Register();
	auto Positions = Attr.GetVertexPositions();
	auto Normals = Attr.GetVertexInstanceNormals();
	auto Tangents = Attr.GetVertexInstanceTangents();
	auto UVs = Attr.GetVertexInstanceUVs();
	auto Colors = Attr.GetVertexInstanceColors();
	auto SlotNames = Attr.GetPolygonGroupMaterialSlotNames();
	UVs.SetNumChannels(1);

	TArray<FStaticMaterial> StaticMaterials;
	TMap<UMaterialInterface*, FPolygonGroupID> Groups;
	for (const ash::nif::MeshPart* P : Parts)
	{
		UMaterialInterface* Mat = bForCollision ? nullptr : Material(P->material);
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
			Positions[Vertex] = AshConvert::Position3f(V[0], V[1], V[2], kUnitScale);
			const FVertexInstanceID Inst = Desc.CreateVertexInstance(Vertex);
			Normals[Inst] = bHasNormals ? AshConvert::Direction3f(P->normals[I][0], P->normals[I][1], P->normals[I][2]) : FVector3f::UpVector;
			if (!bForCollision) Tangents[Inst] = AshAnyTangent(Normals[Inst]);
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
			// The Y mirror turns the original counter-clockwise front faces clockwise: Unreal's front (spec/units.md).
			Desc.CreateTriangle(Group, TArray<FVertexInstanceID>{Instances[T[0]], Instances[T[1]], Instances[T[2]]});
		}
	}
	if (Desc.Triangles().Num() == 0) return nullptr;

	UStaticMesh* Mesh = NewObject<UStaticMesh>(this, NAME_None, RF_Transient);
	Mesh->SetStaticMaterials(StaticMaterials);
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bBuildSimpleCollision = false;
	Params.bCommitMeshDescription = false;
	Params.bFastBuild = true;
	Params.bAllowCpuAccess = !bNoCollision;  // complex collision is cooked from the CPU copy
	Mesh->BuildFromMeshDescriptions({&Desc}, Params);
	AshMarkRuntimeMesh(Mesh);
	Mesh->CreateBodySetup();
	if (UBodySetup* Body = Mesh->GetBodySetup())
	{
		// No collision: simple-as-complex with no simple shapes collides with nothing.
		Body->CollisionTraceFlag = bNoCollision ? CTF_UseSimpleAsComplex : CTF_UseComplexAsSimple;
		Body->bMeshCollideAll = false;
		Body->InvalidatePhysicsData();
		Body->CreatePhysicsMeshes();
	}
	return Mesh;
}

// ---------------------------------------------------------------------------------------------
// Comparison against the importer's converted meshes

FString UAshAssetSubsystem::OriginalMeshFor(const UStaticMesh* Imported)
{
	if (ImportedToOriginal.IsEmpty())
		if (const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>())
			for (size_t L = 0; L < Data->Files().layerCount(); ++L)
				Data->Files().layer(L).forEach([this](const std::string& Path, uint64_t) {
					if (Path.rfind("meshes/", 0) != 0 || !Path.ends_with(".nif")) return;
					const FString Rel = AssetsFromUtf8(Path.substr(7, Path.size() - 11));  // without "meshes/" and ".nif"
					ImportedToOriginal.Add(TEXT("/Game/Morrowind/Meshes/") + ImportedSafePath(Rel), AssetsFromUtf8(Path.substr(7)));
				});
	const FString* Found = Imported ? ImportedToOriginal.Find(Imported->GetOutermost()->GetName()) : nullptr;
	return Found ? *Found : FString();
}

int32 UAshAssetSubsystem::ReplaceImportedMeshes(ULevel* Level)
{
	if (!Level) return 0;
	const double T0 = FPlatformTime::Seconds();
	const int32 MeshesBefore = Stats.Meshes, TexturesBefore = Stats.Textures;
	int32 Replaced = 0, Unmatched = 0;
	for (AActor* A : Level->Actors)
	{
		if (!A) continue;
		TInlineComponentArray<UStaticMeshComponent*> Components(A);
		for (UStaticMeshComponent* C : Components)
		{
			UStaticMesh* Old = C->GetStaticMesh();
			if (!Old || !Old->GetOutermost()->GetName().StartsWith(TEXT("/Game/Morrowind/Meshes/"))) continue;
			const FString Original = OriginalMeshFor(Old);
			if (Original.IsEmpty()) { ++Unmatched; continue; }
			const FAshRuntimeMesh& New = StaticMesh(AssetsUtf8(Original));
			if (!New.Mesh) { ++Unmatched; continue; }
			C->SetStaticMesh(New.Mesh);
			++Replaced;
		}
	}
	UE_LOG(LogAshAssets, Display, TEXT("Runtime meshes: replaced %d in %s (%d unmatched); built %d meshes, %d textures in %.2f s (session total %.2f s)"),
		Replaced, *Level->GetOuter()->GetName(), Unmatched, Stats.Meshes - MeshesBefore, Stats.Textures - TexturesBefore,
		FPlatformTime::Seconds() - T0, Stats.Seconds);
	return Replaced;
}

void UAshAssetSubsystem::OnLevelAdded(ULevel* Level, UWorld* World)
{
	if (World && World->GetGameInstance() == GetGameInstance()) ReplaceImportedMeshes(Level);
}

static FAutoConsoleCommandWithWorld GAshRuntimeMeshesCmd(TEXT("Ash.RuntimeMeshes"),
	TEXT("Replace every converted original mesh in the loaded levels with one built at runtime from the player's files"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W) {
		if (UAshAssetSubsystem* A = UAshAssetSubsystem::Get(W))
			for (ULevel* L : W->GetLevels()) A->ReplaceImportedMeshes(L);
	}));

// Ash.ConvertAll: build every model the records place, its textures and all the terrain, and log the cost. Used to size
// the boot conversion (docs/architecture.md §3.2).
static FAutoConsoleCommandWithWorld GAshConvertAllCmd(TEXT("Ash.ConvertAll"), TEXT("Build every placed model and terrain cell; log time and memory"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W) {
		UAshAssetSubsystem* A = UAshAssetSubsystem::Get(W);
		if (A) A->ConvertAll();
	}));

void UAshAssetSubsystem::ConvertAll()
{
	const ash::esm::WorldDatabase* Db = Records();
	if (!Db) return;
	auto UsedMB = [] { return double(FPlatformMemory::GetStats().UsedPhysical) / (1024.0 * 1024.0); };
	const double Mem0 = UsedMB(), T0 = FPlatformTime::Seconds();
	const FStats Before = Stats;
	std::set<std::string> Models;
	for (const auto& [Id, B] : Db->baseObjects())
	{
		using ash::esm::BaseType;
		if (B.model.empty() || B.type == BaseType::Npc || B.type == BaseType::Creature || B.type == BaseType::BodyPart) continue;
		Models.insert(ash::esm::toLowerAscii(B.model));
	}
	for (const std::string& M : Models) StaticMesh(M);
	const double T1 = FPlatformTime::Seconds(), Mem1 = UsedMB();
	UE_LOG(LogAshAssets, Display, TEXT("Convert all: %d models -> %d meshes (%d failed), %d textures (%d missing) in %.1f s, +%.0f MB"),
		int32(Models.size()), Stats.Meshes - Before.Meshes, Stats.FailedMeshes - Before.FailedMeshes, Stats.Textures - Before.Textures,
		Stats.MissingTextures - Before.MissingTextures, T1 - T0, Mem1 - Mem0);
	int32 Lands = 0;
	for (const auto& [K, L] : Db->lands())
		if (TerrainCell(K.first, K.second)) ++Lands;
	UE_LOG(LogAshAssets, Display, TEXT("Convert all: %d terrain cells in %.1f s, +%.0f MB"), Lands, FPlatformTime::Seconds() - T1, UsedMB() - Mem1);
}

UStaticMesh* UAshAssetSubsystem::WaterPlane(float HalfSide)
{
	const float H = HalfSide, U = HalfSide / 1024.f;
	ash::nif::MeshPart Plane;
	Plane.positions = {{-H, -H, 0.f}, {H, -H, 0.f}, {H, H, 0.f}, {-H, H, 0.f}};
	Plane.normals.assign(4, {0, 0, 1});
	// Centred on zero so the texture coordinates stay precise near the actor, which follows the player.
	Plane.uvSets = {{{-U, -U}, {U, -U}, {U, U}, {-U, U}}};
	Plane.triangles = {{0, 1, 2}, {0, 2, 3}};  // counter-clockwise from above
	Plane.material.baseTexture = "water\\water00.dds";
	return BuildMesh({&Plane}, false, true);
}
