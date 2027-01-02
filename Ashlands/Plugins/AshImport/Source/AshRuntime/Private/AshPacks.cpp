// Art packs in the game (docs/packs-and-mods.md "Art packs"): their materials, textures, ground and meshes, and the
// switch between them and the originals. Textures appear small at once and in full when a background read is done.
#include "AshAssets.h"
#include "AshEnhance.h"
#include "AshLoadingScreen.h"
#include "AshOptions.h"
#include "AshScatter.h"

#include "AshData.h"
#include "AshMeshBuild.h"
#include "AshUnits.h"

#include "Async/Async.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Algo/StableSort.h"
#include "Async/ParallelFor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "UObject/UObjectIterator.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Texture2D.h"
#include "Misc/Paths.h"
#include "ash/pack/Solid.h"
#include "Engine/Texture2DArray.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformMisc.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshResources.h"
#include "TextureResource.h"
#include "UObject/UObjectIterator.h"

#include "ash/image/Bc7.h"
#include "ash/image/Image.h"
#include "ash/nif/NifScene.h"
#include "ash/pack/Glb.h"
#include "ash/pack/Pack.h"
#include "ash/vfs/FileSystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshPacks, Log, All);

void AshMarkRuntimeMesh(UStaticMesh* Mesh);

static TAutoConsoleVariable<int32> CVarPackTextureMB(TEXT("ash.PackTextureMB"), 4096,
	TEXT("Graphics memory art packs may fill with textures; past it, new ones load at half size or less"));
static TAutoConsoleVariable<int32> CVarPackGroundSize(TEXT("ash.PackGroundSize"), 4096, TEXT("Largest side of an art pack's ground textures (read when the world loads)"));

namespace
{
constexpr int32 kPackFilesAtOnce = 3;      // read beside one another while the game runs
constexpr float kPackNear = 0.03f;         // its half size over how far it is: a metre at some 17 m
constexpr int32 kFirstSide = 128;  // what is read at once; the rest follows in the background
FString PacksFromUtf8(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
std::string PacksUtf8(const FString& S) { return std::string(TCHAR_TO_UTF8(*S)); }

}  // namespace

struct FPackMip { int32 X = 0, Y = 0; TArray64<uint8> Bytes; };
struct FPackDds { EPixelFormat Format = PF_Unknown; int32 X = 0, Y = 0; TArray<FPackMip> Mips; };

namespace
{

// The mip levels of a DDS file whose longer side is at most MaxSide. Safe on any thread.
bool ReadPackDds(const FString& File, int32 MaxSide, FPackDds& Out, FString& Err)
{
	Out = {};
	TUniquePtr<IFileHandle> H(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*File));
	uint8 Head[148] = {};
	if (!H || H->Size() < int64(sizeof Head) || !H->Read(Head, sizeof Head)) { Err = TEXT("cannot be read"); return false; }
	ash::image::DdsInfo Info;
	std::string E;
	if (!ash::image::readDdsInfo(Head, sizeof Head, Info, E)) { Err = PacksFromUtf8(E); return false; }
	Out.Format = Info.format == ash::image::DdsFormat::BC7 ? PF_BC7 : Info.format == ash::image::DdsFormat::BC5 ? PF_BC5 : PF_Unknown;
	Out.X = int32(Info.width);
	Out.Y = int32(Info.height);
	if (Out.Format == PF_Unknown || !FMath::IsPowerOfTwo(Out.X) || !FMath::IsPowerOfTwo(Out.Y) || FMath::Max(Out.X, Out.Y) > 4096)
	{
		Err = TEXT("must be BC7 or BC5, with sides that are powers of two up to 4096");
		return false;
	}
	int64 At = int64(Info.dataOffset);
	int32 X = Out.X, Y = Out.Y;
	for (uint32 M = 0; M < Info.mipCount; ++M)
	{
		const int64 Size = int64((X + 3) / 4) * ((Y + 3) / 4) * 16;
		if (At + Size > H->Size()) break;
		if (FMath::Max(X, Y) <= MaxSide)
		{
			FPackMip& L = Out.Mips.AddDefaulted_GetRef();
			L.X = X;
			L.Y = Y;
			L.Bytes.SetNumUninitialized(Size);
			if (!H->Seek(At) || !H->Read(L.Bytes.GetData(), Size)) { Err = TEXT("is cut short"); return false; }
		}
		At += Size;
		if (X == 1 && Y == 1) break;
		X = FMath::Max(1, X / 2);
		Y = FMath::Max(1, Y / 2);
	}
	if (Out.Mips.IsEmpty()) { Err = TEXT("has no small enough mip level"); return false; }
	return true;
}

FTexturePlatformData* NewPlatformData(const TArray<FPackMip>& Mips, EPixelFormat Format, int32 Slices)
{
	FTexturePlatformData* PD = new FTexturePlatformData();
	PD->SizeX = Mips[0].X;
	PD->SizeY = Mips[0].Y;
	PD->PixelFormat = Format;
	PD->SetNumSlices(Slices);
	for (const FPackMip& M : Mips)
	{
		FTexture2DMipMap* Mip = new FTexture2DMipMap(M.X, M.Y, Slices);
		Mip->BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Mip->BulkData.Realloc(M.Bytes.Num()), M.Bytes.GetData(), M.Bytes.Num());
		Mip->BulkData.Unlock();
		PD->Mips.Add(Mip);
	}
	return PD;
}

template <class T> void Upload(T* Tex, bool bColour)
{
	Tex->SRGB = bColour;
	Tex->NeverStream = true;
	Tex->LODGroup = TEXTUREGROUP_World;
	Tex->UpdateResource();
	// The render resource has taken its own copy; ours would only fill main memory.
	for (FTexture2DMipMap& M : Tex->GetPlatformData()->Mips) M.BulkData.RemoveBulkData();
}

UTexture2D* NewPackTexture(const FPackDds& D, bool bColour)
{
	UTexture2D* T = NewObject<UTexture2D>(GetTransientPackage(), NAME_None, RF_Transient);
	T->SetPlatformData(NewPlatformData(D.Mips, D.Format, 1));
	Upload(T, bColour);
	return T;
}

int64 MipBytes(const TArray<FPackMip>& Mips)
{
	int64 N = 0;
	for (const FPackMip& M : Mips) N += M.Bytes.Num();
	return N;
}

// A BC7 block of one colour (mode 6: 7-bit ends with a shared last bit), for a map the pack leaves out.
TArray<uint8> PlainBlock(uint8 R, uint8 G, uint8 B)
{
	TArray<uint8> Out;
	Out.SetNumZeroed(16);
	int32 Bit = 0;
	auto Put = [&](uint32 V, int32 N) { for (int32 I = 0; I < N; ++I, ++Bit) Out[Bit / 8] |= ((V >> I) & 1) << (Bit % 8); };
	Put(64, 7);
	for (const uint8 C : {R, G, B, uint8(255)}) { Put(C >> 1, 7); Put(C >> 1, 7); }
	return Out;
}

// Copies one texture's level into a slice of the array's, repeated if it is smaller.
void FillSlice(FPackMip& To, int32 Slice, const FPackMip& From)
{
	const int32 W = FMath::Max(1, To.X / 4), w = FMath::Max(1, From.X / 4);
	uint8* Dst = To.Bytes.GetData() + int64(W) * W * 16 * Slice;
	for (int32 Y = 0; Y < W; ++Y)
		for (int32 X = 0; X < W; X += w)
			FMemory::Memcpy(Dst + (int64(Y) * W + X) * 16, From.Bytes.GetData() + int64(Y % w) * w * 16, int64(FMath::Min(w, W - X)) * 16);
}

// One map (base colour, normal or occlusion/roughness/metallic) of every ground texture, as an array.
struct FGroundLayer { EPixelFormat Format = PF_BC7; TArray<FPackMip> Mips; TArray<FString> Problems; };
FGroundLayer BuildGroundLayer(const TArray<FString>& Files, int32 Side, TArray<uint8> Plain)
{
	FGroundLayer Out;
	// An array has one format: that of the first file. Normal maps are often BC5 (two channels), whose plain block is a flat one.
	for (const FString& F : Files)
	{
		FPackDds D;
		FString Err;
		if (F.IsEmpty() || !ReadPackDds(F, 4, D, Err)) continue;
		Out.Format = D.Format;
		if (D.Format == PF_BC5) { FMemory::Memzero(Plain.GetData(), 16); Plain[0] = Plain[1] = Plain[8] = Plain[9] = 128; }
		break;
	}
	for (int32 S = Side; S >= 1; S /= 2)
	{
		FPackMip& M = Out.Mips.AddDefaulted_GetRef();
		M.X = M.Y = S;
		M.Bytes.SetNumUninitialized(int64(FMath::Max(1, S / 4)) * FMath::Max(1, S / 4) * 16 * Files.Num());
	}
	for (int32 I = 0; I < Files.Num(); ++I)
	{
		FPackDds D;
		FString Err;
		const bool bOk = !Files[I].IsEmpty() && ReadPackDds(Files[I], Side, D, Err) && D.Format == Out.Format && D.X == D.Y;
		if (!bOk && !Files[I].IsEmpty()) Out.Problems.Add(FString::Printf(TEXT("%s: %s"), *Files[I], Err.IsEmpty() ? TEXT("ground maps must be square and of one format") : *Err));
		FPackMip One;
		One.X = One.Y = 4;
		One.Bytes.Append(Plain);
		for (int32 L = 0; L < Out.Mips.Num(); ++L) FillSlice(Out.Mips[L], I, bOk ? D.Mips[FMath::Min(L, D.Mips.Num() - 1)] : One);
	}
	return Out;
}
}  // namespace

// ---------------------------------------------------------------------------------------------
// Opening

void UAshAssetSubsystem::OpenPacks()
{
	Packs = MakeShared<ash::pack::PackSet>();
	bSmooth = AshOptions::SmoothModels();
	bRealFire = AshOptions::RealFire();
	bPacksOn = !FParse::Param(FCommandLine::Get(), TEXT("AshNoPacks"));
	TArray<FString> Folders;
	FString More;
	if (FParse::Value(FCommandLine::Get(), TEXT("AshPacks="), More)) Folders.Add(More);  // for making packs: theirs come first
	Folders.Add(UAshDataSubsystem::DataDir() / TEXT("Ashlands/Packs"));
	ReadPacks(Folders);
}

void UAshAssetSubsystem::ReadPacks(const TArray<FString>& Folders)
{
	for (const FString& F : Folders)
	{
		std::vector<std::string> Log;
		Packs->open(PacksUtf8(F), Log);
		for (const std::string& L : Log) UE_LOG(LogAshPacks, Warning, TEXT("%s"), *PacksFromUtf8(L));
	}
	for (const ash::pack::Pack& P : Packs->packs())
		UE_LOG(LogAshPacks, Display, TEXT("Art pack %s %s: %d textures, %d meshes (%s)"), *PacksFromUtf8(P.id), *PacksFromUtf8(P.version), int32(P.textures.size()),
			int32(P.meshes.size()), *PacksFromUtf8(P.folder));
	if (Packs->packs().empty()) return;
	if (OpenPackMasters()) return;
	UE_LOG(LogAshPacks, Error, TEXT("Pack materials missing in /Game/Ashlands/Materials: run -run=AshMaterials. Packs are off."));
	Packs = MakeShared<ash::pack::PackSet>();
}

bool UAshAssetSubsystem::OpenPackMasters()
{
	if (MasterPackTerrain) return true;
	// A pack's pictures come small at first and are exchanged one after another while the game runs. Twice the graphics card hung in ray tracing during
	// that (D102): the engine keeps its table of what a ray may read from frame to frame. Made anew each frame it costs some 0.8 ms.
	if (IConsoleVariable* Table = IConsoleManager::Get().FindConsoleVariable(TEXT("r.RayTracing.PersistentSBT"))) Table->Set(0, ECVF_SetByGameSetting);
	auto Load = [](const TCHAR* Name) { return LoadObject<UMaterial>(nullptr, *FString::Printf(TEXT("/Game/Ashlands/Materials/%s.%s"), Name, Name)); };
	MasterPackOpaque = Load(TEXT("M_AshPackOpaque"));
	MasterPackMasked = Load(TEXT("M_AshPackMasked"));
	MasterPackFoliage = Load(TEXT("M_AshPackFoliage"));
	MasterPackTranslucent = Load(TEXT("M_AshPackTranslucent"));
	MasterPackTerrain = Load(TEXT("M_AshPackTerrain"));
	return MasterPackOpaque && MasterPackMasked && MasterPackFoliage && MasterPackTranslucent && MasterPackTerrain;
}

bool UAshAssetSubsystem::HasPacks() const { return Packs && !Packs->packs().empty(); }

const ash::pack::PackMaterial* UAshAssetSubsystem::PackFor(const FString& ResolvedTexture) const
{
	return bPacksOn && Packs && !ResolvedTexture.IsEmpty() ? Packs->texture(PacksUtf8(ResolvedTexture)) : nullptr;
}

// ---------------------------------------------------------------------------------------------
// Surfaces

UMaterialInstanceDynamic* UAshAssetSubsystem::NewPackSurface(const ash::pack::PackMaterial& M, UMaterial* Master)
{
	const bool bSeeThrough = M.type == "translucent";
	UMaterialInstanceDynamic* MI = UMaterialInstanceDynamic::Create(Master ? Master : M.type == "foliage" ? MasterPackFoliage.Get() : M.type == "masked" ? MasterPackMasked.Get()
		: bSeeThrough ? MasterPackTranslucent.Get() : MasterPackOpaque.Get(), this);
	if (M.type == "glow") MI->SetVectorParameterValue(TEXT("Emissive"), FLinearColor::White);
	PlainMaps(MI);
	PackTexture(M.baseColor, true, MI, TEXT("BaseTexture"));
	PackTexture(M.normal, false, MI, TEXT("NormalMap"));
	PackTexture(M.orm, false, MI, TEXT("OrmMap"));
	return MI;
}

void UAshAssetSubsystem::PlainMaps(UMaterialInstanceDynamic* MI)
{
	if (!PlainNormal)
	{
		FPackDds D;
		D.Format = PF_BC7;
		FPackMip& One = D.Mips.AddDefaulted_GetRef();
		One.X = One.Y = 4;
		One.Bytes.Append(PlainBlock(128, 128, 255));
		PlainNormal = NewPackTexture(D, false);
		One.Bytes.Reset();
		One.Bytes.Append(PlainBlock(255, 217, 0));
		PlainOrm = NewPackTexture(D, false);
	}
	MI->SetTextureParameterValue(TEXT("NormalMap"), PlainNormal);
	MI->SetTextureParameterValue(TEXT("OrmMap"), PlainOrm);
}

bool UAshAssetSubsystem::HasHoles(const std::string& PictureFile)
{
	FPackDds D;
	FString Err;
	if (!ReadPackDds(PacksFromUtf8(PictureFile), 4, D, Err) || D.Format != PF_BC7) return true;
	uint8 Px[64];  // the smallest level is the average of the whole picture
	ash::image::decodeBc7Block(D.Mips.Last().Bytes.GetData(), Px);
	return Px[3] < 250;
}

void UAshAssetSubsystem::PackTexture(const std::string& File, bool bColour, UMaterialInstanceDynamic* MI, FName Param)
{
	if (File.empty()) return;
	const FString Path = PacksFromUtf8(File), Key = Path + (bColour ? TEXT("|c") : TEXT("|d"));
	FAshPackTexture* T = PackTextures.Find(Key);
	if (!T)
	{
		T = &PackTextures.Add(Key);
		T->File = Path;
		T->bColour = bColour;
		FPackDds D;
		FString Err;
		if (!ReadPackDds(Path, kFirstSide, D, Err))
		{
			UE_LOG(LogAshPacks, Warning, TEXT("%s %s"), *Path, *Err);
		}
		else
		{
			T->Texture = NewPackTexture(D, bColour);
			T->Bytes = MipBytes(D.Mips);
			PackBytes += T->Bytes;
			if (FMath::Max(D.X, D.Y) > kFirstSide) { PackQueue.Add(Key); NextPackTexture(); }
		}
	}
	T->Users.Add({MI, Param});
	if (T->Texture) MI->SetTextureParameterValue(Param, T->Texture);
}

// What is near and large comes first. A picture belongs to materials, and those to what stands about; things put together from many (the far view) come last.
TMap<const UMaterialInterface*, float> UAshAssetSubsystem::NearSurfaces(const FVector& Eye) const
{
	const UWorld* W = GetGameInstance()->GetWorld();
	TMap<const UMaterialInterface*, float> Near;
	for (TObjectIterator<UMeshComponent> It; It; ++It)
	{
		if (It->GetWorld() != W || !It->IsRegistered()) continue;
		const FBoxSphereBounds& B = It->Bounds;
		const float Score = It->IsA<UInstancedStaticMeshComponent>() ? 0.01f : float(FMath::Min(B.SphereRadius, 1500.0) / FMath::Max(150.0, FVector::Dist(B.Origin, Eye) - B.SphereRadius));
		for (int32 I = 0, N = It->GetNumMaterials(); I < N; ++I)
			if (const UMaterialInterface* M = It->GetMaterial(I)) { float& Best = Near.FindOrAdd(M); Best = FMath::Max(Best, Score); }
	}
	return Near;
}

void UAshAssetSubsystem::RankPackTextures(const FVector& Eye)
{
	PackRanked = FPlatformTime::Seconds();
	if (PackQueue.Num() < 2) return;
	const TMap<const UMaterialInterface*, float> Near = NearSurfaces(Eye);
	TArray<TPair<float, FString>> Order;
	for (const FString& Key : PackQueue)
	{
		float Best = 0.f;
		if (const FAshPackTexture* T = PackTextures.Find(Key))
			for (const auto& [MI, Param] : T->Users) if (const float* Is = Near.Find(MI.Get())) Best = FMath::Max(Best, *Is);
		Order.Add({Best, Key});
	}
	Algo::StableSort(Order, [](const auto& A, const auto& B) { return A.Key > B.Key; });
	PackQueue.Reset();
	PackNearMany = 0;
	for (auto& [Score, Key] : Order) { PackNearMany += Score >= kPackNear; PackQueue.Add(MoveTemp(Key)); }
}

// What is left of the memory allowance decides the size: each step down is a quarter of the bytes.
int32 UAshAssetSubsystem::PackSideFor(const FString&) const
{
	int32 Side = 4096;
	const int64 Left = int64(CVarPackTextureMB.GetValueOnGameThread()) * 1024 * 1024 - PackBytes - PackComing;
	while (Side > 512 && int64(Side) * Side * 4 / 3 > Left) Side /= 2;
	return Side;
}

void UAshAssetSubsystem::TakePackTexture(const FString& Key, FPackDds& D)
{
	FAshPackTexture* T = PackTextures.Find(Key);
	if (!T) return;
	const double T0 = FPlatformTime::Seconds();
	T->Texture = NewPackTexture(D, T->bColour);
	PackBytes -= T->Bytes;
	T->Bytes = MipBytes(D.Mips);
	PackBytes += T->Bytes;
	for (const auto& [MI, Param] : T->Users)
		if (UMaterialInstanceDynamic* M = MI.Get()) M->SetTextureParameterValue(Param, T->Texture);
	PackHitch = FMath::Max(PackHitch, FPlatformTime::Seconds() - T0);
	if (D.Mips[0].X < D.X) ++PackReduced;
}

// A few files at a time beside one another; each is handed over by itself, so that no frame gets more than a few.
void UAshAssetSubsystem::NextPackTexture()
{
	if (PackQueue.IsEmpty()) return;
	if (PackStarted <= 0.0) PackStarted = FPlatformTime::Seconds();
	if (PackReading < kPackFilesAtOnce && FPlatformTime::Seconds() - PackRanked > 1.0)
		if (const APawn* P = UGameplayStatics::GetPlayerPawn(GetGameInstance()->GetWorld(), 0)) RankPackTextures(P->GetActorLocation());
	while (PackReading < kPackFilesAtOnce && !PackQueue.IsEmpty())
	{
		const FString Key = PackQueue[0];
		PackQueue.RemoveAt(0);
		const FAshPackTexture* Of = PackTextures.Find(Key);
		if (!Of) continue;
		const FString File = Of->File;
		const int32 MaxSide = PackSideFor(Key);
		const int64 Most = int64(MaxSide) * MaxSide * 4 / 3;
		++PackReading;
		PackComing += Most;
		Async(EAsyncExecution::ThreadPool, [Weak = TWeakObjectPtr<UAshAssetSubsystem>(this), Key, File, MaxSide, Most]
		{
			TSharedPtr<FPackDds> D = MakeShared<FPackDds>();
			FString Err;
			const bool bOk = ReadPackDds(File, MaxSide, *D, Err);
			AsyncTask(ENamedThreads::GameThread, [Weak, Key, File, D, Err, bOk, Most]
			{
				UAshAssetSubsystem* A = Weak.Get();
				if (!A) return;
				--A->PackReading;
				A->PackComing -= Most;
				if (bOk) A->TakePackTexture(Key, *D); else UE_LOG(LogAshPacks, Warning, TEXT("%s %s"), *File, *Err);
				if (A->PackQueue.IsEmpty() && !A->PackReading)
				{
					UE_LOG(LogAshPacks, Display, TEXT("Pack textures: %d files, %.0f MB, all in after %.1f s (longest hand-over %.0f ms, %d reduced)"), A->PackTextures.Num(),
						double(A->PackBytes) / (1024.0 * 1024.0), FPlatformTime::Seconds() - A->PackStarted, A->PackHitch * 1000.0, A->PackReduced);
					A->PackStarted = 0.0;
				}
				A->NextPackTexture();
			});
		});
	}
}

// Behind the loading screen nothing else has to run: eight files at once. What is far off comes later as before.
void UAshAssetSubsystem::FinishPackTextures(const FVector* Eye, double Seconds)
{
	if (PackQueue.IsEmpty() || !FApp::CanEverRender()) return;
	const double T0 = FPlatformTime::Seconds();
	RankPackTextures(Eye ? *Eye : FVector::ZeroVector);
	int32 Left = Eye ? PackNearMany : PackQueue.Num();
	const int32 Many = Left;
	int64 Bytes = 0;
	struct FRead { FString Key, File, Err; int32 Side = 0; FPackDds D; bool bOk = false; };
	while (Left > 0 && !PackQueue.IsEmpty() && FPlatformTime::Seconds() - T0 < Seconds)
	{
		TArray<FRead> Batch;
		const int64 Before = PackComing;
		while (Batch.Num() < 8 && Left > 0 && !PackQueue.IsEmpty())
		{
			--Left;
			FRead R;
			R.Key = PackQueue[0];
			PackQueue.RemoveAt(0);
			const FAshPackTexture* Of = PackTextures.Find(R.Key);
			if (!Of) continue;
			R.File = Of->File;
			R.Side = PackSideFor(R.Key);
			PackComing += int64(R.Side) * R.Side * 4 / 3;
			Batch.Add(MoveTemp(R));
		}
		ParallelFor(Batch.Num(), [&Batch](int32 I) { FRead& R = Batch[I]; R.bOk = ReadPackDds(R.File, R.Side, R.D, R.Err); });
		PackComing = Before;
		for (FRead& R : Batch)
			if (R.bOk) { Bytes += MipBytes(R.D.Mips); TakePackTexture(R.Key, R.D); } else UE_LOG(LogAshPacks, Warning, TEXT("%s %s"), *R.File, *R.Err);
		SAshLoadingScreen::Part(1.f - float(Left) / FMath::Max(1, Many));
	}
	UE_LOG(LogAshPacks, Display, TEXT("Pack textures before the first look: %d of %d near by, %.0f MB, in %.1f s; %d to follow"), Many - Left, Many, double(Bytes) / (1024.0 * 1024.0), FPlatformTime::Seconds() - T0, PackQueue.Num());
	PackHitch = 0.0;
	NextPackTexture();
}

// ---------------------------------------------------------------------------------------------
// Ground

// Names are the land textures by slot, as files. Fills PackLandSlot, LandAveragePack and the arrays.
void UAshAssetSubsystem::OpenPackGround(const TArray<FString>& Names)
{
	PackLandSlot.Init(FIntPoint(0, 0), Names.Num());
	LandAveragePack = LandAverage;
	LandFiles = Names;
	PackGround.Reset();
	PackBytes -= GroundBytes;
	GroundBytes = 0;
	const int32 Round = ++GroundRound;
	UAshEnhance* Ours = GetGameInstance()->GetSubsystem<UAshEnhance>();
	if ((!HasPacks() && !(Ours && Ours->IsOn())) || !OpenPackMasters()) return;
	TArray<FString> Files[3];
	TArray<const ash::pack::PackMaterial*> Used;
	TArray<int32> Sides;
	const int32 Most = FMath::RoundUpToPowerOfTwo(FMath::Clamp(CVarPackGroundSize.GetValueOnGameThread(), 256, 4096));
	for (int32 Slot = 0; Slot < Names.Num(); ++Slot)
	{
		const ash::pack::PackMaterial* M = PackFor(Names[Slot]);
		if (!M && Ours && !Names[Slot].IsEmpty()) M = Ours->Ground(Names[Slot]);
		if (!M) continue;
		int32 At = Used.Find(M);
		if (At == INDEX_NONE)
		{
			FPackDds D;
			FString Err;
			if (!ReadPackDds(PacksFromUtf8(M->baseColor), 4, D, Err) || D.X != D.Y || D.Format != PF_BC7 || Used.Num() >= 250)
			{
				UE_LOG(LogAshPacks, Warning, TEXT("Ground %s stays original: %s"), *Names[Slot], Err.IsEmpty() ? TEXT("ground must be square and BC7") : *Err);
				continue;
			}
			At = Used.Add(M);
			Sides.Add(FMath::Min(D.X, Most));
			Files[0].Add(PacksFromUtf8(M->baseColor));
			Files[1].Add(PacksFromUtf8(M->normal));
			Files[2].Add(PacksFromUtf8(M->orm));
			uint8 Px[64];
			ash::image::decodeBc7Block(D.Mips.Last().Bytes.GetData(), Px);
			LandAveragePack[Slot] = FLinearColor(FColor(Px[0], Px[1], Px[2]));
		}
		else
			for (int32 S = 0; S < Slot; ++S) if (PackLandSlot[S].X == At + 1) LandAveragePack[Slot] = LandAveragePack[S];
		PackLandSlot[Slot] = FIntPoint(At + 1, 0);
	}
	if (Used.IsEmpty()) return;
	int32 Side = 0;
	for (const int32 S : Sides) Side = FMath::Max(Side, S);
	const int64 Allowed = int64(CVarPackTextureMB.GetValueOnGameThread()) * 1024 * 1024 / 2;  // the ground may have half
	while (Side > 512 && int64(Side) * Side * 4 / 3 * 3 * Used.Num() > Allowed) Side /= 2;
	for (FIntPoint& P : PackLandSlot)
		if (P.X > 0) P.Y = FMath::Max(0, int32(FMath::FloorLog2(Side)) - int32(FMath::FloorLog2(Sides[P.X - 1])));

	const TArray<uint8> Plain[3] = {PlainBlock(128, 128, 128), PlainBlock(128, 128, 255), PlainBlock(255, 230, 0)};
	auto Make = [this](FGroundLayer& L, int32 Layer, int32 Slices)
	{
		UTexture2DArray* A = NewObject<UTexture2DArray>(this, NAME_None, RF_Transient);
		A->SetPlatformData(NewPlatformData(L.Mips, L.Format, Slices));
		Upload(A, Layer == 0);
		PackGround[Layer] = A;
	};
	PackGround.SetNum(3);
	const int32 Slices = Used.Num();
	for (int32 I = 0; I < 3; ++I)
	{
		FGroundLayer L = BuildGroundLayer(Files[I], FMath::Min(Side, kFirstSide), Plain[I]);
		for (const FString& P : L.Problems) UE_LOG(LogAshPacks, Warning, TEXT("Ground: %s"), *P);
		Make(L, I, Slices);
	}
	if (Side <= kFirstSide) return;
	const double T0 = FPlatformTime::Seconds();
	for (int32 I = 0; I < 3; ++I)
		Async(EAsyncExecution::ThreadPool, [Weak = TWeakObjectPtr<UAshAssetSubsystem>(this), Round, I, Side, Slices, List = Files[I], Block = Plain[I], Make, T0]
		{
			TSharedPtr<FGroundLayer> L = MakeShared<FGroundLayer>(BuildGroundLayer(List, Side, Block));
			AsyncTask(ENamedThreads::GameThread, [Weak, Round, I, Side, Slices, L, Make, T0]
			{
				UAshAssetSubsystem* A = Weak.Get();
				if (!A || A->GroundRound != Round) return;
				const double T1 = FPlatformTime::Seconds();
				const int64 Bytes = MipBytes(L->Mips);
				Make(*L, I, Slices);
				A->PackBytes += Bytes;
				A->GroundBytes += Bytes;
				A->ApplyTerrainMaterials();
				UE_LOG(LogAshPacks, Display, TEXT("Pack ground, map %d: %d textures of %d x %d, %.0f MB, in after %.1f s (hand-over %.0f ms)"), I + 1, Slices, Side, Side,
					double(Bytes) / (1024.0 * 1024.0), FPlatformTime::Seconds() - T0, (FPlatformTime::Seconds() - T1) * 1000.0);
			});
		});
}

UMaterialInstanceDynamic* UAshAssetSubsystem::NewTerrainMaterial(UTexture2D* Index)
{
	const bool bPack = PackGround.Num() == 3;
	UMaterialInstanceDynamic* MI = UMaterialInstanceDynamic::Create(bPack ? MasterPackTerrain.Get() : MasterTerrain.Get(), this);
	MI->SetTextureParameterValue(TEXT("LandTextures"), LandArray);
	MI->SetTextureParameterValue(TEXT("LandIndex"), Index);
	if (bPack)
	{
		MI->SetTextureParameterValue(TEXT("PackBase"), PackGround[0]);
		MI->SetTextureParameterValue(TEXT("PackNormal"), PackGround[1]);
		MI->SetTextureParameterValue(TEXT("PackOrm"), PackGround[2]);
	}
	return MI;
}

void UAshAssetSubsystem::RefreshGround()
{
	if (!LandArray) return;
	OpenPackGround(TArray<FString>(LandFiles));
	TArray<FIntPoint> Cells;
	TerrainIndex.GetKeys(Cells);
	for (const FIntPoint& C : Cells) { UTexture2D* Index = LandIndex(C.X, C.Y); TerrainIndex.Add(C, Index); }
	ApplyTerrainMaterials();
}

void UAshAssetSubsystem::ApplyTerrainMaterials()
{
	TSet<UStaticMesh*> Changed;
	for (const auto& [Cell, Mesh] : TerrainCells)
	{
		const TObjectPtr<UTexture2D>* Index = TerrainIndex.Find(Cell);
		if (!Mesh || !Index) continue;
		TArray<FStaticMaterial> Slots = Mesh->GetStaticMaterials();
		Slots[0].MaterialInterface = NewTerrainMaterial(*Index);
		Mesh->SetStaticMaterials(Slots);
		Changed.Add(Mesh);
	}
	for (TObjectIterator<UStaticMeshComponent> It; It; ++It)
		if (Changed.Contains(It->GetStaticMesh())) It->MarkRenderStateDirty();
}

// ---------------------------------------------------------------------------------------------
// Meshes

// Original: what is seen of the original model. Its flames stay when a pack replaces it, in every version for distance.
UStaticMesh* UAshAssetSubsystem::BuildPackMesh(const FString& ModelKey, const std::vector<const ash::nif::MeshPart*>& Original)
{
	const ash::pack::Pack* From = nullptr;
	const ash::pack::PackMesh* Entry = bPacksOn && Packs ? Packs->mesh(PacksUtf8(ModelKey), From) : nullptr;
	if (!Entry) return nullptr;
	const double T0 = FPlatformTime::Seconds();
	FAshMeshSlots Slots;
	TArray<TUniquePtr<FMeshDescription>> Descs;
	TArray<const FMeshDescription*> List;
	int32 Triangles = 0;
	FFires Fires;
	FBox Solid(ForceInit);  // of the pack's own shape, without the fire
	for (const std::string& File : Entry->lods)
	{
		TArray64<uint8> Bytes;
		ash::pack::GlbMesh G;
		std::string Err;
		if (!FFileHelper::LoadFileToArray(Bytes, *PacksFromUtf8(File)) || !ash::pack::readGlb(Bytes.GetData(), size_t(Bytes.Num()), G, Err))
		{
			UE_LOG(LogAshPacks, Warning, TEXT("%s: %s; the original is used"), *PacksFromUtf8(File), Err.empty() ? TEXT("cannot be read") : *PacksFromUtf8(Err));
			return nullptr;
		}
		TUniquePtr<FMeshDescription>& D = Descs.Add_GetRef(MakeUnique<FMeshDescription>());
		FStaticMeshAttributes Attr(*D);
		Attr.Register();
		Attr.GetVertexInstanceUVs().SetNumChannels(Particles ? 3 : 1);
		for (const ash::pack::GlbPart& P : G.parts)
		{
			const auto M = From->materials.find(P.material);
			if (M == From->materials.end())
			{
				UE_LOG(LogAshPacks, Warning, TEXT("%s: the pack has no material '%s'; the original is used"), *PacksFromUtf8(File), *PacksFromUtf8(P.material));
				return nullptr;
			}
			const FString Key = TEXT("pack|") + PacksFromUtf8(From->id) + TEXT("|") + PacksFromUtf8(P.material);
			TObjectPtr<UMaterialInterface>* Mat = Materials.Find(Key);
			if (!Mat) Mat = &Materials.Add(Key, NewPackSurface(M->second));
			AshAppendShape<ash::pack::GlbPart, std::vector<std::array<float, 4>>>(*D, P, &P.uvs, nullptr, P.tangents.empty() ? nullptr : &P.tangents, Slots.Slot(*Mat), true);
		}
		if (D->Triangles().Num() == 0)
		{
			UE_LOG(LogAshPacks, Warning, TEXT("%s has no triangles; the original is used"), *PacksFromUtf8(File));
			return nullptr;
		}
		if (List.IsEmpty()) Triangles = D->Triangles().Num();
		if (Particles)
		{
			if (List.IsEmpty()) Solid = D->ComputeBoundingBox();
			AppendFires(*D, Slots, Original, Fires);
		}
		List.Add(D.Get());
	}
	UStaticMesh* Mesh = NewObject<UStaticMesh>(this, NAME_None, RF_Transient);
	Mesh->SetStaticMaterials(Slots.Materials);
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bBuildSimpleCollision = false;
	Params.bCommitMeshDescription = false;
	Params.bFastBuild = true;
	Params.bAllowCpuAccess = false;  // never walked into: a simple shape is
	// Large pictures repeated along a wall: half precision steps by some 32 pixels of a 4096 picture at ten repeats.
	UStaticMesh::FBuildMeshDescriptionsLODParams Fine;
	Fine.bUseFullPrecisionUVs = true;
	Params.PerLODOverrides.Init(Fine, List.Num());
	Mesh->BuildFromMeshDescriptions(List, Params);
	// Each level takes over when the object fills less of the screen's height than this (I).
	const float Sizes[] = {1.f, 0.25f, 0.1f, 0.05f, 0.03f, 0.02f, 0.01f, 0.005f};
	for (int32 I = 0; I < List.Num(); ++I) Mesh->GetRenderData()->ScreenSize[I] = Sizes[I];
	if (!Fires.Slots.IsEmpty())
	{
		MarkFires(Mesh, Fires);
		// The fire makes the object larger than the pack's shape is, and its versions would change too late.
		const double Own = Solid.GetExtent().Size(), All = Mesh->GetBounds().SphereRadius;
		if (Own > 0.) for (int32 I = 1; I < List.Num(); ++I) Mesh->GetRenderData()->ScreenSize[I] = float(FMath::Min(1., Sizes[I] * FMath::Max(1., All / Own)));
	}
	AshMarkRuntimeMesh(Mesh);
	Mesh->CreateBodySetup();
	UE_LOG(LogAshPacks, Display, TEXT("Pack mesh for %s: %d triangles, %d levels, %.0f ms"), *ModelKey, Triangles, List.Num(), (FPlatformTime::Seconds() - T0) * 1000.0);
	return Mesh;
}

const std::vector<std::vector<ash::nif::MeshPart>>& UAshAssetSubsystem::PackBodyPart(const std::string& Model)
{
	static const std::vector<std::vector<ash::nif::MeshPart>> None;
	const std::string Original = ash::vfs::FileSystem::normalize("meshes/" + Model);
	const ash::pack::Pack* From = nullptr;
	const ash::pack::PackMesh* Entry = bPacksOn && Packs ? Packs->mesh(Original, From) : nullptr;
	if (!Entry) return None;
	const FString ModelKey = PacksFromUtf8(Original);
	if (const auto* Found = PackBodyParts.Find(ModelKey)) return **Found;
	auto& Out = *PackBodyParts.Add(ModelKey, std::make_shared<std::vector<std::vector<ash::nif::MeshPart>>>());
	size_t Triangles = 0;
	bool bMoves = false;
	for (const std::string& File : Entry->lods)
	{
		TArray64<uint8> Bytes;
		ash::pack::GlbMesh G;
		std::string Err;
		if (!FFileHelper::LoadFileToArray(Bytes, *PacksFromUtf8(File)))
			Err = "cannot be read";
		else if (ash::pack::readGlb(Bytes.GetData(), size_t(Bytes.Num()), G, Err))
		{
			for (const ash::pack::GlbPart& P : G.parts)
			{
				if (P.positions.size() > 65535) Err = "more than 65,535 corners in one part";
				else if (!From->materials.count(P.material)) Err = "the pack has no material '" + P.material + "'";
			}
		}
		if (Err.empty() && G.parts.empty()) Err = "has no triangles";
		if (!Err.empty())
		{
			UE_LOG(LogAshPacks, Warning, TEXT("%s: %s; the original is used"), *PacksFromUtf8(File), *PacksFromUtf8(Err));
			Out.clear();
			return Out;
		}
		std::vector<ash::nif::MeshPart>& Level = Out.emplace_back();
		for (ash::pack::GlbPart& P : G.parts)
		{
			ash::nif::MeshPart& M = Level.emplace_back();
			const FString Key = TEXT("pack|") + PacksFromUtf8(From->id) + TEXT("|") + PacksFromUtf8(P.material);
			if (!Materials.Contains(Key))
			{
				UMaterialInterface* Made = NewPackSurface(From->materials.find(P.material)->second);
				Materials.Add(Key, Made);
			}
			M.packMaterial = PacksUtf8(Key);
			M.name = P.material;
			M.positions = std::move(P.positions);
			M.normals = std::move(P.normals);
			M.tangents = std::move(P.tangents);
			if (P.uvs.size() == M.positions.size()) M.uvSets.push_back(std::move(P.uvs));
			for (const auto& T : P.triangles) M.triangles.push_back({uint16_t(T[0]), uint16_t(T[1]), uint16_t(T[2])});
			M.talk = {std::move(P.talk.moves), std::move(P.talk.normals)};
			M.blink = {std::move(P.blink.moves), std::move(P.blink.normals)};
			ash::pack::giveSkin(P, M);  // bends: hung on the original's bones when a person is put together (BuildPerson)
			bMoves = bMoves || !M.talk.moves.empty() || !M.blink.moves.empty();
			if (Out.size() == 1) Triangles += M.triangles.size();
		}
	}
	UE_LOG(LogAshPacks, Display, TEXT("Pack body part for %s: %d triangles, %d levels, %s"), *ModelKey, int32(Triangles), int32(Out.size()), bMoves ? TEXT("with a face that moves") : TEXT("no moving face"));
	return Out;
}

TSharedPtr<ash::pack::Solid> UAshAssetSubsystem::PackSolid(const FString& ModelKey) const
{
	const ash::pack::Pack* From = nullptr;
	const ash::pack::PackMesh* Entry = Packs ? Packs->mesh(PacksUtf8(ModelKey), From) : nullptr;
	if (!Entry || !Entry->ownCollision) return nullptr;
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	if (Data && Data->Files().replacedByMod(PacksUtf8(ModelKey)))
	{
		UE_LOG(LogAshPacks, Display, TEXT("%s: a mod replaces this model, so its solid shape is used"), *ModelKey);
		return nullptr;
	}
	TSharedPtr<ash::pack::Solid> S = MakeShared<ash::pack::Solid>();
	std::string Err;
	if (!ash::pack::readSolid(Entry->shape, *S, Err) || S->points.size() > 65535)
	{
		UE_LOG(LogAshPacks, Warning, TEXT("%s: %s; the original's solid shape is used"), *ModelKey, *PacksFromUtf8(Err));
		return nullptr;
	}
	UE_LOG(LogAshPacks, Display, TEXT("%s: solid shape of %d triangles from %s"), *ModelKey, int32(S->triangles.size()), *PacksFromUtf8(From->id));
	return S;
}

// ---------------------------------------------------------------------------------------------
// The switch

void UAshAssetSubsystem::SetPacks(bool bOn)
{
	if (bOn == bPacksOn || !GetGameInstance()->GetWorld()) return;
	SwapMeshes([this, bOn] { bPacksOn = bOn; }, bOn ? TEXT("Art packs on") : TEXT("Art packs off"));
	RefreshGround();
	DressAgain();
}

void UAshAssetSubsystem::SetSmooth(bool bOn)
{
	if (bOn == bSmooth || !GetGameInstance()->GetWorld()) return;
	const int32 Before = Stats.Smoothed;
	SwapMeshes([this, bOn] { bSmooth = bOn; }, bOn ? TEXT("Smooth models on") : TEXT("Smooth models off"));
	UE_LOG(LogAshPacks, Display, TEXT("%d models rounded"), Stats.Smoothed - Before);
}

void UAshAssetSubsystem::AddPacks(const FString& Folder)
{
	const TSharedPtr<ash::pack::PackSet> Before = Packs;
	const ash::pack::Pack* From = nullptr;
	TArray<UStaticMesh*> Old;
	SwapMeshes([&] {
		Packs = MakeShared<ash::pack::PackSet>();
		ReadPacks({Folder});
		if (Before) for (const ash::pack::Pack& P : Before->packs()) Packs->add(P);
		bPacksOn = true;
		// What was made before may look different now.
		for (auto It = Meshes.CreateIterator(); It; ++It)
			if (It.Key().EndsWith(TEXT("|pack"))) { Old.Add(It.Value().Mesh); It.RemoveCurrent(); }
			else It.Value().bPackable = It.Value().bPackable || Packs->mesh(PacksUtf8(It.Key().Left(It.Key().Contains(TEXT("|")) ? It.Key().Find(TEXT("|")) : It.Key().Len())), From) != nullptr;
	}, TEXT("Packs added"));
	for (UStaticMesh* M : Old) { MeshSource.Remove(M); Solids.Remove(M); }
	PackBodyParts.Reset();
	DressAgain();
}

void UAshAssetSubsystem::ForgetLarger()
{
	for (auto It = Meshes.CreateIterator(); It; ++It) if (It.Key().Contains(TEXT("|larger"))) It.RemoveCurrent();
	// (Those with moving parts stay: what stands about holds on to them. They show the larger pictures from the next start.)
}

void UAshAssetSubsystem::SetRealFire(bool bOn)
{
	if (bOn == bRealFire || !GetGameInstance()->GetWorld()) return;
	SwapMeshes([this, bOn] { bRealFire = bOn; }, bOn ? TEXT("Fire with depth") : TEXT("The original's fire"));
}

void UAshAssetSubsystem::SwapMeshes(TFunctionRef<void()> Change, const TCHAR* What)
{
	UWorld* World = GetGameInstance()->GetWorld();
	const double T0 = FPlatformTime::Seconds();
	const TArray<UStaticMesh*> OldLand = DistantMeshes.IsEmpty() ? TArray<UStaticMesh*>() : DistantLandMeshes();
	Change();
	int32 Swapped = 0;
	TArray<UStaticMeshComponent*> Components;
	for (TObjectIterator<UStaticMeshComponent> It; It; ++It)
		if (It->GetWorld() == World && It->GetStaticMesh() && !It->IsTemplate()) Components.Add(*It);
	TMap<UStaticMesh*, UStaticMesh*> Swap;
	if (!OldLand.IsEmpty())
	{
		DistantMeshes.Reset();
		const TArray<UStaticMesh*> NewLand = DistantLandMeshes();
		for (int32 I = 0; I < FMath::Min(OldLand.Num(), NewLand.Num()); ++I) Swap.Add(OldLand[I], NewLand[I]);
	}
	for (UStaticMeshComponent* C : Components)
	{
		UStaticMesh* Old = C->GetStaticMesh();
		UStaticMesh** New = Swap.Find(Old);
		if (!New)
		{
			UStaticMesh* Other = Old;
			if (const TPair<std::string, bool>* From = MeshSource.Find(Old))
			{
				const TPair<std::string, bool> Copy = *From;  // building may move the map
				if (UStaticMesh* M = StaticMesh(Copy.Key, Copy.Value).Mesh) Other = M;
			}
			New = &Swap.Add(Old, Other);
		}
		if (*New == Old) continue;
		// The engine does not let a static component change its mesh during play.
		const EComponentMobility::Type Mobility = C->Mobility;
		C->SetMobility(EComponentMobility::Movable);
		C->SetStaticMesh(*New);
		C->SetMobility(Mobility);
		if (UHierarchicalInstancedStaticMeshComponent* H = Cast<UHierarchicalInstancedStaticMeshComponent>(C)) H->BuildTreeIfOutdated(true, true);
		++Swapped;
	}
	UE_LOG(LogAshPacks, Display, TEXT("%s: %d objects changed in %.2f s"), What, Swapped, FPlatformTime::Seconds() - T0);
}

// Ash.Smooth [on|off]: the originals' models rounded, or as they are.
static FAutoConsoleCommandWithWorldAndArgs GAshSmoothCmd(TEXT("Ash.Smooth"), TEXT("Ash.Smooth [on|off]: round the originals' models, or show them as they are"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W) {
		if (UAshAssetSubsystem* A = UAshAssetSubsystem::Get(W)) A->SetSmooth(Args.IsEmpty() ? !A->Smooth() : Args[0] == TEXT("on"));
	}));

static FAutoConsoleCommandWithWorldAndArgs GAshFireCmd(TEXT("Ash.Fire"), TEXT("Ash.Fire [on|off]: fire with depth (also with no word), or the original flat pictures of it"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W) {
		if (UAshAssetSubsystem* A = UAshAssetSubsystem::Get(W)) A->SetRealFire(Args.IsEmpty() || Args[0] == TEXT("on"));
	}));

// Ash.Packs [on|off]: show or switch the art packs, to compare them with the originals.
static FAutoConsoleCommandWithWorldAndArgs GAshPacksCmd(TEXT("Ash.Packs"), TEXT("Ash.Packs [on|off|add <folder>]: switch art packs on or off (no word: the other way), or add one for this session"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W) {
		UAshAssetSubsystem* A = UAshAssetSubsystem::Get(W);
		if (!A) return;
		if (Args.Num() > 1 && Args[0] == TEXT("add")) { A->AddPacks(FPaths::IsRelative(Args[1]) ? FPaths::ProjectDir() / TEXT("..") / Args[1] : Args[1]); return; }
		const bool bGrows = W->GetGameInstance()->GetSubsystem<UAshScatterSubsystem>()->IsInstalled();
		if (!A->HasPacks() && !bGrows) { UE_LOG(LogAshPacks, Display, TEXT("No art packs are installed")); return; }
		A->SetPacks(Args.IsEmpty() ? !A->PacksOn() : Args[0] == TEXT("on"));
	}));
