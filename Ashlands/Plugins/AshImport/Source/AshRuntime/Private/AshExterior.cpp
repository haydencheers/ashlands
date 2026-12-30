// The exterior built at runtime (docs/architecture.md §6 step 5): everything in the importer's persistent World level
// (sky, sun and moon, clouds, fog, weather, the sea, distant land and distant statics, the streamer and the player
// start), spawned into an empty map from the records and the player's files. The importer's ImportWorld and AddSky
// are the reference.
#include "AshCells.h"
#include "AshSave.h"

#include "AshAssets.h"
#include "AshDoors.h"
#include "AshSky.h"
#include "AshSound.h"
#include "AshStorm.h"
#include "AshUnits.h"
#include "AshWorld.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/GameInstance.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "Materials/Material.h"

#include "ash/esm/WorldDatabase.h"
#include "ash/script/Script.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshExterior, Log, All);

namespace
{
constexpr float kExteriorDistantRadius = 400.f;  // cm: smaller statics are not drawn beyond the loaded cells
constexpr float kExteriorSeaLevel = -1.f;        // original units: just below the shore vertices at 0 (spec/units.md §3); what floats was put there for a sea at 0
constexpr float kExteriorSeaCells = 100.f;       // each way from the player, past the distant land

FString ExteriorFromUtf8(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }

template <class T> T* ExteriorSpawn(UWorld* World, const FVector& Location = FVector::ZeroVector, const FRotator& Rotation = FRotator::ZeroRotator)
{
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<T>(T::StaticClass(), Location, Rotation, P);
}

AActor* ExteriorMeshActor(UWorld* World, UStaticMesh* Mesh)
{
	AStaticMeshActor* A = ExteriorSpawn<AStaticMeshActor>(World);
	UStaticMeshComponent* C = A->GetStaticMeshComponent();
	C->SetMobility(EComponentMobility::Movable);
	C->SetStaticMesh(Mesh);
	C->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	C->SetCastShadow(false);
	A->SetActorEnableCollision(false);
	return A;
}

USoundBase* ExteriorSound(const UObject* Context, const ash::esm::WorldDatabase& Db, const std::string& Id, bool bLoop = false)
{
	const ash::esm::SoundData* S = Db.findSound(Id);
	return S ? AshSoundAsset(Context, ExteriorFromUtf8(S->file), bLoop, S->volume / 255.f) : nullptr;
}

AAshSky* ExteriorSky(UWorld* World, const ash::esm::WorldDatabase& Db)
{
	ADirectionalLight* Sun = ExteriorSpawn<ADirectionalLight>(World, FVector::ZeroVector, FRotator(-40.f, 30.f, 0.f));
	Sun->SetMobility(EComponentMobility::Movable);
	UDirectionalLightComponent* SunC = CastChecked<UDirectionalLightComponent>(Sun->GetLightComponent());
	SunC->SetAtmosphereSunLight(true);
	SunC->SetAtmosphereSunLightIndex(0);
	SunC->SetIntensity(8.f);
	SunC->SetForwardShadingPriority(1);  // over the moon, for what can take only one of them (D21)
	ADirectionalLight* Moon = ExteriorSpawn<ADirectionalLight>(World, FVector::ZeroVector, FRotator(-40.f, 210.f, 0.f));
	Moon->SetMobility(EComponentMobility::Movable);
	UDirectionalLightComponent* MoonC = CastChecked<UDirectionalLightComponent>(Moon->GetLightComponent());
	MoonC->SetAtmosphereSunLight(true);
	MoonC->SetAtmosphereSunLightIndex(1);
	MoonC->SetLightColor(MoonColour);
	MoonC->SetIntensity(0.f);
	ExteriorSpawn<ASkyAtmosphere>(World);
	ASkyLight* Sky = ExteriorSpawn<ASkyLight>(World);
	Sky->GetLightComponent()->SetMobility(EComponentMobility::Movable);
	Sky->GetLightComponent()->SetRealTimeCaptureEnabled(true);
	APostProcessVolume* PP = ExteriorSpawn<APostProcessVolume>(World);
	PP->bUnbound = true;

	AAshSky* Clock = ExteriorSpawn<AAshSky>(World);
	Clock->StartHour = Db.globalValue("GameHour", 9.f);
	Clock->TimeScale = Db.globalValue("TimeScale", 30.f);
	Clock->EditorHour = Clock->StartHour;
	Clock->Sun = Sun;
	Clock->Moon = Moon;
	Clock->SkyLight = Sky;
	Clock->PostProcess = PP;
	Clock->Fog = ExteriorSpawn<AExponentialHeightFog>(World);
	Clock->Clouds = ExteriorSpawn<AVolumetricCloud>(World);
	Clock->PrecipitationMaterial = LoadObject<UMaterial>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshPrecipitation.M_AshPrecipitation"));
	Clock->WeatherLoops.Init(nullptr, int32(EAshWeather::Count));
	// What each weather sounds like all the time (Morrowind.ini, "Rain Loop Sound ID" and "Ambient Loop Sound ID"; snow has none).
	const char* Loops[] = {nullptr, nullptr, nullptr, nullptr, "Rain", "rain heavy", "ashstorm", "Blight", nullptr, "BM Blizzard"};
	for (int32 I = 0; I < int32(EAshWeather::Count); ++I)
		if (Loops[I]) Clock->WeatherLoops[I] = ExteriorSound(World, Db, Loops[I], true);
	for (const char* Thunder : {"Thunder0", "Thunder1", "Thunder2", "Thunder3"})
		if (USoundBase* S = ExteriorSound(World, Db, Thunder)) Clock->ThunderSounds.Add(S);
	Clock->Apply(Clock->StartHour);
	UAshStormComponent::MakeReady(World);
	return Clock;
}

// Every exterior static big enough to be seen from afar, as instances of one component per mesh.
void ExteriorDistantStatics(UWorld* World, const ash::esm::WorldDatabase& Db, UAshAssetSubsystem& Assets, AAshWorldStreamer* Streamer)
{
	AActor* Holder = ExteriorSpawn<AActor>(World);
	USceneComponent* Root = NewObject<USceneComponent>(Holder, TEXT("Root"));
	Holder->SetRootComponent(Root);
	Root->RegisterComponent();
	TMap<UStaticMesh*, int32> CompOf;
	TArray<TArray<FTransform>> Pending;
	TArray<TArray<FIntPoint>> PendingCells;
	TArray<TArray<TPair<FString, bool>>> PendingKeys;
	TMap<FString, bool> PutsUp;  // scripts that can bring a thing out: it is not there until they have
	int32 Instances = 0;
	for (const auto& [K, C] : Db.exteriors())
	{
		const FIntPoint Cell(K.first, K.second);
		for (const ash::esm::PlacedRef& P : C.refs)
		{
			const ash::esm::CellRef& Ref = P.ref;
			const ash::esm::BaseObject* Base = Db.findBase(Ref.baseId);
			if (!Base || Base->model.empty()) continue;
			const std::string Model = ash::esm::toLowerAscii(Base->model);
			// Quest buildings are activators. Of those only buildings: the rest are clouds, glows and small things.
			const bool bBuilding = Base->type == ash::esm::BaseType::Activator && Model.rfind("x\\", 0) == 0;
			if ((Base->type != ash::esm::BaseType::Static && !bBuilding) || Model.rfind("marker_", 0) == 0) continue;
			if (Assets.ModelRadius(Base->model) * Ref.scale < kExteriorDistantRadius) continue;
			const FAshRuntimeMesh& M = Assets.StaticMesh(Base->model);
			if (!M.Mesh) continue;
			Assets.KeepForFar(M.Mesh);
			int32* Index = CompOf.Find(M.Mesh);
			if (!Index)
			{
				Index = &CompOf.Add(M.Mesh, Pending.AddDefaulted());
				PendingCells.AddDefaulted();
				PendingKeys.AddDefaulted();
			}
			Pending[*Index].Add(FTransform(AshConvert::Rotation(ash::esm::refRotationMatrix(Ref.rot)), AshConvert::Position(Ref.pos, AshConvert::DefaultUnitScale), FVector(Ref.scale)));
			PendingCells[*Index].Add(Cell);
			TPair<FString, bool>& Key = PendingKeys[*Index].AddDefaulted_GetRef();
			Key.Value = false;
			if (!Base->script.empty() || Ref.persistent)
			{
				Key.Key = FString::Printf(TEXT("%d,%d#%d#%s"), Cell.X, Cell.Y, int32(Ref.refNum), *ExteriorFromUtf8(ash::esm::toLowerAscii(Ref.baseId)));
				if (!Base->script.empty())
				{
					bool* Up = PutsUp.Find(ExteriorFromUtf8(Base->script));
					if (!Up)
					{
						const ash::script::ScriptRecord* S = Db.findScript(Base->script);
						Up = &PutsUp.Add(ExteriorFromUtf8(Base->script), S && ash::esm::toLowerAscii(S->source).find("enable") != std::string::npos);
					}
					Key.Value = *Up;
				}
			}
			++Instances;
		}
	}
	Streamer->DistantComponents.SetNum(Pending.Num());
	for (const auto& [Mesh, Index] : CompOf)
	{
		UHierarchicalInstancedStaticMeshComponent* Comp = NewObject<UHierarchicalInstancedStaticMeshComponent>(Holder);
		Comp->SetStaticMesh(Mesh);
		Comp->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
		Comp->SetCastShadow(false);
		// Rays reach some 200 m, and these begin beyond that. They cost the card 50,000 more shapes to look through, some of no size (D102).
		Comp->SetVisibleInRayTracing(false);
		Comp->SetMobility(EComponentMobility::Movable);  // instances are hidden and shown at run time
		Comp->SetupAttachment(Root);
		Comp->RegisterComponent();
		const TArray<int32> Added = Comp->AddInstances(Pending[Index], /*bShouldReturnIndices*/ true, /*bWorldSpace*/ true);
		for (int32 I = 0; I < Added.Num(); ++I)
		{
			FAshCellInstances& CI = Streamer->DistantCells.FindOrAdd(PendingCells[Index][I]);
			CI.Components.Add(Index);
			CI.Instances.Add(Added[I]);
			CI.Transforms.Add(Pending[Index][I]);
			CI.Keys.Add(PendingKeys[Index][I].Key);
			CI.Hides.Add(PendingKeys[Index][I].Value);
			CI.Gone.Add(false);
			CI.bQuests |= !PendingKeys[Index][I].Key.IsEmpty();
		}
		Streamer->DistantComponents[Index] = Comp;
	}
	UE_LOG(LogAshExterior, Display, TEXT("Distant statics: %d instances of %d meshes"), Instances, Pending.Num());
}

// Every region with its weather and sounds, for the sky; which is which, by id.
TMap<FString, int32> ExteriorRegions(UWorld* World, const ash::esm::WorldDatabase& Db, AAshSky& Clock)
{
	TMap<FString, int32> Index;
	for (const auto& [Id, Rg] : Db.regions())
	{
		FAshRegionWeather R;
		R.Name = ExteriorFromUtf8(Rg.name.empty() ? Rg.id : Rg.name);
		R.Id = ExteriorFromUtf8(Rg.id);
		R.Chances.Init(0, int32(EAshWeather::Count));
		for (size_t I = 0; I < Rg.weatherChances.size() && I < size_t(EAshWeather::Count); ++I) R.Chances[int32(I)] = Rg.weatherChances[I];
		for (const ash::esm::RegionSound& RS : Rg.sounds)
			if (USoundBase* S = ExteriorSound(World, Db, RS.sound)) { R.Sounds.Add(S); R.SoundChances.Add(RS.chance); }
		Index.Add(ExteriorFromUtf8(ash::esm::toLowerAscii(Rg.id)), Clock.Regions.Num());
		Clock.Regions.Add(MoveTemp(R));
	}
	return Index;
}
}  // namespace

// A room under the open sky (Mournhold): the sky and weather of its region over a place that is built like any other room.
void FAshCellBuilder::BuildRoomSky(UWorld* World, const ash::esm::MergedCell& Cell)
{
	const ash::esm::WorldDatabase* Db = Records();
	if (!Db) return;
	AAshSky* Clock = ExteriorSky(World, *Db);
	const TMap<FString, int32> Regions = ExteriorRegions(World, *Db, *Clock);
	if (const int32* I = Regions.Find(ExteriorFromUtf8(ash::esm::toLowerAscii(Cell.header.region)))) Clock->SetRegion(*I);
	// Fog thins with height above the sea; there is none here, so it is put as far below the streets as a coast town lies above it.
	TArray<float> Heights;
	for (const ash::esm::PlacedRef& P : Cell.refs) Heights.Add(P.ref.pos[2] * AshConvert::DefaultUnitScale);
	Heights.Sort();
	Clock->Streets = Heights.Num() ? Heights[Heights.Num() / 4] : 0.f;
	if (Clock->Fog) Clock->Fog->SetActorLocation(FVector(0.f, 0.f, Clock->Streets - 1000.f));
	UE_LOG(LogAshExterior, Display, TEXT("Sky over '%s', streets at %.0f cm"), *ExteriorFromUtf8(Cell.header.name), Clock->Streets);
}

void FAshCellBuilder::BuildExteriorWorld(UWorld* World)
{
	const ash::esm::WorldDatabase* Db = Records();
	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(World);
	if (!Db || !Assets) return;
	const double T0 = FPlatformTime::Seconds();

	// Start where the game starts outdoors: the Census Office exit into town (docs/importer.md "Streamed world").
	FTransform Start(FRotator::ZeroRotator, FVector(0.f, 0.f, 3000.f));
	if (const ash::esm::MergedCell* Office = Db->findInterior("Seyda Neen, Census and Excise Office"))
		for (const ash::esm::PlacedRef& P : Office->refs)
			if (P.ref.door && P.ref.door->cell.empty() && ash::esm::toLowerAscii(P.ref.baseId) == "chargen exit door")
				Start = DoorArrival(*P.ref.door);
	if (const UAshSaveSubsystem* Saves = UAshSaveSubsystem::Get(World); Saves && Saves->WantsScenery()) Start = FTransform(FRotator(0.f, 12.f, 0.f), UAshSaveSubsystem::SceneryAt);
	// The empty map may bring a player start of its own; the game would pick between the two at random.
	for (TActorIterator<APlayerStart> It(World); It; ++It) It->Destroy();
	ExteriorSpawn<APlayerStart>(World, Start.GetLocation(), FRotator(0.f, Start.Rotator().Yaw, 0.f));

	AAshSky* Clock = ExteriorSky(World, *Db);
	AActor* Water = nullptr;
	if (UStaticMesh* Sea = Assets->WaterPlane(kExteriorSeaCells * ash::esm::kCellSize))
	{
		Water = ExteriorMeshActor(World, Sea);
		Water->SetActorLocation(FVector(0.f, 0.f, kExteriorSeaLevel * AshConvert::DefaultUnitScale));
		Water->Tags.Add(TEXT("AshWater"));  // the player swims below its top; UAshAssetSubsystem gives it the material
	}
	AAshWorldStreamer* Streamer = ExteriorSpawn<AAshWorldStreamer>(World);
	Streamer->UnitScale = AshConvert::DefaultUnitScale;
	Streamer->Water = Water;
	Streamer->Sky = Clock;

	const double T1 = FPlatformTime::Seconds();
	for (UStaticMesh* Mesh : Assets->DistantLandMeshes())
	{
		AActor* A = ExteriorMeshActor(World, Mesh);
		A->Tags.Add(TEXT("AshDistant"));
		Streamer->DistantLand.Add(A);
	}
	const double T2 = FPlatformTime::Seconds();
	ExteriorDistantStatics(World, *Db, *Assets, Streamer);
	const double T3 = FPlatformTime::Seconds();

	// Every region, and the region of every exterior cell. Their ambient sounds too.
	const TMap<FString, int32> RegionIndex = ExteriorRegions(World, *Db, *Clock);
	for (const auto& [K, C] : Db->exteriors())
		if (const int32* I = RegionIndex.Find(ExteriorFromUtf8(ash::esm::toLowerAscii(C.header.region))))
			Streamer->CellRegions.Add(FIntPoint(K.first, K.second), uint8(*I));
	// The region one arrives in, so that the weather a script has set for it is there from the start.
	FVector At = Start.GetLocation();
	if (const UAshTravelSubsystem* T = World->GetGameInstance()->GetSubsystem<UAshTravelSubsystem>())
		if (FVector Coming; T->GetPendingArrival(Coming)) At = Coming;
	if (const uint8* R = Streamer->CellRegions.Find(Streamer->CellAt(At))) Clock->SetRegion(*R);

	UE_LOG(LogAshExterior, Display, TEXT("Built exterior world: %d distant land chunks %.2f s, distant statics %.2f s, %d regions, %.2f s in all"),
		Streamer->DistantLand.Num(), T2 - T1, T3 - T2, Clock->Regions.Num(), FPlatformTime::Seconds() - T0);
}
