#include "AshAssets.h"
#include "AshEnhance.h"
#include "AshMoving.h"
#include "AshLook.h"
#include "AshCells.h"
#include "AshSave.h"
#include "AshSkeletonAnim.h"

#include "AshData.h"
#include "AshMeshBuild.h"
#include "AshUnits.h"

#include "Engine/GameInstance.h"
#include "Engine/Level.h"
#include "Engine/StaticMesh.h"
#include "MeshCardBuild.h"
#include "MeshCardRepresentation.h"
#include "StaticMeshResources.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "PhysicsEngine/BodySetup.h"
#include "Chaos/TriangleMeshImplicitObject.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshOperations.h"
#include "TextureResource.h"
#include "HAL/IConsoleManager.h"

#include "ash/pack/Solid.h"
#include "ash/image/Image.h"
#include "ash/nif/NifAnimation.h"
#include "ash/nif/NifFile.h"
#include "ash/nif/NifSkeleton.h"
#include "ash/nif/NifScene.h"
#include "ash/nif/Particles.h"
#include "ash/nif/Smooth.h"
#include "ash/nif/Relief.h"
#include "ash/pack/Pack.h"
#include "ash/vfs/FileSystem.h"
#include "ash/esm/WorldDatabase.h"

#include <set>

DEFINE_LOG_CATEGORY_STATIC(LogAshAssets, Log, All);

// For light that is kept on surfaces every model needs pictures of itself; the engine makes them when a model is imported, which ours never are. Six plain
// ones, from the sides of its box, do. (Found and measured in the owner's Fallout project, 1 January 2027.)
static void AshAddCards(UStaticMesh& Mesh)
{
	FStaticMeshRenderData* Data = Mesh.GetRenderData();
	if (!Mesh.bSupportRayTracing || !Data || Data->LODResources.IsEmpty() || Data->LODResources[0].CardRepresentationData) return;
	const FBox Box = Mesh.GetBoundingBox().ExpandBy(1.0);
	const FVector3f Half(Box.GetExtent());
	FCardRepresentationData* Cards = new FCardRepresentationData();
	Cards->MeshCardsBuildData.Bounds = Box;
	for (uint8 Side = 0; Side < 6; ++Side)
	{
		const FVector3f Out = MeshCardRepresentation::GetAxisAlignedDirection(Side);
		const FVector3f X = FMath::Abs(Out.X) > 0.5f ? FVector3f::YAxisVector : FVector3f::XAxisVector, Y = X ^ Out;
		FLumenCardBuildData& C = Cards->MeshCardsBuildData.CardBuildData.AddDefaulted_GetRef();
		C.OBB.Origin = FVector3f(Box.GetCenter());
		C.OBB.AxisX = X;
		C.OBB.AxisY = Y;
		C.OBB.AxisZ = Out;
		C.OBB.Extent = FVector3f(FMath::Abs(X | Half), FMath::Abs(Y | Half), FMath::Abs(Out | Half));
		C.AxisAlignedDirectionIndex = Side;
	}
	Data->LODResources[0].CardRepresentationData = Cards;
}

void AshMarkRuntimeMesh(UStaticMesh* Mesh)
{
	if (Mesh && AshLook::Cards()) AshAddCards(*Mesh);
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
constexpr float kFlameSize = 0.82f;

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
#if WITH_EDITORONLY_DATA
	T->CompressionNoAlpha = !bHasAlpha;
#endif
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
	AshLook::Refresh();  // before the first place is built
	// Collision cooked from the player's files stays in memory: never fetch it from or store it in the on-disk derived
	// data cache (docs/architecture.md §3).
	if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("p.BodySetupSkipDDCThreshold"))) V->Set(MAX_int32, ECVF_SetByCode);
	Collection.InitializeDependency<UAshDataSubsystem>();
	// Our own masters (no original data): -run=AshMaterials writes them; they are committed.
	MasterOpaque = LoadObject<UMaterial>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshMeshOpaque.M_AshMeshOpaque"));
	MasterMasked = LoadObject<UMaterial>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshMeshMasked.M_AshMeshMasked"));
	MasterFoliage = LoadObject<UMaterial>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshFoliage.M_AshFoliage"));
	MasterTranslucent = LoadObject<UMaterial>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshMeshTranslucent.M_AshMeshTranslucent"));
	MasterFlame = LoadObject<UMaterial>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshFlame.M_AshFlame"));
	MasterBlaze = LoadObject<UMaterial>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshBlaze.M_AshBlaze"));
	MasterSmoke = LoadObject<UMaterial>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshSmoke.M_AshSmoke"));
	MasterTerrain = LoadObject<UMaterial>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshTerrain.M_AshTerrain"));
	if (!MasterOpaque || !MasterMasked || !MasterFoliage || !MasterTranslucent || !MasterTerrain || !MasterFlame || !MasterSmoke)
		UE_LOG(LogAshAssets, Error, TEXT("Master materials missing in /Game/Ashlands/Materials: run -run=AshMaterials"));
	{
		const TCHAR* const Names[6] = {TEXT("M_AshMoveOpaque"), TEXT("M_AshMoveMasked"), TEXT("M_AshMoveTranslucent"), TEXT("M_AshMovePackOpaque"), TEXT("M_AshMovePackMasked"), TEXT("M_AshMovePackTranslucent")};
		for (int32 I = 0; I < 6; ++I)
			if (!(MoveMasters[I] = LoadObject<UMaterial>(nullptr, *FString::Printf(TEXT("/Game/Ashlands/Materials/%s.%s"), Names[I], Names[I]))))
				UE_LOG(LogAshAssets, Warning, TEXT("No %s: what it is for stands still"), Names[I]);
	}
	{
		const TCHAR* const Names[3] = {TEXT("M_AshLayerOpaque"), TEXT("M_AshLayerMasked"), TEXT("M_AshLayerTranslucent")};
		for (int32 I = 0; I < 3; ++I)
			if (!(LayerMasters[I] = LoadObject<UMaterial>(nullptr, *FString::Printf(TEXT("/Game/Ashlands/Materials/%s.%s"), Names[I], Names[I]))))
				UE_LOG(LogAshAssets, Warning, TEXT("No %s: what it is for shows its base picture only"), Names[I]);
	}
	OpenPacks();
	StartLettingGo();
	WorldReadyHandle = FWorldDelegates::OnWorldInitializedActors.AddUObject(this, &UAshAssetSubsystem::OnWorldReady);
}

void UAshAssetSubsystem::Deinitialize()
{
	StopLettingGo();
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
	return Data && Data->IsOwned() ? Picture(Data->Files().resolveTexture(NameAsReferenced), NameAsReferenced) : nullptr;
}

UTexture2D* UAshAssetSubsystem::Icon(const std::string& NameAsReferenced)
{
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	return Data && Data->IsOwned() ? Picture(Data->Files().resolveIcon(NameAsReferenced), NameAsReferenced) : nullptr;
}

UTexture2D* UAshAssetSubsystem::BookArt(const std::string& NameAsReferenced, int32 Width, int32 Height)
{
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	return Data && Data->IsOwned() ? Picture(Data->Files().resolveBookArt(NameAsReferenced, Width, Height), NameAsReferenced) : nullptr;
}

UTexture2D* UAshAssetSubsystem::Picture(const std::string& Resolved, const std::string& NameAsReferenced)
{
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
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

UMaterial* UAshAssetSubsystem::MovingMaster(bool bPack, int32 Blend) const { return MoveMasters[(bPack ? 3 : 0) + Blend]; }

// ---------------------------------------------------------------------------------------------
// Materials (the importer's GetMeshMaterial, as dynamic instances)

// A plain surface of one picture, opaque or with holes, that is made larger on this computer.
bool UAshAssetSubsystem::HasBumps(const ash::nif::MeshMaterial& M, const FString& Picture)
{
	UAshEnhance* E = GetGameInstance()->GetSubsystem<UAshEnhance>();
	return E && !Bending && !M.flows() && !M.layered() && E->Has(Picture) && OpenPackMasters();
}

UMaterialInterface* UAshAssetSubsystem::Material(const ash::nif::MeshMaterial& M, bool bPack, bool bBumps)
{
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	if (!Data || !MasterOpaque) return nullptr;
	const FString TexKey = M.baseTexture.empty() ? FString() : AssetsFromUtf8(Data->Files().resolveTexture(M.baseTexture));
	// Blending on a texture with hard-edged alpha renders as a cut-out: translucent foliage writes no depth, so it
	// sorts badly and looks see-through (remaster rule, I; docs/importer.md "Materials").
	// The leaves of plants always, soft edges or not (D67).
	// Not for a see-through material (a ghost: alpha 0.45), which a cut-out would clip away altogether.
	const bool bCutout = M.hasAlphaProperty && M.alpha > 0.99f && (M.alphaFlags & kAlphaBlend) && !(M.alphaFlags & kAlphaTest) && !TexKey.IsEmpty() && (bPlant || IsHardAlpha(TexKey));
	const bool bTest = M.hasAlphaProperty && ((M.alphaFlags & kAlphaTest) || bCutout);
	const bool bBlend = M.hasAlphaProperty && (M.alphaFlags & kAlphaBlend) && !bTest;
	const FLinearColor Diffuse(M.diffuse[0], M.diffuse[1], M.diffuse[2]);
	const FLinearColor Emissive(M.emissive[0], M.emissive[1], M.emissive[2]);
	const ash::pack::PackMaterial* Surface = bPack ? PackFor(TexKey) : nullptr;
	const bool bOurs = bBumps && !Surface && !bBlend && HasBumps(M, TexKey);
	FString Key = (Surface ? TEXT("p|") : bOurs ? TEXT("e|") : TEXT("")) + FString::Printf(TEXT("%s|%s|%d|%s|%s|%.3f|%d"), *TexKey, bTest ? (bPlant ? TEXT("f") : TEXT("m")) : bBlend ? TEXT("t") : TEXT("o"),
		int(M.vertexColors), *Diffuse.ToString(), *Emissive.ToString(), M.alpha, int(M.alphaThreshold));
	// A picture that slides over it, or a shape that bends.
	const bool bSeeThrough = Surface ? Surface->type == "translucent" : bBlend, bHoles = Surface ? Surface->type == "masked" || Surface->type == "foliage" : bTest;
	UMaterial* Moves = M.flows() || Bending ? MovingMaster(Surface != nullptr, bSeeThrough ? 2 : bHoles ? 1 : 0) : nullptr;
	if (Moves && M.flows()) Key += FString::Printf(TEXT("|flow %.4f %.4f %.3f %.2f"), M.flow[0], M.flow[1], M.flow[2], M.flow[3]);
	if (Moves && Bending) Key += TEXT("|bends ") + Bending->Key;
	const bool bLayers = !Surface && M.layered();
	if (bLayers) Key += FString::Printf(TEXT("|dark %s %d glow %s %d mirror %d"), *AssetsFromUtf8(M.darkTexture), int(M.darkUv), *AssetsFromUtf8(M.glowTexture), int(M.glowUv), int(M.mirror));
	if (TObjectPtr<UMaterialInterface>* Found = Materials.Find(Key)) return *Found;

	UMaterial* Layers = bLayers && !Moves ? LayerMasters[bBlend ? 2 : bTest ? 1 : 0].Get() : nullptr;
	UMaterialInstanceDynamic* MI = Layers ? UMaterialInstanceDynamic::Create(Layers, this) : Surface ? NewPackSurface(*Surface, Moves) : bOurs ? UMaterialInstanceDynamic::Create(bTest ? (bPlant ? MasterPackFoliage : MasterPackMasked) : MasterPackOpaque, this) : Moves ? UMaterialInstanceDynamic::Create(Moves, this) : UMaterialInstanceDynamic::Create(bTest ? (bPlant ? MasterFoliage : MasterMasked) : bBlend ? MasterTranslucent : MasterOpaque, this);
	if (Surface) {}
	else if (UTexture2D* Tex = M.baseTexture.empty() ? nullptr : Texture(M.baseTexture)) MI->SetTextureParameterValue(TEXT("BaseTexture"), Tex);
	if (bLayers)
	{
		// (A shape that bends keeps its table's column in the second set of coordinates.)
		const auto Layer = [&](const TCHAR* Name, const std::string& Picture, uint8 Uv, float Amount)
		{
			UTexture2D* Tex = Picture.empty() || (Uv && Bending) ? nullptr : Texture(Picture);
			if (!Tex) return;
			MI->SetTextureParameterValue(Name, Tex);
			MI->SetScalarParameterValue(*(FString(Name) + TEXT("Uv")), float(Uv));
			MI->SetScalarParameterValue(*(FString(Name) + TEXT("Amount")), Amount);
		};
		Layer(TEXT("Dark"), M.darkTexture, M.darkUv, 1.f);
		Layer(TEXT("Glow"), M.glowTexture, M.glowUv, 1.f);
		MI->SetScalarParameterValue(TEXT("Mirror"), M.mirror ? 1.f : 0.f);
	}
	if (bOurs) PlainMaps(MI);
	if (UAshEnhance* E = Surface ? nullptr : GetGameInstance()->GetSubsystem<UAshEnhance>()) E->Follow(MI, TexKey, bOurs);
	MI->SetScalarParameterValue(TEXT("VertexColorAmount"), M.vertexColors ? 1.f : 0.f);
	MI->SetScalarParameterValue(TEXT("Alpha"), M.alpha);
	MI->SetVectorParameterValue(TEXT("Diffuse"), Diffuse);
	if (!Surface || Surface->type != "glow") MI->SetVectorParameterValue(TEXT("Emissive"), Emissive);
	if (Moves && M.flows()) MI->SetVectorParameterValue(TEXT("Flow"), FLinearColor(M.flow[0], M.flow[1], M.flow[2], M.flow[3]));
	if (Moves && Bending)
	{
		MI->SetTextureParameterValue(TEXT("Moves"), Bending->Moves);
		if (Bending->Normals) MI->SetTextureParameterValue(TEXT("Normals"), Bending->Normals);
		MI->SetScalarParameterValue(TEXT("Points"), float(Bending->Points));
		MI->SetScalarParameterValue(TEXT("Rows"), float(Bending->Rows));
		MI->SetScalarParameterValue(TEXT("Long"), Bending->Long);
		MI->SetScalarParameterValue(TEXT("Rest"), Bending->Points > 1000 ? 30000.f : 16000.f);  // a silt strider is seen from farther off
		MI->SetScalarParameterValue(TEXT("Turns"), Bending->Normals ? 1.f : 0.f);
	}
	if (bTest) MI->SetScalarParameterValue(TEXT("ClipValue"), bCutout ? (bPlant ? 0.4f : 0.5f) : FMath::Max(1, int(M.alphaThreshold)) / 255.f);
	Materials.Add(Key, MI);
	++Stats.Materials;
	return MI;
}

// ---------------------------------------------------------------------------------------------
// Static meshes (the importer's ImportStaticMesh / BuildStaticMesh, built in memory)

// The glow close about a kwama egg, face for face: from a few steps off it hides the pattern of the egg, which then came and went with the distance.
// The owner does without it (31 December). It is the one such skin on the things and places of the data.
static bool AssetsIsSkin(const ash::nif::MeshPart& Skin, const std::vector<ash::nif::MeshPart>& Parts)
{
	if (!Skin.material.hasAlphaProperty || Skin.collision || Skin.triangles.size() < 20 || ((Skin.material.alphaFlags >> 5) & 15) != 0) return false;  // one that adds light
	const auto Box = [](const ash::nif::MeshPart& P)
	{
		FBox3f B(ForceInit);
		for (const ash::nif::Vec3& V : P.positions) B += FVector3f(V[0], V[1], V[2]);
		return B;
	};
	const FBox3f Own = Box(Skin);
	for (const ash::nif::MeshPart& P : Parts)
		if (&P != &Skin && !P.hidden && !P.collision && !P.material.hasAlphaProperty && P.triangles.size() == Skin.triangles.size())
			if (const FBox3f Body = Box(P); Own.Min.Equals(Body.Min, 1.5f) && Own.Max.Equals(Body.Max, 1.5f)) return true;
	return false;
}

const FAshRuntimeMesh& UAshAssetSubsystem::StaticMesh(const std::string& ModelPath, bool bAttached)
{
	const FString Key = AssetsFromUtf8(ash::vfs::FileSystem::normalize("meshes/" + ModelPath));
	const FString PlainKey = Key + (bAttached ? TEXT("|attached") : TEXT("")) + (bSmooth ? TEXT("|smooth") : TEXT("")) + (bRealFire ? TEXT("") : TEXT("|flatfire")) + (GetGameInstance()->GetSubsystem<UAshEnhance>()->IsOn() ? TEXT("|larger") : TEXT(""));
	const FAshRuntimeMesh* Plain = Meshes.Find(PlainKey);
	const bool bPacked = bPacksOn && HasPacks() && (!Plain || Plain->bPackable);
	const FString CacheKey = bPacked ? PlainKey + TEXT("|pack") : PlainKey;
	if (const FAshRuntimeMesh* Found = Meshes.Find(CacheKey)) return *Found;
	FAshRuntimeMesh& Out = Meshes.Add(CacheKey);
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	if (!Data || !Data->IsOwned()) return Out;
	TGuardValue<bool> Plant(bPlant, Key.StartsWith(TEXT("meshes/f/")));
	const double T0 = FPlatformTime::Seconds();

	std::vector<uint8_t> Bytes;
	std::string Err;
	ash::nif::NifFile Nif;
	ash::nif::NifError NifErr;
	// "?night1" or "?picked1" after the name asks for another state of the model.
	FString FileKey = Key, State;
	Key.Split(TEXT("?"), &FileKey, &State);
	if (!Data->Files().read(AssetsUtf8(FileKey), Bytes, Err) || !Nif.parse(Bytes.data(), Bytes.size(), NifErr))
	{
		++Stats.FailedMeshes;
		UE_LOG(LogAshAssets, Warning, TEXT("Mesh %s: %s%s"), *Key, *AssetsFromUtf8(Err), *AssetsFromUtf8(NifErr.message));
		return Out;
	}
	const int32 Branch = State.IsEmpty() ? 0 : State[State.Len() - 1] - TEXT('0');
	Out.bNight = Nif.turn("NightDaySwitch", State.StartsWith(TEXT("night")) ? Branch : 0);
	Out.bPicked = Nif.turn("HerbalismSwitch", State.StartsWith(TEXT("picked")) ? Branch : 0);
	ash::nif::ExtractOptions Extract;
	Extract.ignoreRootNodeTransform = !bAttached;
	const std::vector<ash::nif::MeshPart> Parts = ash::nif::extractMeshes(Nif, Extract);
	std::vector<const ash::nif::MeshPart*> Visual, Collision, EditorOnly;
	for (const ash::nif::MeshPart& P : Parts)
	{
		// Skinned shapes belong to actors (move step 5). Hidden shapes are skipped except collision, which is nearly
		// always flagged hidden (docs/importer.md "Meshes and collision").
		if (P.skinned || (P.hidden && !P.collision) || P.triangles.empty()) continue;
		if (AssetsIsSkin(P, Parts)) continue;
		(P.collision ? Collision : P.editorMarker ? EditorOnly : Visual).push_back(&P);
	}
	if (Visual.empty() && !EditorOnly.empty())
	{
		Visual = EditorOnly;
		Out.bEditorOnly = true;
	}
	const std::vector<ash::nif::ParticleSystem> Fires = MasterFlame && MasterSmoke ? ash::nif::extractParticles(Nif, Extract) : std::vector<ash::nif::ParticleSystem>();
	if (ash::nif::Vec3 Flame{}; (Key.StartsWith(TEXT("meshes/l/")) || !Fires.empty()) && ash::nif::lightPoint(Nif, Extract, Flame)) Out.LightAt = AshConvert::Position(Flame, AshConvert::DefaultUnitScale);
	TGuardValue<const std::vector<ash::nif::ParticleSystem>*> Burning(Particles, Fires.empty() ? nullptr : &Fires);
	if (Visual.empty() && Fires.empty())
	{
		++Stats.EmptyMeshes;
		return Out;
	}
	const ash::nif::CollisionHint Hint = ash::nif::collisionHint(Nif);
	const bool bScum = Key.Contains(TEXT("_scum_"));  // swamp scum: wade through it (docs/importer.md)
	// The small marker the editor shows for what is only a sound or a script is nothing to walk into (the owner stood on one in a tomb);
	// the other of the kind, a box, is an invisible wall.
	const bool bMarker = Out.bEditorOnly && Key.EndsWith(TEXT("/editormarker.nif"));
	Out.bNoCollision = bMarker || (!Out.bEditorOnly && (bScum || Hint.noCollision || (Hint.hasCollisionRoot && Collision.empty())));
	// What is only to be looked at (the water of a pond) is left out of what is solid.
	if (const auto Through = [](const ash::nif::MeshPart* P) { return P->walkedThrough; }; Collision.empty() && std::any_of(Visual.begin(), Visual.end(), Through))
	{
		for (const ash::nif::MeshPart* P : Visual) if (!Through(P)) Collision.push_back(P);
		Out.bNoCollision |= Collision.empty();
	}
	// The rocks of the land have a crate of ten triangles for walking on, and one sank into them to the thighs (the owner, 31 December): what is seen of a
	// rock is what one stands on.
	if (Key.Contains(TEXT("/terrain_rock")))
	{
		const auto Many = [](const std::vector<const ash::nif::MeshPart*>& Of) { size_t N = 0; for (const ash::nif::MeshPart* P : Of) N += P->triangles.size(); return N; };
		if (!Collision.empty() && !Visual.empty() && Many(Collision) * 2 < Many(Visual)) Collision.clear();
	}
	if (HasPacks())
	{
		const ash::pack::Pack* From = nullptr;
		Out.bPackable = !bAttached && Packs->mesh(AssetsUtf8(Key), From);
		for (const ash::nif::MeshPart* P : Visual)
			Out.bPackable = Out.bPackable || (!P->material.baseTexture.empty() && Packs->texture(Data->Files().resolveTexture(P->material.baseTexture)));
	}
	if (bPacked && !bAttached) Out.Mesh = BuildPackMesh(Key, Visual);
	// A pack's own solid shape stands in for whatever the original had (docs/packs-and-mods.md, "Solid shapes").
	ash::nif::MeshPart SolidPart;
	if (const TSharedPtr<ash::pack::Solid> Own = Out.Mesh ? PackSolid(Key) : nullptr)
	{
		SolidPart.positions = Own->points;
		SolidPart.normals.assign(Own->points.size(), {0.f, 0.f, 1.f});
		for (const auto& T : Own->triangles) SolidPart.triangles.push_back({uint16_t(T[0]), uint16_t(T[1]), uint16_t(T[2])});
		Collision = {&SolidPart};
		Out.bNoCollision = false;
		Solids.Add(Out.Mesh, Own);
	}
	std::vector<ash::nif::MeshPart> Fine;
	if (UAshEnhance* Ours = GetGameInstance()->GetSubsystem<UAshEnhance>(); Ours->IsOn() && !Out.Mesh && !Out.bEditorOnly && !bPlant && !bAttached && State.IsEmpty() && Fires.empty() && !(bPacked && Out.bPackable))
	{
		UAshEnhance::Seen(Parts, Fine);
		if (Fine.size() == Visual.size() && Ours->Raise(FileKey, Fine))
		{
			const double Began = FPlatformTime::Seconds();
			std::vector<const ash::nif::MeshPart*> Raised;
			for (const ash::nif::MeshPart& P : Fine) Raised.push_back(&P);
			Out.Mesh = BuildMesh(Raised, false, true, bPacked, &Visual);  // from afar as it was
			if (UBodySetup* Body = Out.Mesh && !Out.bNoCollision ? Out.Mesh->GetBodySetup() : nullptr) Body->CollisionTraceFlag = CTF_UseComplexAsSimple;
			if (Out.Mesh && Collision.empty()) Collision = Visual;  // what is walked into stays as it was
			UE_LOG(LogAshAssets, Verbose, TEXT("Raised: %s, %.0f ms"), *Key, (FPlatformTime::Seconds() - Began) * 1000.0);
		}
		else Fine.clear();
	}
	if (!Out.Mesh && bSmooth && !Out.bEditorOnly && !bPlant)
	{
		for (const ash::nif::MeshPart* P : Visual) Fine.push_back(*P);
		if (ash::nif::smoothModel(Fine))
		{
			std::vector<const ash::nif::MeshPart*> Round;
			for (const ash::nif::MeshPart& P : Fine) Round.push_back(&P);
			Out.Mesh = BuildMesh(Round, false, true, bPacked, &Visual);
			// What is walked into is the original's shape all the same.
			if (UBodySetup* Body = Out.Mesh && !Out.bNoCollision ? Out.Mesh->GetBodySetup() : nullptr) Body->CollisionTraceFlag = CTF_UseComplexAsSimple;
			if (Out.Mesh && Collision.empty()) Collision = Visual;
			++Stats.Smoothed;
		}
	}
	if (Out.Mesh && !Fine.empty()) {}
	else if (!Out.Mesh && Particles)
	{
		// Nobody bumps into a flame: what is walked into is the solid part alone.
		Out.Mesh = BuildMesh(Visual, false, true, bPacked);
		if (Visual.empty()) Out.bNoCollision = true;
		else if (Collision.empty()) Collision = Visual;
		if (UBodySetup* Body = Out.Mesh && !Out.bNoCollision ? Out.Mesh->GetBodySetup() : nullptr) Body->CollisionTraceFlag = CTF_UseComplexAsSimple;
	}
	else if (!Out.Mesh) Out.Mesh = BuildMesh(Visual, false, Out.bNoCollision, bPacked);
	else
	{
		if (Collision.empty()) Collision = Visual;  // the original's shape is still what is walked into
		if (UBodySetup* Body = Out.Mesh->GetBodySetup()) Body->CollisionTraceFlag = CTF_UseComplexAsSimple;
	}
	if (UBodySetup* Body = Out.Mesh ? Out.Mesh->GetBodySetup() : nullptr; Body && Out.bNoCollision) Body->CollisionTraceFlag = CTF_UseSimpleAsComplex;
	if (Out.Mesh && !Collision.empty() && !Out.bNoCollision)
		if (UStaticMesh* Col = BuildMesh(Collision, true, false))
		{
			// The dedicated collision geometry (RootCollisionNode) becomes the complex collision: the shape already worked out
			// for it is shared. (UStaticMesh::ComplexCollisionMesh would do the same, but only in the editor.)
			UBodySetup* Body = Out.Mesh->GetBodySetup();
			if (UBodySetup* Own = Col->GetBodySetup(); Body && Own)
			{
				Body->InvalidatePhysicsData();
				Body->TriMeshGeometries = Own->TriMeshGeometries;
				Body->bCreatedPhysicsMeshes = true;
			}
		}
	if (Out.Mesh)
	{
		++Stats.Meshes;
		MeshSource.Add(Out.Mesh, {ModelPath, bAttached});
	}
	Stats.Seconds += FPlatformTime::Seconds() - T0;
	if (!bPacked || Out.bPackable) return Out;
	// No pack touches it: the same mesh serves both ways.
	const FAshRuntimeMesh Same = Out;
	return Meshes.Add(PlainKey, Same);
}


const FAshMovingModel* UAshAssetSubsystem::Moving(const std::string& ModelPath)
{
	const FString Key = AssetsFromUtf8(ash::vfs::FileSystem::normalize("meshes/" + ModelPath));
	const bool bPacked = bPacksOn && HasPacks();
	const FString CacheKey = Key + (bPacked ? TEXT("|pack") : TEXT("")) + (bRealFire ? TEXT("") : TEXT("|flatfire")) + (GetGameInstance()->GetSubsystem<UAshEnhance>()->IsOn() ? TEXT("|larger") : TEXT(""));
	if (const TSharedPtr<FAshMovingModel>* Found = MovingModels.Find(CacheKey)) return Found->Get();
	MovingModels.Add(CacheKey);
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	const ash::pack::Pack* From = nullptr;
	if (!Data || !Data->IsOwned() || (bPacked && Packs->mesh(AssetsUtf8(Key), From))) return nullptr;
	std::vector<uint8_t> Bytes;
	std::string Err;
	ash::nif::NifFile Nif;
	ash::nif::NifError NifErr;
	if (!Data->Files().read(AssetsUtf8(Key), Bytes, Err) || !Nif.parse(Bytes.data(), Bytes.size(), NifErr)) return nullptr;
	ash::nif::ExtractOptions Extract;
	Extract.ignoreRootNodeTransform = true;
	const std::vector<ash::nif::MeshPart> Parts = ash::nif::extractMeshes(Nif, Extract);
	if (ash::nif::Bending Bends = MovingMaster(false, 0) ? ash::nif::bendingParts(Nif, Parts, Extract) : ash::nif::Bending(); Bends.any())
	{
		const TSharedPtr<FAshMovingModel> Made = BendingModel(ModelPath, Key, Parts, MoveTemp(Bends), bPacked);
		MovingModels.Add(CacheKey, Made);
		return Made.Get();
	}
	ash::nif::Moving Moves = ash::nif::movingParts(Nif, Parts, Extract);
	if (!Moves.any()) return nullptr;

	const ash::nif::CollisionHint Hint = ash::nif::collisionHint(Nif);
	bool bOwnShape = false;
	for (const ash::nif::MeshPart& P : Parts) bOwnShape |= P.collision && !P.triangles.empty();
	const bool bSolid = !Hint.noCollision && (bOwnShape || !Hint.hasCollisionRoot);
	TMap<int32, TPair<std::vector<const ash::nif::MeshPart*>, std::vector<const ash::nif::MeshPart*>>> Of;  // by node: seen, solid
	Of.Add(-1);
	bool bAnySeen = false;
	for (size_t I = 0; I < Parts.size(); ++I)
	{
		const ash::nif::MeshPart& P = Parts[I];
		if (P.skinned || (P.hidden && !P.collision && !Moves.showsUnder(Moves.nodeOf[I])) || P.triangles.empty() || (P.editorMarker && !P.collision)) continue;
		const int32 Node = Moves.nodeOf[I];
		if (!P.collision) { Of.FindOrAdd(Node).Key.push_back(&P); bAnySeen |= Node >= 0; }
		// What turns for ever is walked into as it stands in the file: its outline hardly changes, and moving solid shapes is dear.
		if (bSolid && P.collision == bOwnShape && !P.walkedThrough) Of.FindOrAdd(Moves.cyclesUnder(Node) ? -1 : Node).Value.push_back(&P);
	}
	if (!bAnySeen) return nullptr;
	const std::vector<ash::nif::ParticleSystem> Fires = MasterFlame && MasterSmoke ? ash::nif::extractParticles(Nif, Extract) : std::vector<ash::nif::ParticleSystem>();
	TSharedPtr<FAshMovingModel> Out = MakeShared<FAshMovingModel>();
	for (const auto& [Node, Both] : Of)
	{
		FAshMovingModel::FPiece& Piece = Out->Pieces.AddDefaulted_GetRef();
		Piece.Node = Node;
		{
			TGuardValue<const std::vector<ash::nif::ParticleSystem>*> Burning(Particles, Node < 0 && !Fires.empty() ? &Fires : nullptr);
			if (!Both.Key.empty() || Particles) Piece.Seen = BuildMesh(Both.Key, false, true, bPacked);
		}
		if (!Both.Value.empty()) Piece.Solid = BuildMesh(Both.Value, true, false);
		if (Piece.Seen) MovingMeshes.Add(Piece.Seen);
		if (Piece.Solid) MovingMeshes.Add(Piece.Solid);
		if (Node >= 0) { Out->bCycles |= Moves.cyclesUnder(Node); Out->bPlays |= Moves.playsUnder(Node); }
	}
	Out->Moves = MoveTemp(Moves);
	MovingModels.Add(CacheKey, Out);
	return Out.Get();
}

const FAshMovingModel* UAshAssetSubsystem::HeldBow(const std::string& ModelPath)
{
	const FString Key = AssetsFromUtf8(ash::vfs::FileSystem::normalize("meshes/" + ModelPath));
	const bool bPacked = bPacksOn && HasPacks();
	const FString CacheKey = Key + (bPacked ? TEXT("|pack") : TEXT(""));
	if (const TSharedPtr<FAshMovingModel>* Found = HeldBows.Find(CacheKey)) return Found->Get();
	HeldBows.Add(CacheKey);
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	const ash::pack::Pack* From = nullptr;
	if (!Data || !Data->IsOwned() || !MovingMaster(false, 0) || (bPacked && Packs->mesh(AssetsUtf8(Key), From))) return nullptr;
	std::vector<uint8_t> Bytes;
	std::string Err;
	ash::nif::NifFile Nif;
	ash::nif::NifError NifErr;
	if (!Data->Files().read(AssetsUtf8(Key), Bytes, Err) || !Nif.parse(Bytes.data(), Bytes.size(), NifErr)) return nullptr;
	ash::nif::ExtractOptions Extract;
	Extract.ignoreRootNodeTransform = false;  // as everything in a hand
	const std::vector<ash::nif::MeshPart> Parts = ash::nif::extractMeshes(Nif, Extract);
	ash::nif::Bending Bends = ash::nif::bendingParts(Nif, Parts, Extract, 30, 320, true);
	if (!Bends.any()) return nullptr;
	const TSharedPtr<FAshMovingModel> Made = BendingModel(ModelPath, Key, Parts, MoveTemp(Bends), bPacked);
	HeldBows.Add(CacheKey, Made);
	return Made.Get();
}

// A table of numbers for the graphics card: a row for each moment, a column for each point.
static UTexture2D* BendingTable(const std::vector<ash::nif::Vec3>& From, int32 Width, int32 Height, float Scale)
{
	UTexture2D* T = NewObject<UTexture2D>(GetTransientPackage(), NAME_None, RF_Transient);
	FTexturePlatformData* PD = new FTexturePlatformData();
	PD->SizeX = Width;
	PD->SizeY = Height;
	PD->PixelFormat = PF_FloatRGBA;
	PD->SetNumSlices(1);
	FTexture2DMipMap* Mip = new FTexture2DMipMap(Width, Height, 1);
	Mip->BulkData.Lock(LOCK_READ_WRITE);
	FFloat16Color* Out = reinterpret_cast<FFloat16Color*>(Mip->BulkData.Realloc(int64(Width) * Height * sizeof(FFloat16Color)));
	for (int64 I = 0; I < int64(Width) * Height; ++I)
	{
		const FVector3f V = AshConvert::Position3f(From[size_t(I)][0], From[size_t(I)][1], From[size_t(I)][2], Scale);
		Out[I] = FFloat16Color(FLinearColor(V.X, V.Y, V.Z, 1.f));
	}
	Mip->BulkData.Unlock();
	PD->Mips.Add(Mip);
	T->SetPlatformData(PD);
	T->SRGB = false;
	T->Filter = TF_Bilinear;
	T->AddressX = T->AddressY = TA_Clamp;
	T->NeverStream = true;
	T->CompressionSettings = TC_HDR;
	T->UpdateResource();
	return T;
}

// One mesh whose points the graphics card moves. What is walked into stays as the file puts it.
TSharedPtr<FAshMovingModel> UAshAssetSubsystem::BendingModel(const std::string& ModelPath, const FString& Key, const std::vector<ash::nif::MeshPart>& Parts, ash::nif::Bending&& Bends, bool bPacked)
{
	if (Bends.points > 16384) return nullptr;  // wider than a table can be; none in the data
	const double T0 = FPlatformTime::Seconds();
	std::vector<const ash::nif::MeshPart*> Seen;
	FBending Table;
	for (size_t I = 0; I < Parts.size(); ++I)
	{
		if (Bends.firstOf[I] >= 0 && !Parts[I].editorMarker) { Table.First.Add(&Parts[I], Bends.firstOf[I]); Seen.push_back(&Parts[I]); }
	}
	if (Seen.empty()) return nullptr;
	for (const ash::nif::Vec3& M : Bends.moves) Table.Most = FMath::Max3(Table.Most, FMath::Max(FMath::Abs(M[0]), FMath::Abs(M[1])), FMath::Abs(M[2]));
	Table.Most *= kUnitScale;
	Table.Key = Key;
	Table.Points = Bends.points;
	Table.Rows = Bends.frames;
	Table.Long = Bends.length;
	Table.Moves = BendingTable(Bends.moves, Bends.points, Bends.frames, kUnitScale);
	// On a big animal the light hardly shows how it leans, and its table would be megabytes.
	if (Bends.normals.size() < 200000) Table.Normals = BendingTable(Bends.normals, Bends.points, Bends.frames, 1.f);
	TSharedPtr<FAshMovingModel> Out = MakeShared<FAshMovingModel>();
	FAshMovingModel::FPiece& Piece = Out->Pieces.AddDefaulted_GetRef();
	{
		TGuardValue<const FBending*> Now(Bending, &Table);
		Piece.Seen = BuildMesh(Seen, false, true, bPacked);
	}
	if (const FAshRuntimeMesh& Still = StaticMesh(ModelPath); Still.Mesh && !Still.bNoCollision) Piece.Solid = Still.Mesh;

	Out->Moves.clips = Bends.clips;
	Out->Moves.sounds = Bends.sounds;
	Out->bCycles = Bends.cycles;
	Out->bPlays = !Bends.cycles;
	Out->bCloth = Out->Moves.findClip("Idle3") && Bends.points < 1000;
	Bends.normals = {};  // the graphics card has them
	Bends.moves = {};
	UE_LOG(LogAshAssets, Display, TEXT("%s bends: %d points, %d moments of %.1f s, up to %.0f cm, %.0f ms"), *Key, Bends.points, Bends.frames, Bends.length, Table.Most,
		(FPlatformTime::Seconds() - T0) * 1000.0);
	Out->Bend = std::make_shared<const ash::nif::Bending>(MoveTemp(Bends));
	if (Piece.Seen) MovingMeshes.Add(Piece.Seen);
	return Piece.Seen ? Out : nullptr;
}

// Burning gas, as told by its picture. Sparks, glows and spells keep their squares.
bool UAshAssetSubsystem::IsBlaze(const ash::nif::ParticleSystem& P) const
{
	const std::string Picture = ash::esm::toLowerAscii(P.material.baseTexture);
	return bRealFire && MasterBlaze && P.adds && Picture.find("firealpha") != std::string::npos && Picture.find("vfx_") == std::string::npos && std::cos(P.tilt) > 0.7f
		&& (P.emitter.applyRotation({0.f, 0.f, 1.f})[2] > 0.7f);
}

// A box around the flame; its corners know where they are in it, and the material does the rest.
void UAshAssetSubsystem::AppendBlaze(FMeshDescription& Into, const ash::nif::ParticleSystem& P, FName Slot, FBox3f& Reach, const std::vector<const ash::nif::MeshPart*>& Holder)
{
	FStaticMeshAttributes Attr(Into);
	const FPolygonGroupID Group = Into.CreatePolygonGroup();
	Attr.GetPolygonGroupMaterialSlotNames()[Group] = Slot;
	// As far as its particles would rise and spread before they have shrunk away.
	const float Size = P.size * kUnitScale, Rise = P.speed * P.life * kUnitScale;
	float Radius = Size * 0.95f + Rise * FMath::Tan(FMath::Min(P.tiltSpread, 0.6f)) * 0.3f + FMath::Max(P.box[0], P.box[1]) * 0.5f * kUnitScale;
	float Height = Rise * 0.6f + Size * 1.3f;
	// No wider than what it burns on: a torch's flame stood out all round its head (the owner, D120).
	{
		const FVector3f At = AshConvert::Position3f(P.emitter.translation[0], P.emitter.translation[1], P.emitter.translation[2], kUnitScale);
		float Head = 0.f;
		for (const ash::nif::MeshPart* Part : Holder)
			for (const auto& V : Part->positions)
			{
				const FVector3f Off = AshConvert::Position3f(V[0], V[1], V[2], kUnitScale) - At;
				if (Off.Z < Size * 0.6f && Off.Z > -Size * 1.6f && Off.Size2D() < Radius * 1.6f) Head = FMath::Max(Head, float(Off.Size2D()));
			}
		const float Was = Radius;
		if (Head > 0.5f) Radius = FMath::Min(Radius, FMath::Max(Head * 0.8f, Was * 0.2f));  // it sways a fifth beyond its radius
		// A narrower flame is a lower one, but less so.
		Height *= FMath::Sqrt(Radius / Was);
		UE_LOG(LogAshAssets, Verbose, TEXT("Flame: %.1f cm wide on %.1f, was %.1f; %.1f high"), Radius * 2.f, Head * 2.f, Was * 2.f, Height);
	}
	const FVector3f Foot = AshConvert::Position3f(P.emitter.translation[0], P.emitter.translation[1], P.emitter.translation[2], kUnitScale) - FVector3f(0, 0, Size * 0.55f);
	FVertexID Corners[8];
	FVector3f Offs[8];
	for (int32 I = 0; I < 8; ++I)
	{
		Offs[I] = FVector3f((I & 1 ? 1.25f : -1.25f) * Radius, (I & 2 ? 1.25f : -1.25f) * Radius, I & 4 ? Height * 1.12f : -0.02f * Height);
		Corners[I] = Into.CreateVertex();
		Attr.GetVertexPositions()[Corners[I]] = Foot + Offs[I];
	}
	static const int32 Sides[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
	for (const auto& S : Sides)
	{
		FVertexInstanceID V[4];
		const FVector3f Out = FVector3f::CrossProduct(Offs[S[2]] - Offs[S[0]], Offs[S[1]] - Offs[S[0]]).GetSafeNormal();
		for (int32 K = 0; K < 4; ++K)
		{
			V[K] = Into.CreateVertexInstance(Corners[S[K]]);
			const FVector3f& Off = Offs[S[K]];
			Attr.GetVertexInstanceNormals()[V[K]] = Out;
			Attr.GetVertexInstanceTangents()[V[K]] = AshAnyTangent(Out);
			Attr.GetVertexInstanceBinormalSigns()[V[K]] = 1.f;
			Attr.GetVertexInstanceColors()[V[K]] = FVector4f(1, 1, 1, 1);
			Attr.GetVertexInstanceUVs().Set(V[K], 0, FVector2f(Off.X, Off.Y));
			Attr.GetVertexInstanceUVs().Set(V[K], 1, FVector2f(Off.Z, Radius));
			Attr.GetVertexInstanceUVs().Set(V[K], 2, FVector2f(Height, 0.f));
		}
		Into.CreateTriangle(Group, TArray<FVertexInstanceID>{V[0], V[1], V[2]});
		Into.CreateTriangle(Group, TArray<FVertexInstanceID>{V[0], V[2], V[3]});
	}
	const float Any = FMath::Max(Height * 1.12f, Radius * 1.8f);  // it stays upright when the lamp is tilted
	Reach += FBox3f(Foot - FVector3f(Any), Foot + FVector3f(Any));
}

UMaterialInterface* UAshAssetSubsystem::ParticleMaterial(const ash::nif::ParticleSystem& P)
{
	if (IsBlaze(P))
	{
		UMaterialInstanceDynamic* Fire = UMaterialInstanceDynamic::Create(MasterBlaze, this);
		Fire->SetScalarParameterValue(TEXT("Speed"), FMath::Max(12.f, P.speed * kUnitScale));
		return Fire;
	}
	UMaterialInstanceDynamic* MI = UMaterialInstanceDynamic::Create(P.adds ? MasterFlame : MasterSmoke, this);
	if (bRealFire)
	{
		const bool bSpark = P.adds && P.material.baseTexture.find("spark") != std::string::npos;
		// Embers are small, bright and tossed about; smoke rolls.
		if (bSpark)
		{
			MI->SetScalarParameterValue(TEXT("Smaller"), 0.55f);
			MI->SetScalarParameterValue(TEXT("Stir"), P.size * kUnitScale * 0.45f);
		}
		else if (!P.adds) MI->SetScalarParameterValue(TEXT("Stir"), P.size * kUnitScale * 0.25f);
		MI->SetScalarParameterValue(TEXT("Turning"), 1.f);
		MI->SetScalarParameterValue(TEXT("Softness"), P.size * kUnitScale * (P.adds ? 0.3f : 0.8f));
	}
	if (UTexture2D* T = Texture(P.material.baseTexture)) MI->SetTextureParameterValue(TEXT("BaseTexture"), T);
	MI->SetScalarParameterValue(TEXT("Size"), P.size * kUnitScale);
	MI->SetScalarParameterValue(TEXT("Grow"), P.grow);
	MI->SetScalarParameterValue(TEXT("Fade"), P.fade);
	MI->SetScalarParameterValue(TEXT("Bright"), P.adds ? (bRealFire && P.material.baseTexture.find("spark") != std::string::npos ? 5.f : 0.4f) : 0.6f);  // tuned by eye: a dozen flames lie over each other
	const FVector3f Pull = AshConvert::Position3f(P.pull[0], P.pull[1], P.pull[2], kUnitScale);
	MI->SetVectorParameterValue(TEXT("Pull"), FLinearColor(Pull.X, Pull.Y, Pull.Z, 0.f));
	const TCHAR* Names[4] = {TEXT("C0"), TEXT("C1"), TEXT("C2"), TEXT("C3")};
	// The fire pictures are pinkish where they are thin; real flames go to orange.
	const FLinearColor Warm = P.adds && P.material.baseTexture.find("fire") != std::string::npos ? FLinearColor(1.f, 0.7f, 0.35f) : FLinearColor::White;
	for (int32 I = 0; I < 4; ++I) MI->SetVectorParameterValue(Names[I], FLinearColor(P.colours[I][0], P.colours[I][1], P.colours[I][2]) * Warm);
	MI->SetVectorParameterValue(TEXT("Alphas"), FLinearColor(P.colours[0][3], P.colours[1][3], P.colours[2][3], P.colours[3][3]) * P.material.alpha);
	return MI;
}

void UAshAssetSubsystem::AppendParticles(FMeshDescription& Into, const ash::nif::ParticleSystem& P, FName Slot, FBox3f& Reach)
{
	FStaticMeshAttributes Attr(Into);
	const FPolygonGroupID Group = Into.CreatePolygonGroup();
	Attr.GetPolygonGroupMaterialSlotNames()[Group] = Slot;
	const float Size = P.size * kUnitScale;
	const FVector3f Pull = AshConvert::Position3f(P.pull[0], P.pull[1], P.pull[2], kUnitScale);
	for (const ash::nif::ParticleStart& S : ash::nif::particleStarts(P))
	{
		const FVector3f At = AshConvert::Position3f(S.at[0], S.at[1], S.at[2], kUnitScale);
		const FVector3f Way = AshConvert::Direction3f(S.direction[0], S.direction[1], S.direction[2]).GetSafeNormal();
		const float Speed = S.speed * kUnitScale;
		FVertexInstanceID V[4];
		for (int32 I = 0; I < 4; ++I)
		{
			const FVector2f C(I == 1 || I == 2 ? 1.f : 0.f, I > 1 ? 1.f : 0.f);
			const FVertexID Vert = Into.CreateVertex();
			Attr.GetVertexPositions()[Vert] = At + FVector3f(C.X * 2 - 1, 0.f, 1 - C.Y * 2) * Size;
			V[I] = Into.CreateVertexInstance(Vert);
			Attr.GetVertexInstanceNormals()[V[I]] = Way;
			Attr.GetVertexInstanceTangents()[V[I]] = AshAnyTangent(Way);
			Attr.GetVertexInstanceBinormalSigns()[V[I]] = 1.f;
			Attr.GetVertexInstanceColors()[V[I]] = FVector4f(1, 1, 1, 1);
			Attr.GetVertexInstanceUVs().Set(V[I], 0, C);
			Attr.GetVertexInstanceUVs().Set(V[I], 1, FVector2f(Speed, S.phase));
			Attr.GetVertexInstanceUVs().Set(V[I], 2, FVector2f(S.life, 0.f));
		}
		Into.CreateTriangle(Group, TArray<FVertexInstanceID>{V[0], V[1], V[2]});
		Into.CreateTriangle(Group, TArray<FVertexInstanceID>{V[0], V[2], V[3]});
		for (const float T : {0.f, S.life * 0.5f, S.life})
		{
			const FVector3f Then = At + Way * Speed * T + Pull * (0.5f * T * T);
			Reach += FBox3f(Then - FVector3f(Size * 1.42f), Then + FVector3f(Size * 1.42f));
		}
	}
}

void UAshAssetSubsystem::LookFromUnderWater(bool bUnder)
{
	if (!Water) return;
	Water->SetScalarParameterValue(TEXT("Specular"), bUnder ? 0.f : 0.25f);
	Water->SetScalarParameterValue(TEXT("Roughness"), bUnder ? 1.f : 0.08f);
}

void UAshAssetSubsystem::AppendFires(FMeshDescription& Into, FAshMeshSlots& Slots, const std::vector<const ash::nif::MeshPart*>& Holder, FFires& Fires)
{
	if (!Particles) return;
	for (ash::nif::ParticleSystem P : *Particles)
	{
		// Torches, hearths and candles burn a little lower than their particles would say (the owner, D120).
		if (bRealFire && P.adds && P.material.baseTexture.find("spark") == std::string::npos) { P.size *= kFlameSize; P.speed *= kFlameSize; }
		const FName Slot = Slots.Slot(ParticleMaterial(P));
		Fires.Slots.Add(Slot);
		if (IsBlaze(P)) AppendBlaze(Into, P, Slot, Fires.Reach, Holder);
		else AppendParticles(Into, P, Slot, Fires.Reach);
	}
}

void UAshAssetSubsystem::MarkFires(UStaticMesh* Mesh, const FFires& Fires)
{
	if (Fires.Slots.IsEmpty()) return;
	// Fire throws no shadow and rays pass it by; it reaches further than the squares it is built from.
	const TArray<FStaticMaterial>& Made = Mesh->GetStaticMaterials();
	for (FStaticMeshLODResources& L : Mesh->GetRenderData()->LODResources)
		for (FStaticMeshSection& S : L.Sections)
			if (Made.IsValidIndex(S.MaterialIndex) && Fires.Slots.Contains(Made[S.MaterialIndex].MaterialSlotName)) S.bCastShadow = S.bVisibleInRayTracing = false;
	const FBox Now = Mesh->GetBoundingBox();
	Mesh->SetPositiveBoundsExtension(FVector::Max(FVector::ZeroVector, FVector(Fires.Reach.Max) - Now.Max));
	Mesh->SetNegativeBoundsExtension(FVector::Max(FVector::ZeroVector, Now.Min - FVector(Fires.Reach.Min)));
	Mesh->CalculateExtendedBounds();
}

UStaticMesh* UAshAssetSubsystem::BuildMesh(const std::vector<const ash::nif::MeshPart*>& Parts, bool bForCollision, bool bNoCollision, bool bPack,
	const std::vector<const ash::nif::MeshPart*>* FromAfar)
{
	FMeshDescription Desc, Low;
	FAshMeshSlots Slots;
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	const bool bFires = Particles && !bForCollision, bBends = Bending && !bForCollision && !Particles;
	FFires Fires;
	const auto Fill = [&](FMeshDescription& Into, const std::vector<const ash::nif::MeshPart*>& From)
	{
		FStaticMeshAttributes Attr(Into);
		Attr.Register();
		const bool bSecond = !bForCollision && std::any_of(From.begin(), From.end(), [](const ash::nif::MeshPart* P) { return P->material.darkUv || P->material.glowUv; });
		Attr.GetVertexInstanceUVs().SetNumChannels(bFires ? 3 : bBends || bSecond ? 2 : 1);
		for (const ash::nif::MeshPart* P : From)
		{
			UMaterialInterface* Mat = bForCollision ? nullptr : Material(P->material, bPack, true);
			// Only a pack's surface, or one of ours, has a normal map, which needs tangents that follow the texture.
			const FString Picture = bForCollision || P->material.baseTexture.empty() ? FString() : AssetsFromUtf8(Data->Files().resolveTexture(P->material.baseTexture));
			const bool bTangents = !Picture.IsEmpty() && ((bPack && PackFor(Picture)) || HasBumps(P->material, Picture));
			const int32 Before = Into.VertexInstances().Num();
			AshAppendShape(Into, *P, P->uvSets.empty() ? nullptr : &P->uvSets[0], &P->colors, nullptr, Slots.Slot(Mat), bTangents);
			if (bSecond && !bBends && !bFires && P->uvSets.size() > 1 && P->uvSets[1].size() == P->positions.size())
				for (int32 V = 0; V < int32(P->positions.size()); ++V) Attr.GetVertexInstanceUVs().Set(FVertexInstanceID(Before + V), 1, FVector2f(P->uvSets[1][V][0], P->uvSets[1][V][1]));
			if (const int32* First = bBends ? Bending->First.Find(P) : nullptr)  // each point knows its column in the table
				for (int32 V = 0; V < int32(P->positions.size()); ++V) Attr.GetVertexInstanceUVs().Set(FVertexInstanceID(Before + V), 1, FVector2f(float(*First + V), 0.f));
		}
		if (bFires) AppendFires(Into, Slots, From, Fires);
	};
	Fill(Desc, Parts);
	if (Desc.Triangles().Num() == 0) return nullptr;
	TArray<const FMeshDescription*> Levels{&Desc};
	if (FromAfar) { Fill(Low, *FromAfar); Levels.Add(&Low); }

	UStaticMesh* Mesh = NewObject<UStaticMesh>(this, NAME_None, RF_Transient);
	Mesh->SetStaticMaterials(Slots.Materials);
	if (bForCollision) Mesh->bSupportRayTracing = false;  // never seen: no shape for rays, of which a place that loads makes thousands (D102)
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bBuildSimpleCollision = false;
	Params.bCommitMeshDescription = false;
	Params.bFastBuild = true;
	Params.bAllowCpuAccess = !bNoCollision;  // complex collision is cooked from the CPU copy
	Mesh->bAllowCPUAccess = Params.bAllowCpuAccess;  // the editor does without; the game itself does not
	if (bBends)  // columns above 2048 are no whole numbers in half precision
	{
		UStaticMesh::FBuildMeshDescriptionsLODParams Fine;
		Fine.bUseFullPrecisionUVs = true;
		Params.PerLODOverrides.Init(Fine, Levels.Num());
	}
	Mesh->BuildFromMeshDescriptions(Levels, Params);
	if (bBends)
	{
		Mesh->SetPositiveBoundsExtension(FVector(Bending->Most));
		Mesh->SetNegativeBoundsExtension(FVector(Bending->Most));
		Mesh->CalculateExtendedBounds();
	}
	if (FromAfar) { Mesh->GetRenderData()->ScreenSize[0] = 1.f; Mesh->GetRenderData()->ScreenSize[1] = 0.18f; }
	if (bFires) MarkFires(Mesh, Fires);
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
