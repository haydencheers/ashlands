#include "AshScatter.h"

#include "AshAssets.h"
#include "AshCells.h"
#include "AshData.h"
#include "AshFade.h"
#include "AshMeshBuild.h"
#include "AshOptions.h"
#include "AshScripts.h"
#include "AshUnits.h"
#include "AshWorld.h"

#include "Async/Async.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "StaticMeshResources.h"

#include "ash/esm/Ground.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/nif/NifFile.h"
#include "ash/pack/Glb.h"
#include "ash/vfs/FileSystem.h"

#include <map>

DEFINE_LOG_CATEGORY_STATIC(LogAshScatter, Log, All);

void AshMarkRuntimeMesh(UStaticMesh* Mesh);

namespace
{
constexpr float kScatterUnit = AshConvert::DefaultUnitScale;
constexpr int32 kScatterSquares = 4;    // a cell is put in as 4 x 4 squares of 27 m
constexpr float kScatterMargin = 1500;  // cm beyond the last that is seen: put in before, and out again twice as far
constexpr int32 kScatterFloats = 4;

// Low, medium, high: the share of the places that is used, and of the distance.
constexpr float kScatterShare[4] = {0.f, 0.35f, 0.7f, 1.f};
constexpr float kScatterReach[4] = {0.f, 0.7f, 0.9f, 1.f};

FString ScatterF(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
std::string ScatterS(const FString& S) { return std::string(TCHAR_TO_UTF8(*S)); }

// The distance along the ground from a point to a square.
double ScatterAway(const FVector& P, const FVector& Middle, double Half)
{
	return FVector2D(FMath::Max(0.0, FMath::Abs(P.X - Middle.X) - Half), FMath::Max(0.0, FMath::Abs(P.Y - Middle.Y) - Half)).Size();
}
FVector ScatterCellMiddle(FIntPoint C)
{
	return FVector((C.X + 0.5) * ash::esm::kCellSize, -(C.Y + 0.5) * ash::esm::kCellSize, 0.0) * kScatterUnit;
}
constexpr double kScatterCell = ash::esm::kCellSize * kScatterUnit;
}  // namespace

struct UAshScatterSubsystem::FShapes
{
	FCriticalSection Turn;
	std::map<std::string, std::shared_ptr<const ash::esm::GroundMesh>> Known;

	std::shared_ptr<const ash::esm::GroundMesh> Of(const ash::vfs::FileSystem& Files, const std::string& Model)
	{
		const FScopeLock Lock(&Turn);
		const auto [At, bNew] = Known.emplace(ash::vfs::FileSystem::normalize("meshes/" + Model), nullptr);
		if (bNew)
		{
			std::vector<uint8_t> Bytes;
			std::string Err;
			ash::nif::NifFile Nif;
			ash::nif::NifError NifErr;
			if (Files.read(At->first, Bytes, Err) && Nif.parse(Bytes.data(), Bytes.size(), NifErr)) At->second = ash::scatter::shapeOf(Nif);
		}
		return At->second;
	}
};

UAshScatterSubsystem* UAshScatterSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	return W && W->GetGameInstance() ? W->GetGameInstance()->GetSubsystem<UAshScatterSubsystem>() : nullptr;
}

void UAshScatterSubsystem::Finish()
{
	Clear();
	for (auto& F : Dropped) F.Wait();
	Dropped.Reset();
}

void UAshScatterSubsystem::Deinitialize()
{
	Finish();
	Super::Deinitialize();
}

// ---- The packs ----

bool UAshScatterSubsystem::IsInstalled()
{
	const UAshAssetSubsystem* Assets = GetGameInstance()->GetSubsystem<UAshAssetSubsystem>();
	if (!Assets) return false;
	if (!bOpened || OpenedFor != Assets->PackRound()) Open(*Assets);
	for (const ash::scatter::List& L : *Lists) if (!L.entries.empty()) return true;
	return false;
}

// Art packs first, in their order, then the small packs of plugins: the highest that names a ground picture decides.
void UAshScatterSubsystem::Open(const UAshAssetSubsystem& Assets)
{
	Clear();
	bOpened = true;
	OpenedFor = Assets.PackRound();
	From.clear();
	auto Read = std::make_shared<std::vector<ash::scatter::List>>();
	const auto Add = [&](const ash::pack::Pack& P)
	{
		TArray<uint8> Bytes;
		ash::scatter::List L;
		std::string Err;
		if (!FFileHelper::LoadFileToArray(Bytes, *(ScatterF(P.folder) / TEXT("pack.json")), FILEREAD_Silent) ||
			!ash::scatter::readScatter({reinterpret_cast<const char*>(Bytes.GetData()), size_t(Bytes.Num())}, P.folder, L, Err)) return;
		for (const std::string& N : L.notes) UE_LOG(LogAshScatter, Warning, TEXT("%s: %s"), *ScatterF(P.id), *ScatterF(N));
		if (L.entries.empty()) return;
		UE_LOG(LogAshScatter, Display, TEXT("%s %s scatters %d kinds (%s)"), *ScatterF(P.id), *ScatterF(P.version), int32(L.entries.size()), *ScatterF(P.folder));
		From.push_back(P);
		Read->push_back(std::move(L));
	};
	if (const ash::pack::PackSet* Packs = Assets.PackList())
		for (const ash::pack::Pack& P : Packs->packs()) Add(P);
	ash::pack::PackSet Plugins;
	TArray<FString> Folders;
	FString More;
	if (FParse::Value(FCommandLine::Get(), TEXT("AshPlugins="), More)) Folders.Add(More);
	Folders.Add(UAshDataSubsystem::DataDir() / TEXT("Ashlands/Plugins"));
	Folders.Add(FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Ashlands/Plugins")));  // the one that comes with the game
	for (const FString& F : Folders)
	{
		std::vector<std::string> Log;
		Plugins.open(ScatterS(F), Log);
		for (const std::string& L : Log) UE_LOG(LogAshScatter, Warning, TEXT("%s"), *ScatterF(L));
	}
	for (const ash::pack::Pack& P : Plugins.packs()) Add(P);
	Lists = Read;
}

// ---- One model ----

UStaticMesh* UAshScatterSubsystem::MeshFor(const FPatch& P, UAshAssetSubsystem& Assets)
{
	const FString Key = FString::Printf(TEXT("%d|%d|%d"), P.List, P.Entry, P.Model);
	if (const TObjectPtr<UStaticMesh>* Found = Meshes.Find(Key)) return *Found;
	TObjectPtr<UStaticMesh>& Out = Meshes.Add(Key);
	const ash::scatter::Entry& E = (*Lists)[size_t(P.List)].entries[size_t(P.Entry)];
	const ash::pack::Pack& Pack = From[size_t(P.List)];
	const auto Fail = [&](const std::string& File, const FString& Why) -> UStaticMesh*
	{
		UE_LOG(LogAshScatter, Warning, TEXT("%s: %s; it does not grow"), *ScatterF(File), *Why);
		return nullptr;
	};
	if (!Master) Master = LoadObject<UMaterial>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshGrass.M_AshGrass"));
	if (!MasterCut) MasterCut = LoadObject<UMaterial>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshGrassCut.M_AshGrassCut"));
	if (!Master || !MasterCut) return Fail("M_AshGrass", TEXT("missing in /Game/Ashlands/Materials: run -run=AshMaterials"));

	FAshMeshSlots Slots;
	TMap<FString, UMaterialInterface*> Made;
	TArray<TUniquePtr<FMeshDescription>> Descs;
	TArray<const FMeshDescription*> Levels;
	for (const std::string& File : E.models[size_t(P.Model)].lods)
	{
		TArray64<uint8> Bytes;
		ash::pack::GlbMesh G;
		std::string Err;
		if (!FFileHelper::LoadFileToArray(Bytes, *ScatterF(File))) return Fail(File, TEXT("cannot be read"));
		if (!ash::pack::readGlb(Bytes.GetData(), size_t(Bytes.Num()), G, Err)) return Fail(File, ScatterF(Err));
		TUniquePtr<FMeshDescription>& D = Descs.Add_GetRef(MakeUnique<FMeshDescription>());
		FStaticMeshAttributes Attr(*D);
		Attr.Register();
		Attr.GetVertexInstanceUVs().SetNumChannels(1);
		for (ash::pack::GlbPart& Part : G.parts)
		{
			const auto M = Pack.materials.find(Part.material);
			if (M == Pack.materials.end()) return Fail(File, TEXT("the pack has no material '") + ScatterF(Part.material) + TEXT("'"));
			UMaterialInterface*& Mat = Made.FindOrAdd(ScatterF(Part.material));
			if (!Mat)
			{
				const bool bLeaf = M->second.type == "foliage", bCut = (bLeaf || M->second.type == "masked") && UAshAssetSubsystem::HasHoles(M->second.baseColor);
				UMaterialInstanceDynamic* MI = Assets.NewPackSurface(M->second, bCut ? MasterCut : Master);
				MI->SetScalarParameterValue(TEXT("Through"), bLeaf ? 0.35f : 0.f);
				MI->SetScalarParameterValue(TEXT("GroundTint"), E.tint);
				MI->SetScalarParameterValue(TEXT("Wind"), E.wind);
				MI->SetScalarParameterValue(TEXT("Float"), E.floats ? 1.f : 0.f);
				MI->SetScalarParameterValue(TEXT("FadeFrom"), E.fadeFrom * 100.f * kScatterReach[Amount]);
				MI->SetScalarParameterValue(TEXT("FadeTo"), E.fadeTo * 100.f * kScatterReach[Amount]);
				Mat = MI;
			}
			// The engine keeps vertex colours as for a screen; ours are plain numbers, so they are bent the other way first. Without any, all is foot: still and tinted.
			if (Part.colours.size() != Part.positions.size()) Part.colours.assign(Part.positions.size(), {0.f, 0.f, 0.f, 1.f});
			for (auto& C : Part.colours)
				for (size_t K = 0; K < 3; ++K) C[K] = C[K] <= 0.04045f ? C[K] / 12.92f : FMath::Pow((C[K] + 0.055f) / 1.055f, 2.4f);
			AshAppendShape(*D, Part, &Part.uvs, &Part.colours, Part.tangents.empty() ? nullptr : &Part.tangents, Slots.Slot(Mat), true);
		}
		if (D->Triangles().Num() == 0) return Fail(File, TEXT("no triangles"));
		Levels.Add(D.Get());
	}
	UStaticMesh* Mesh = NewObject<UStaticMesh>(this, NAME_None, RF_Transient);
	Mesh->SetStaticMaterials(Slots.Materials);
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bBuildSimpleCollision = false;
	Params.bCommitMeshDescription = false;
	Params.bFastBuild = true;
	Params.bAllowCpuAccess = false;
	Mesh->BuildFromMeshDescriptions(Levels, Params);
	// Where each level takes over, in metres, as the share of a wide screen's height that it fills there at 90 degrees.
	const float Metres[] = {0.f, 11.f, 24.f, 36.f};
	const float Radius = float(Mesh->GetBounds().BoxExtent.Size());
	Mesh->GetRenderData()->ScreenSize[0] = 1.f;
	for (int32 I = 1; I < Levels.Num(); ++I) Mesh->GetRenderData()->ScreenSize[I] = 1.78f * Radius / (Metres[I] * 100.f);
	AshMarkRuntimeMesh(Mesh);
	Out = Mesh;
	return Mesh;
}

// ---- Around the player ----

void UAshScatterSubsystem::Clear()
{
	for (auto& [At, C] : Cells)
	{
		if (C.Coming.IsValid()) Dropped.Add(MoveTemp(C.Coming));
		if (AActor* A = C.Holder.Get()) A->Destroy();
	}
	Cells.Reset();
	Meshes.Reset();
	bSettled = false;
}

void UAshScatterSubsystem::Begin(FIntPoint At, UAshAssetSubsystem& Assets)
{
	const ash::esm::WorldDatabase* Db = Assets.Records();
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	if (!Shapes) Shapes = std::make_shared<FShapes>();
	// The colour of every ground picture, as it is now shown.
	TMap<const ash::esm::LandTexture*, FLinearColor> Ground;
	Ground.Add(nullptr, Assets.LandColour(nullptr));
	for (const auto& [Key, Tex] : Db->landTextures()) Ground.Add(&Tex, Assets.LandColour(&Tex));

	FCell& C = Cells.Add(At);
	C.Coming = Async(EAsyncExecution::ThreadPool, [Db, Files = &Data->Files(), Lists = Lists, Shapes = Shapes, At, Share = kScatterShare[Amount], Ground = MoveTemp(Ground)]()
	{
		const double T0 = FPlatformTime::Seconds();
		TSharedPtr<FGrown> Out = MakeShared<FGrown>();
		const std::vector<ash::scatter::Place> Places = ash::scatter::scatterCell(*Db, *Lists, At.X, At.Y,
			[&](const std::string& Model) { return Shapes->Of(*Files, Model); }, Share);
		constexpr float Side = ash::esm::kCellSize / kScatterSquares;
		TMap<FIntVector4, int32> Index;
		for (const ash::scatter::Place& P : Places)
		{
			const int32 X = FMath::Clamp(int32((P.at[0] - At.X * ash::esm::kCellSize) / Side), 0, kScatterSquares - 1);
			const int32 Y = FMath::Clamp(int32((P.at[1] - At.Y * ash::esm::kCellSize) / Side), 0, kScatterSquares - 1);
			int32& I = Index.FindOrAdd(FIntVector4(Y * kScatterSquares + X, P.list, P.entry, P.model), INDEX_NONE);
			const FVector Spot = AshConvert::Position(P.at, kScatterUnit);
			if (I == INDEX_NONE)
			{
				I = Out->Patches.AddDefaulted();
				FPatch& N = Out->Patches[I];
				N.List = P.list;
				N.Entry = P.entry;
				N.Model = P.model;
				N.Middle = FVector((At.X * ash::esm::kCellSize + (X + 0.5f) * Side) * kScatterUnit, -(At.Y * ash::esm::kCellSize + (Y + 0.5f) * Side) * kScatterUnit, Spot.Z);
			}
			FPatch& To = Out->Patches[I];
			const FQuat Lean = FQuat::FindBetweenNormals(FVector::UpVector, FVector(P.up[0], -P.up[1], P.up[2]));
			To.Places.Emplace(Lean * FQuat(FVector::UpVector, P.yaw), Spot - To.Middle, FVector(P.scale));
			// The land's own colours are drawn as they are kept (M_AshTerrain), which is lighter than their plain numbers.
			const FLinearColor* Under = Ground.Find(P.ground);
			const auto Drawn = [](float V) { return V <= 0.0031308f ? V * 12.92f : 1.055f * FMath::Pow(V, 1.f / 2.4f) - 0.055f; };
			const FLinearColor Colour = Under ? *Under : FLinearColor(0.1f, 0.1f, 0.08f);
			To.Custom.Append({Colour.R * Drawn(P.shade[0]), Colour.G * Drawn(P.shade[1]), Colour.B * Drawn(P.shade[2]), P.rank / Share});
		}
		Out->Seconds = FPlatformTime::Seconds() - T0;
		return Out;
	});
}

bool UAshScatterSubsystem::Put(UWorld* W, FIntPoint At, FCell& Cell, int32 Index, UAshAssetSubsystem& Assets)
{
	const FPatch& P = Cell.Grown->Patches[Index];
	UStaticMesh* Mesh = MeshFor(P, Assets);
	if (!Mesh) return false;
	const ash::scatter::Entry& E = (*Lists)[size_t(P.List)].entries[size_t(P.Entry)];
	AActor* Holder = Cell.Holder.Get();
	if (!Holder)
	{
		FActorSpawnParameters S;
		S.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		S.ObjectFlags |= RF_Transient;
		Holder = W->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, S);
		if (!Holder) return false;
		USceneComponent* Root = NewObject<USceneComponent>(Holder, TEXT("Root"));
		Holder->SetRootComponent(Root);
		Root->RegisterComponent();
		Holder->SetActorEnableCollision(false);
		Cell.Holder = Holder;
	}
	UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(Holder);
	C->SetMobility(EComponentMobility::Movable);
	C->SetStaticMesh(Mesh);
	C->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	C->bDisableCollision = true;
	C->SetCanEverAffectNavigation(false);
	C->SetGenerateOverlapEvents(false);
	C->SetCastShadow(E.shadow);
	C->bAffectDynamicIndirectLighting = false;
	C->bAffectDistanceFieldLighting = false;
	C->bVisibleInRayTracing = false;
	C->bReceivesDecals = false;
	C->SetCullDistances(0, FMath::CeilToInt(E.fadeTo * 100.f * kScatterReach[Amount]));
	C->SetNumCustomDataFloats(kScatterFloats);
	C->SetupAttachment(Holder->GetRootComponent());
	C->SetRelativeLocation(P.Middle);
	C->AddInstances(P.Places, false, false, false);
	check(C->PerInstanceSMCustomData.Num() == P.Custom.Num());
	C->PerInstanceSMCustomData = P.Custom;
	C->RegisterComponent();
	Cell.Shown[Index] = C;
	return true;
}

void UAshScatterSubsystem::Tick(float DeltaTime)
{
	Dropped.RemoveAll([](const TFuture<TSharedPtr<FGrown>>& F) { return F.IsReady(); });
	UAshAssetSubsystem* Assets = GetGameInstance()->GetSubsystem<UAshAssetSubsystem>();
	UWorld* W = GetGameInstance()->GetWorld();
	const int32 Want = Assets && Assets->PacksOn() ? AshOptions::GrassAndClutter() : 0;
	if (Want <= 0)
	{
		if (!Cells.IsEmpty() || !Meshes.IsEmpty()) Clear();
		Amount = 0;
		bSettled = true;
		return;
	}
	const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>();
	if (!W || !W->IsGameWorld() || !W->HasBegunPlay() || !FAshCellBuilder::IsExteriorUrl(W) || !Data || !Data->IsOwned() || !Assets->Records())
	{
		if (!Cells.IsEmpty()) Clear();
		return;
	}
	if (!IsInstalled()) return;
	if (Want != Amount || For.Get() != W) { Clear(); Amount = Want; For = W; }
	const APlayerController* PC = W->GetFirstPlayerController();
	TActorIterator<AAshWorldStreamer> Streamer(W);
	if (!PC || !PC->GetPawn() || !Streamer) return;
	FVector Eye;
	FRotator Way;
	PC->GetPlayerViewPoint(Eye, Way);

	double Reach = 0.0;
	for (const ash::scatter::List& L : *Lists) for (const ash::scatter::Entry& E : L.entries) Reach = FMath::Max(Reach, double(E.fadeTo));
	Reach = Reach * 100.0 * kScatterReach[Amount] + kScatterMargin;

	// Cells too far off go, and so does what stands in a cell that is being taken down.
	const TArray<FIntPoint> Ready = Streamer->ReadyCells();
	for (auto It = Cells.CreateIterator(); It; ++It)
	{
		if (Ready.Contains(It.Key()) && ScatterAway(Eye, ScatterCellMiddle(It.Key()), kScatterCell / 2) < Reach + 2 * kScatterMargin) continue;
		if (It.Value().Coming.IsValid()) Dropped.Add(MoveTemp(It.Value().Coming));
		if (AActor* A = It.Value().Holder.Get()) A->Destroy();
		It.RemoveCurrent();
	}

	// One cell at a time on the worker, the nearest first.
	bool bWorking = false;
	for (auto& [At, C] : Cells)
	{
		if (!C.Coming.IsValid()) continue;
		if (!C.Coming.IsReady()) { bWorking = true; continue; }
		C.Grown = C.Coming.Get();
		C.Coming = {};
		C.Shown.SetNum(C.Grown->Patches.Num());
		int32 Number = 0;
		for (const FPatch& P : C.Grown->Patches) Number += P.Places.Num();
		UE_LOG(LogAshScatter, Verbose, TEXT("Cell %d,%d: %d places in %d patches, %.0f ms on a worker"), At.X, At.Y, Number, C.Grown->Patches.Num(), C.Grown->Seconds * 1000.0);
		Longest = FMath::Max(Longest, C.Grown->Seconds);
	}
	bool bMore = false;
	if (!bWorking)
	{
		double Nearest = Reach;
		FIntPoint Next;
		for (const FIntPoint& At : Ready)
			if (const double D = ScatterAway(Eye, ScatterCellMiddle(At), kScatterCell / 2); D < Nearest && !Cells.Contains(At)) { Nearest = D; Next = At; bMore = true; }
		if (bMore) Begin(Next, *Assets);
	}

	// Patches come in the nearest first, a few in a frame; behind a black screen there is time for more.
	struct FNext { double Away; FIntPoint At; int32 Patch; };
	TArray<FNext> List;
	for (auto& [At, C] : Cells)
		for (int32 I = 0; I < C.Shown.Num(); ++I)
		{
			const double D = ScatterAway(Eye, C.Grown->Patches[I].Middle, kScatterCell / kScatterSquares / 2);
			if (UInstancedStaticMeshComponent* Comp = C.Shown[I].Get()) { if (D > Reach + kScatterMargin) { Comp->DestroyComponent(); C.Shown[I] = nullptr; } }
			else if (D < Reach) List.Add({D, At, I});
		}
	List.Sort([](const FNext& A, const FNext& B) { return A.Away < B.Away; });
	const double Until = FPlatformTime::Seconds() + (AshFade::Darkness() > 0.f ? 0.006 : 0.0007);
	int32 Failed = 0, Done = 0;
	for (const FNext& N : List)
	{
		FCell& C = Cells[N.At];
		if (!Put(W, N.At, C, N.Patch, *Assets)) ++Failed;
		++Done;
		if (FPlatformTime::Seconds() > Until) break;
	}
	// Land that is still being built will have its own: the count was taken too early on a busy computer (grass-stays-the-same).
	bool bLand = false;
	const FIntPoint Here0(FMath::FloorToInt32(Eye.X / kScatterCell), FMath::FloorToInt32(-Eye.Y / kScatterCell));
	for (int32 Y = -1; Y <= 1; ++Y)
		for (int32 X = -1; X <= 1; ++X)
			if (const FIntPoint At = Here0 + FIntPoint(X, Y); !Ready.Contains(At) && AAshWorldStreamer::CellExists(At) && ScatterAway(Eye, ScatterCellMiddle(At), kScatterCell / 2) < Reach) bLand = true;
	bSettled = !bLand && !bWorking && !bMore && (List.IsEmpty() || (Failed == Done && Done == List.Num()));
}

// ---- Tests ----

TArray<FVector> UAshScatterSubsystem::Here() const
{
	TArray<FVector> Out;
	for (const auto& [At, C] : Cells)
		for (const auto& Comp : C.Shown)
			if (const UInstancedStaticMeshComponent* I = Comp.Get())
				for (int32 K = 0; K < I->GetInstanceCount(); ++K)
				{
					FTransform T;
					I->GetInstanceTransform(K, T, true);
					Out.Add(T.GetLocation());
				}
	return Out;
}

int32 UAshScatterSubsystem::Solid() const
{
	int32 N = 0;
	for (const auto& [At, C] : Cells)
		for (const auto& Comp : C.Shown)
			if (const UInstancedStaticMeshComponent* I = Comp.Get()) N += I->IsCollisionEnabled() || I->GetCollisionResponseToChannel(ECC_Visibility) != ECR_Ignore || I->CastShadow;
	return N;
}

void UAshScatterSubsystem::LogState() const
{
	int32 Components = 0, Number = 0;
	for (const auto& [At, C] : Cells)
		for (const auto& Comp : C.Shown) if (const UInstancedStaticMeshComponent* I = Comp.Get()) { ++Components; Number += I->GetInstanceCount(); }
	UE_LOG(LogAshScatter, Display, TEXT("Grass and clutter %d: %d pieces in %d components of %d cells%s; the longest cell took %.0f ms on a worker"), Amount, Number, Components, Cells.Num(),
		bSettled ? TEXT("") : TEXT(", more to come"), Longest * 1000.0);
}

static FAutoConsoleCommandWithWorld GAshScatterCmd(TEXT("Ash.Scatter"), TEXT("Ash.Scatter: how much grass and clutter is in the world"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W) { if (const UAshScatterSubsystem* S = UAshScatterSubsystem::Get(W)) S->LogState(); }));
