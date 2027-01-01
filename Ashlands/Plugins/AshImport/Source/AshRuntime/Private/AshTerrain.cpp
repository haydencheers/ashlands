// Terrain built at runtime from LAND and LTEX records (docs/architecture.md §6 step 4, docs/importer.md "Terrain").
// The same layout as the importer's terrain: one 65 x 65 vertex mesh per cell, a texture array of every land texture,
// and an 18 x 18 index per cell (16 x 16 tiles plus a border from the neighbours) that the terrain master blends.
#include "AshAssets.h"
#include "ash/world/LandEdges.h"
#include "Async/ParallelFor.h"
#include "AshCells.h"
#include "AshMeshBuild.h"

#include "Async/Async.h"

#include "AshData.h"
#include "AshScripts.h"
#include "AshUnits.h"

#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/Texture2DArray.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshOperations.h"
#include "TextureResource.h"

#include "ash/esm/WorldDatabase.h"
#include "ash/image/Image.h"
#include "ash/world/SeaFloor.h"
#include "ash/vfs/FileSystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshTerrain, Log, All);

void AshMarkRuntimeMesh(UStaticMesh* Mesh);

namespace
{
constexpr int32 kTerrainLandSize = 256;  // every shipped land texture is 256 x 256 (docs/importer.md)
constexpr int32 kTerrainIndexSize = 18;
FString TerrainFromUtf8(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
}

const ash::esm::WorldDatabase* UAshAssetSubsystem::Records() const
{
	const UAshScriptSubsystem* Scripts = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	return Scripts ? Scripts->World() : nullptr;
}

int32 UAshAssetSubsystem::LandSlot(uint16 SourceFile, uint16 VtexValue)
{
	if (VtexValue == 0) return 0;
	const ash::esm::WorldDatabase* Db = Records();
	const ash::esm::LandTexture* Tex = Db ? Db->findLandTexture(SourceFile, VtexValue) : nullptr;
	if (!Tex) return 0;
	const int32* Slot = LandSlots.Find(Tex);
	return Slot ? *Slot : 0;
}

UTexture2DArray* UAshAssetSubsystem::LandTextures()
{
	if (LandArray) return LandArray;
	const ash::esm::WorldDatabase* Db = Records();
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	if (!Db || !Data || !Data->IsOwned()) return nullptr;
	const double T0 = FPlatformTime::Seconds();

	// Slot 0 is the default land texture; then every LTEX in load order (the importer's numbering).
	std::vector<std::string> Names{"_land_default.dds"};
	for (const auto& [Key, Tex] : Db->landTextures())
	{
		if (Tex.id == "Sand") SeaFloorSlot = int32(Names.size());
		LandSlots.Add(&Tex, int32(Names.size()));
		Names.push_back(Tex.texture);
	}
	const int32 Slices = int32(Names.size());
	int32 Levels = 0;
	for (int32 S = kTerrainLandSize; S >= 1; S /= 2) ++Levels;

	// BGRA8 with a CPU mip chain (I): about 350 KB a slice. Block compression can come with the cache (step 7).
	TArray<TArray64<uint8>> MipData;
	MipData.SetNum(Levels);
	for (int32 L = 0; L < Levels; ++L)
	{
		const int64 S = kTerrainLandSize >> L;
		MipData[L].SetNumZeroed(S * S * 4 * Slices);
	}
	LandAverage.Init(FLinearColor(0.2f, 0.2f, 0.2f), Slices);
	int32 Missing = 0;
	TArray<FString> Files;  // by slot, for art packs
	for (int32 Slice = 0; Slice < Slices; ++Slice)
	{
		ash::image::Image Img;
		std::vector<uint8_t> Bytes;
		std::string Err;
		const std::string Path = Data->Files().resolveTexture(Names[size_t(Slice)]);
		Files.Add(TerrainFromUtf8(Path));
		bool bOk = !Path.empty() && Data->Files().read(Path, Bytes, Err) && ash::image::decodeTexture(Path, Bytes.data(), Bytes.size(), Img, Err);
		ash::image::Image Level;
		Level.width = Level.height = kTerrainLandSize;
		Level.rgba.resize(size_t(kTerrainLandSize) * kTerrainLandSize * 4);
		if (!bOk || Img.width == 0 || Img.height == 0)
		{
			++Missing;
			UE_LOG(LogAshTerrain, Warning, TEXT("Land texture %s missing; using the default ground"), *TerrainFromUtf8(Names[size_t(Slice)]));
			const std::string Fallback = Data->Files().resolveTexture(Names[0]);  // two names in the data have no file
			Bytes.clear();
			bOk = !Fallback.empty() && Data->Files().read(Fallback, Bytes, Err) && ash::image::decodeTexture(Fallback, Bytes.data(), Bytes.size(), Img, Err);
		}
		if (!bOk || Img.width == 0 || Img.height == 0)
		{
			for (size_t I = 0; I < Level.rgba.size(); I += 4) { Level.rgba[I] = Level.rgba[I + 1] = Level.rgba[I + 2] = 128; Level.rgba[I + 3] = 255; }
		}
		else
		{
			// Average colour, for distant land later; nearest resample to the slice size (a no-op for shipped data).
			double Sum[3] = {0, 0, 0};
			const size_t N = size_t(Img.width) * Img.height;
			for (size_t I = 0; I < N; ++I) for (int C = 0; C < 3; ++C) Sum[C] += Img.rgba[I * 4 + C];
			LandAverage[Slice] = FLinearColor(FColor(uint8(Sum[0] / N), uint8(Sum[1] / N), uint8(Sum[2] / N)));
			for (int32 Y = 0; Y < kTerrainLandSize; ++Y)
				for (int32 X = 0; X < kTerrainLandSize; ++X)
				{
					const uint8_t* Src = &Img.rgba[(size_t(uint32(Y) * Img.height / kTerrainLandSize) * Img.width + uint32(X) * Img.width / kTerrainLandSize) * 4];
					uint8_t* D = &Level.rgba[(size_t(Y) * kTerrainLandSize + X) * 4];
					D[0] = Src[0]; D[1] = Src[1]; D[2] = Src[2]; D[3] = 255;
				}
		}
		for (int32 L = 0; L < Levels; ++L)
		{
			const int64 S = kTerrainLandSize >> L;
			uint8* Dst = MipData[L].GetData() + S * S * 4 * Slice;
			for (int64 I = 0; I < S * S; ++I)
			{
				Dst[I * 4 + 0] = Level.rgba[size_t(I) * 4 + 2];  // RGBA to BGRA
				Dst[I * 4 + 1] = Level.rgba[size_t(I) * 4 + 1];
				Dst[I * 4 + 2] = Level.rgba[size_t(I) * 4 + 0];
				Dst[I * 4 + 3] = 255;
			}
			if (L + 1 < Levels) ash::image::downsample(Level, Level);
		}
	}

	UTexture2DArray* A = NewObject<UTexture2DArray>(this, NAME_None, RF_Transient);
	FTexturePlatformData* PD = new FTexturePlatformData();
	PD->SizeX = kTerrainLandSize;
	PD->SizeY = kTerrainLandSize;
	PD->PixelFormat = PF_B8G8R8A8;
	PD->SetNumSlices(Slices);
	for (int32 L = 0; L < Levels; ++L)
	{
		const int32 S = kTerrainLandSize >> L;
		FTexture2DMipMap* Mip = new FTexture2DMipMap(S, S, Slices);
		Mip->BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Mip->BulkData.Realloc(MipData[L].Num()), MipData[L].GetData(), MipData[L].Num());
		Mip->BulkData.Unlock();
		PD->Mips.Add(Mip);
	}
	A->SetPlatformData(PD);
	A->SRGB = true;
	A->NeverStream = true;
	A->LODGroup = TEXTUREGROUP_World;
	A->UpdateResource();
	LandArray = A;
	OpenPackGround(Files);
	UE_LOG(LogAshTerrain, Display, TEXT("Land textures: %d slices (%d missing), %.0f MB, %.2f s"), Slices, Missing,
		double(MipData[0].Num()) * 4.0 / 3.0 / (1024.0 * 1024.0), FPlatformTime::Seconds() - T0);
	return LandArray;
}

UTexture2D* UAshAssetSubsystem::LandIndex(int32 CX, int32 CY)
{
	const ash::esm::WorldDatabase* Db = Records();
	constexpr int32 N = kTerrainIndexSize;
	TArray64<uint8> Pixels;
	Pixels.SetNumZeroed(N * N * 4);
	const ash::esm::MergedLand* Self = Db->findLand(CX, CY);
	// Row r holds tile row y = r - 1 (y north), column c tile x = c - 1; border tiles come from the neighbours.
	for (int32 R = 0; R < N; ++R)
		for (int32 C = 0; C < N; ++C)
		{
			int32 TX = C - 1, TY = R - 1, GX = CX, GY = CY;
			if (TX < 0) { TX += 16; --GX; } else if (TX > 15) { TX -= 16; ++GX; }
			if (TY < 0) { TY += 16; --GY; } else if (TY > 15) { TY -= 16; ++GY; }
			const ash::esm::MergedLand* L = Db->findLand(GX, GY);
			if (!L && FAshCellBuilder::Edges().beyond(GX, GY))
			{
				const ash::world::GroundLike G = FAshCellBuilder::Edges().ground(GX, GY, TX, TY);
				L = Db->findLand(G.x, G.y);
				TX = G.tx;
				TY = G.ty;
			}
			if (!L || !L->land.hasTextures)
			{
				L = Self;  // clamp to our own edge
				TX = FMath::Clamp(C - 1, 0, 15);
				TY = FMath::Clamp(R - 1, 0, 15);
			}
			int32 Slot = Self ? 0 : SeaFloorSlot;
			if (L && L->land.hasTextures) Slot = LandSlot(L->textureFile, ash::esm::landTextureAt(L->land, TX, TY));
			uint8* P = &Pixels[(R * N + C) * 4];
			P[2] = uint8(Slot);  // BGRA: red holds the slot
			if (PackLandSlot.IsValidIndex(Slot)) { P[1] = uint8(PackLandSlot[Slot].X); P[0] = uint8(PackLandSlot[Slot].Y); }  // green and blue: the art pack's
			P[3] = 255;
		}

	UTexture2D* T = NewObject<UTexture2D>(this, NAME_None, RF_Transient);
	FTexturePlatformData* PD = new FTexturePlatformData();
	PD->SizeX = N;
	PD->SizeY = N;
	PD->PixelFormat = PF_B8G8R8A8;
	PD->SetNumSlices(1);
	FTexture2DMipMap* Mip = new FTexture2DMipMap(N, N, 1);
	Mip->BulkData.Lock(LOCK_READ_WRITE);
	FMemory::Memcpy(Mip->BulkData.Realloc(Pixels.Num()), Pixels.GetData(), Pixels.Num());
	Mip->BulkData.Unlock();
	PD->Mips.Add(Mip);
	T->SetPlatformData(PD);
	T->SRGB = false;
	T->Filter = TF_Nearest;
	T->AddressX = TA_Clamp;
	T->AddressY = TA_Clamp;
	T->NeverStream = true;
	T->CompressionSettings = TC_VectorDisplacementmap;
	T->UpdateResource();
	return T;
}

FVector UAshAssetSubsystem::TerrainOrigin(int32 CX, int32 CY)
{
	return AshConvert::Position({CX * ash::esm::kCellSize, CY * ash::esm::kCellSize, 0.f}, AshConvert::DefaultUnitScale);
}

// The shape of a cell's land. Any thread: it only reads the records.
static void FillLand(const ash::esm::Land& Land, FMeshDescription& Desc)
{
	const auto Heights = ash::esm::accumulateHeights(Land);
	constexpr int32 V = ash::esm::kLandVerts;
	const float S = AshConvert::DefaultUnitScale;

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
			// Relative to the cell's south-west corner; the actor stands there (TerrainOrigin).
			const float WX = X * ash::esm::kLandVertexSpacing;
			const float WY = Y * ash::esm::kLandVertexSpacing;
			const FVertexID Vert = Desc.CreateVertex();
			Positions[Vert] = AshConvert::Position3f(WX, WY, Heights[I] * ash::esm::kLandHeightScale, S);
			Inst[I] = Desc.CreateVertexInstance(Vert);
			Normals[Inst[I]] = Land.hasNormals
				? AshConvert::Direction3f(Land.normals[I * 3], Land.normals[I * 3 + 1], Land.normals[I * 3 + 2]).GetSafeNormal()
				: FVector3f::UpVector;
			UVs.Set(Inst[I], 0, FVector2f(X / 4.f, Y / 4.f));  // tile units: 16 tiles a cell, one repeat a tile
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
	// Only a cell without stored normals needs them solved; tangents follow the texture: its columns run east, its rows north.
	if (!Land.hasNormals)
	{
		FStaticMeshOperations::ComputeTriangleTangentsAndNormals(Desc);
		FStaticMeshOperations::ComputeTangentsAndNormals(Desc, EComputeNTBsFlags::Normals);
	}
	auto Tangents = Attr.GetVertexInstanceTangents();
	auto Signs = Attr.GetVertexInstanceBinormalSigns();
	for (const FVertexInstanceID V0 : Inst)
	{
		Tangents[V0] = (FVector3f::XAxisVector - Normals[V0] * Normals[V0].X).GetSafeNormal();
		Signs[V0] = -1.f;
	}
}

void UAshAssetSubsystem::LandAhead(int32 CX, int32 CY)
{
	const FIntPoint At(CX, CY);
	const ash::esm::WorldDatabase* Db = Records();
	const ash::esm::MergedLand* L = Db ? Db->findLand(CX, CY) : nullptr;
	if (!Db || TerrainCells.Contains(At) || LandShapes.Contains(At)) return;
	const TSharedRef<FMeshDescription> Shape = MakeShared<FMeshDescription>();
	const ash::esm::Land* Land = FAshCellBuilder::Ground(CX, CY);
	LandShapes.Add(At, {Shape, Async(EAsyncExecution::ThreadPool, [Shape, Land, Db, CX, CY]() { FillLand(Land ? *Land : ash::world::seaFloor(*Db, CX, CY), *Shape); })});
}

bool UAshAssetSubsystem::LandReady(int32 CX, int32 CY)
{
	const FIntPoint At(CX, CY);
	if (TerrainCells.Contains(At)) return !LandCooking.Contains(At);
	LandAhead(CX, CY);
	const FLandShape* Shape = LandShapes.Find(At);
	if (!Shape) return true;  // there is no land
	if (!Shape->Filled.IsReady()) return false;
	return !BuildLand(CX, CY, true) || !LandCooking.Contains(At);
}

UStaticMesh* UAshAssetSubsystem::TerrainCell(int32 CX, int32 CY)
{
	const FIntPoint At(CX, CY);
	if (LandCooking.Contains(At)) { LandCooking.Remove(At); TerrainCells.Remove(At); }  // wanted before it was ready: made anew, at once
	if (const TObjectPtr<UStaticMesh>* Found = TerrainCells.Find(At)) return *Found;
	return BuildLand(CX, CY, false);
}

UStaticMesh* UAshAssetSubsystem::BuildLand(int32 CX, int32 CY, bool bLater)
{
	const FIntPoint At(CX, CY);
	TerrainCells.Add(At, nullptr);
	FLandShape Ahead;
	LandShapes.RemoveAndCopyValue(At, Ahead);
	if (Ahead.Filled.IsValid()) Ahead.Filled.Wait();
	const ash::esm::WorldDatabase* Db = Records();
	const ash::esm::MergedLand* L = Db ? Db->findLand(CX, CY) : nullptr;
	if (!Db || !MasterTerrain || !LandTextures()) return nullptr;
	const double T0 = FPlatformTime::Seconds();
	const bool bFloor = !L || !L->land.hasHeights;
	if (!Ahead.Shape) { Ahead.Shape = MakeShared<FMeshDescription>(); const ash::esm::Land* Land = FAshCellBuilder::Ground(CX, CY); FillLand(Land ? *Land : ash::world::seaFloor(*Db, CX, CY), *Ahead.Shape); }
	FloorCells += bFloor;
	FMeshDescription& Desc = *Ahead.Shape;

	UTexture2D* Index = LandIndex(CX, CY);
	TerrainIndex.Add(FIntPoint(CX, CY), Index);
	UMaterialInstanceDynamic* MI = NewTerrainMaterial(Index);

	UStaticMesh* Mesh = NewObject<UStaticMesh>(this, NAME_None, RF_Transient);
	Mesh->SetStaticMaterials({AshMaterialSlot(MI, TEXT("terrain"))});
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bBuildSimpleCollision = false;
	Params.bCommitMeshDescription = false;
	Params.bFastBuild = true;
	Params.bAllowCpuAccess = true;  // complex collision is cooked from the CPU copy
	Mesh->bAllowCPUAccess = Params.bAllowCpuAccess;  // the editor does without; the game itself does not
	Mesh->BuildFromMeshDescriptions({&Desc}, Params);
	AshMarkRuntimeMesh(Mesh);
	Mesh->CreateBodySetup();
	if (UBodySetup* Body = Mesh->GetBodySetup())
	{
		Body->CollisionTraceFlag = CTF_UseComplexAsSimple;
		Body->bMeshCollideAll = false;
		Body->InvalidatePhysicsData();
		if (!bLater) Body->CreatePhysicsMeshes();
		else
		{
			LandCooking.Add(At, Mesh);
			Body->CreatePhysicsMeshesAsync(FOnAsyncPhysicsCookFinished::CreateWeakLambda(this, [this, At, Made = TWeakObjectPtr<UStaticMesh>(Mesh)](bool)
			{
				if (const TObjectPtr<UStaticMesh>* Waiting = LandCooking.Find(At); Waiting && *Waiting == Made.Get()) LandCooking.Remove(At);
			}));
		}
	}
	TerrainCells.Add(FIntPoint(CX, CY), Mesh);
	++Stats.TerrainCells;
	Stats.Seconds += FPlatformTime::Seconds() - T0;
	return Mesh;
}

bool UAshAssetSubsystem::IsLand(const UStaticMesh* Mesh) const
{
	if (Mesh) for (const TPair<FIntPoint, TObjectPtr<UStaticMesh>>& C : TerrainCells) if (C.Value == Mesh) return true;
	return false;
}

void UAshAssetSubsystem::ForgetTerrainCell(int32 CX, int32 CY)
{
	TerrainCells.Remove(FIntPoint(CX, CY));
	TerrainIndex.Remove(FIntPoint(CX, CY));
	LandCooking.Remove(FIntPoint(CX, CY));
}

// Distant land (docs/importer.md "Distant land"): every fourth land vertex, coloured with the average of the land
// textures around it times VCLR. The importer's BuildDistantLand, at runtime.
TArray<UStaticMesh*> UAshAssetSubsystem::DistantLandMeshes()
{
	TArray<UStaticMesh*> Out;
	if (!DistantMeshes.IsEmpty()) { for (UStaticMesh* M : DistantMeshes) Out.Add(M); return Out; }
	const ash::esm::WorldDatabase* Db = Records();
	UMaterial* Master = LoadObject<UMaterial>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshDistantLand.M_AshDistantLand"));
	if (!Db || !Master || !LandTextures()) return Out;
	constexpr int32 V = ash::esm::kLandVerts, Step = 4, N = (V - 1) / Step + 1, ChunkCells = 8;
	const float S = AshConvert::DefaultUnitScale;
	TMap<FIntPoint, TArray<FIntPoint>> Chunks;
	for (const auto& [K, L] : Db->lands())
		if (L.land.hasHeights)
			Chunks.FindOrAdd(FIntPoint(FMath::FloorToInt(K.first / float(ChunkCells)), FMath::FloorToInt(K.second / float(ChunkCells)))).Add(FIntPoint(K.first, K.second));
	// The made-up country beyond cut land as well.
	const ash::world::LandEdges& Edges = FAshCellBuilder::Edges();
	TArray<FIntPoint> Past;
	for (const auto& [K, B] : Edges.beyond())
	{
		Past.Add(FIntPoint(K.first, K.second));
		Chunks.FindOrAdd(FIntPoint(FMath::FloorToInt(K.first / float(ChunkCells)), FMath::FloorToInt(K.second / float(ChunkCells)))).Add(Past.Last());
	}
	// Heights and texture tiles are sampled across cell borders, so edge vertices agree on both sides.
	TMap<FIntPoint, std::vector<float>> HeightCache;
	auto CellHeights = [&](int32 X, int32 Y) -> const std::vector<float>* {
		if (std::vector<float>* H = HeightCache.Find(FIntPoint(X, Y))) return H->empty() ? nullptr : H;
		const ash::esm::MergedLand* L = Db->findLand(X, Y);
		std::vector<float>& H = HeightCache.Add(FIntPoint(X, Y));
		if (const ash::esm::Land* Of = FAshCellBuilder::Ground(X, Y)) { const auto A = ash::esm::accumulateHeights(*Of); H.assign(A.begin(), A.end()); }
		return H.empty() ? nullptr : &H;
	};
	// Global vertex (64 per cell); a missing neighbour falls back to the clamped vertex of the home cell. Each result
	// is read before the next lookup, which may move the cache.
	auto HeightAt = [&](int32 HomeX, int32 HomeY, int32 GX, int32 GY) -> float {
		const int32 CX = FMath::FloorToInt(GX / 64.f), CY = FMath::FloorToInt(GY / 64.f);
		if (const std::vector<float>* H = CellHeights(CX, CY)) return (*H)[(GY - CY * 64) * V + (GX - CX * 64)];
		const std::vector<float>& Home = *CellHeights(HomeX, HomeY);
		return Home[FMath::Clamp(GY - HomeY * 64, 0, V - 1) * V + FMath::Clamp(GX - HomeX * 64, 0, V - 1)];
	};
	const TArray<FLinearColor>& Average = LandAverages();
	TArray<FLinearColor> PastColour;  // 256 to a cell: each is asked for four times and more
	PastColour.SetNumUninitialized(Past.Num() * 256);
	TMap<FIntPoint, int32> PastAt;
	for (int32 I = 0; I < Past.Num(); ++I) PastAt.Add(Past[I], I);
	ParallelFor(Past.Num(), [&](int32 I)
	{
		for (int32 P = 0; P < 256; ++P)
		{
			const ash::world::GroundLike G = Edges.ground(Past[I].X, Past[I].Y, P % 16, P / 16);
			const ash::esm::MergedLand* As = Db->findLand(G.x, G.y);
			const int32 Slot = As && As->land.hasTextures ? LandSlot(As->textureFile, ash::esm::landTextureAt(As->land, G.tx, G.ty)) : 0;
			PastColour[I * 256 + P] = Average.IsValidIndex(Slot) ? Average[Slot] : FLinearColor::Gray;
		}
	});
	auto TileColour = [&](int32 HomeX, int32 HomeY, int32 TX, int32 TY) -> FLinearColor {
		const ash::esm::MergedLand* L = Db->findLand(FMath::FloorToInt(TX / 16.f), FMath::FloorToInt(TY / 16.f));
		int32 CX = FMath::FloorToInt(TX / 16.f), CY = FMath::FloorToInt(TY / 16.f);
		if (const int32* I = L ? nullptr : PastAt.Find(FIntPoint(CX, CY))) return PastColour[*I * 256 + (TY - CY * 16) * 16 + TX - CX * 16];
		if (!L || !L->land.hasTextures) { CX = HomeX; CY = HomeY; L = Db->findLand(HomeX, HomeY); }
		if (!L || !L->land.hasTextures) return Average.IsValidIndex(0) ? Average[0] : FLinearColor::Gray;
		const int32 LX = FMath::Clamp(TX - CX * 16, 0, 15), LY = FMath::Clamp(TY - CY * 16, 0, 15);
		const int32 Slot = LandSlot(L->textureFile, ash::esm::landTextureAt(L->land, LX, LY));
		return Average.IsValidIndex(Slot) ? Average[Slot] : FLinearColor::Gray;
	};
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
			const ash::esm::Land& Land = *FAshCellBuilder::Ground(Cell.X, Cell.Y);
			const auto Heights = ash::esm::accumulateHeights(Land);
			TArray<FVertexInstanceID> Inst;
			Inst.SetNum(N * N);
			for (int32 GY = 0; GY < N; ++GY)
				for (int32 GX = 0; GX < N; ++GX)
				{
					const int32 X = GX * Step, Y = GY * Step, I = Y * V + X;
					const FVertexID Vert = Desc.CreateVertex();
					Positions[Vert] = AshConvert::Position3f(Cell.X * ash::esm::kCellSize + X * ash::esm::kLandVertexSpacing,
						Cell.Y * ash::esm::kCellSize + Y * ash::esm::kLandVertexSpacing, Heights[I] * ash::esm::kLandHeightScale, S);
					const FVertexInstanceID VI = Desc.CreateVertexInstance(Vert);
					const int32 VX = Cell.X * 64 + X, VY = Cell.Y * 64 + Y;
					const float D = 2.f * Step * ash::esm::kLandVertexSpacing / ash::esm::kLandHeightScale;  // in height units
					const float East = HeightAt(Cell.X, Cell.Y, VX + Step, VY), West = HeightAt(Cell.X, Cell.Y, VX - Step, VY);
					const float North = HeightAt(Cell.X, Cell.Y, VX, VY + Step), South = HeightAt(Cell.X, Cell.Y, VX, VY - Step);
					Normals[VI] = AshConvert::Direction3f((West - East) / D, (South - North) / D, 1.f).GetSafeNormal();
					// The four texture tiles that meet at this vertex (16 x 16 tiles of 4 x 4 vertex quads).
					FLinearColor Col(0, 0, 0, 0);
					for (int32 DY = -1; DY <= 0; ++DY)
						for (int32 DX = -1; DX <= 0; ++DX)
							Col += TileColour(Cell.X, Cell.Y, Cell.X * 16 + X / 4 + DX, Cell.Y * 16 + Y / 4 + DY);
					Col *= 0.25f;
					if (Land.hasColors)
						Col *= FLinearColor(Land.colors[I * 3] / 255.f, Land.colors[I * 3 + 1] / 255.f, Land.colors[I * 3 + 2] / 255.f);  // as M_AshTerrain draws them
					// The mesh keeps its colours as sRGB and the material reads them as they stand, times 0.7. So what is written here is what comes out as the
					// colour of the real ground: without this, dark ash was more than twice too light until the cell was there (the owner, 1 January 2027).
					const auto Kept = [](float C) { C = FMath::Clamp(C / 0.7f, 0.f, 1.f); return C <= 0.04045f ? C / 12.92f : FMath::Pow((C + 0.055f) / 1.055f, 2.4f); };
					Colors[VI] = FVector4f(Kept(Col.R), Kept(Col.G), Kept(Col.B), 1.f);
					Inst[GY * N + GX] = VI;
				}
			for (int32 Y = 0; Y < N - 1; ++Y)
				for (int32 X = 0; X < N - 1; ++X)
				{
					const FVertexInstanceID A = Inst[Y * N + X], B = Inst[Y * N + X + 1], C = Inst[(Y + 1) * N + X + 1], E = Inst[(Y + 1) * N + X];
					Desc.CreateTriangle(Group, TArray<FVertexInstanceID>{A, B, C});
					Desc.CreateTriangle(Group, TArray<FVertexInstanceID>{A, C, E});
				}
		}
		auto Tangents = Attr.GetVertexInstanceTangents();
		for (const FVertexInstanceID V0 : Desc.VertexInstances().GetElementIDs())
			Tangents[V0] = FVector3f::CrossProduct(Normals[V0], FVector3f::XAxisVector).GetSafeNormal();
		UStaticMesh* Mesh = NewObject<UStaticMesh>(this, NAME_None, RF_Transient);
		Mesh->SetStaticMaterials({AshMaterialSlot(Master, TEXT("distant"))});
		UStaticMesh::FBuildMeshDescriptionsParams Params;
		Params.bBuildSimpleCollision = false;
		Params.bCommitMeshDescription = false;
		Params.bFastBuild = true;
		Mesh->bAllowCPUAccess = Params.bAllowCpuAccess;  // the editor does without; the game itself does not
		Mesh->BuildFromMeshDescriptions({&Desc}, Params);
		AshMarkRuntimeMesh(Mesh);
		Out.Add(Mesh);
		DistantMeshes.Add(Mesh);
	}
	return Out;
}
