#include "AshCells.h"
#include "ash/world/LandEdges.h"
#include "Async/ParallelFor.h"
#include "AshFilm.h"
#include "AshLoadingScreen.h"
#include "AshLook.h"
#include "Containers/Ticker.h"
#include "AshWorld.h"
#include "EngineUtils.h"

#include "AshActors.h"

#include "AshAssets.h"
#include "AshCombatComponent.h"
#include "AshCharacter.h"
#include "ash/character/Character.h"
#include "ash/items/Items.h"
#include "AshAmbience.h"
#include "AshDoors.h"
#include "AshMoving.h"
#include "AshReference.h"
#include "AshRefill.h"
#include "AshScripts.h"
#include "AshSound.h"
#include "AshSpellShow.h"
#include "AshTurning.h"
#include "AshUnits.h"
#include "AshVoice.h"
#include "AshFigure.h"

#include "Components/AudioComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/PointLight.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/LightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/TextureCube.h"
#include "GameFramework/PlayerStart.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundWave.h"

#include "ash/esm/WorldDatabase.h"
#include "ash/esm/Actors.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshCells, Log, All);

namespace
{
// Lamps that flicker or pulse (LHDT flags 0x8 flicker, 0x40 slow flicker, 0x80 pulse, 0x100 slow pulse).
// Also dresses it for the look in force, again whenever that changes.
void CellsFlicker(UPointLightComponent* Light, uint32 Flags, float Full, bool bOpenAir)
{
	AshLook::DressLamp(Light, Full, bOpenAir);
	const bool bFlicker = (Flags & (0x8 | 0x40)) != 0, bPulse = (Flags & (0x80 | 0x100)) != 0;
	const float Speed = (Flags & (0x40 | 0x100)) ? 0.4f : 1.f;
	float Time = FMath::FRand() * 10.f;
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[Weak = TWeakObjectPtr<UPointLightComponent>(Light), bFlicker, bPulse, bOpenAir, Speed, Full, Time, Look = AshLook::Version()](float DeltaTime) mutable
		{
			UPointLightComponent* L = Weak.Get();
			if (!L) return false;
			if (Look != AshLook::Version()) { Look = AshLook::Version(); AshLook::DressLamp(L, Full, bOpenAir); }
			if (!bFlicker && !bPulse) return true;
			Time += DeltaTime * Speed;
			const float Wave = bFlicker ? FMath::PerlinNoise1D(Time * 9.f) * 0.3f : FMath::Sin(Time * 3.f) * 0.25f;
			L->SetIntensity(Full * AshLook::LampScale(bOpenAir) * (1.f + Wave));
			return true;
		}), 0.05f);
}

FString CellsFromUtf8(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
constexpr float kCellsUnitScale = AshConvert::DefaultUnitScale;

// Light flag bits (LHDT, spec/esm.md §4.2), as the importer reads them.
constexpr uint32 kCellsLightNegative = 0x0004;
constexpr uint32 kCellsLightOffByDefault = 0x0020;
// The importer's light settings (FAshImportSettings defaults, tuned visually, docs/importer.md).
constexpr float kCellsLightBrightness = 1.5f;
constexpr float kCellsLightFalloff = 2.f;
constexpr float kCellsAmbientScale = 2.f;
constexpr float kCellsMinAmbient = 0.06f;
constexpr float kCellsSunlightLux = 0.5f;
constexpr float kCellsExposureBias = 0.5f;
constexpr float kCellsGreyGain = 18.f;

FAshCellBuilder::FStats GCellStats;
bool GPlacingExtras = false;

// What a placed levelled list holds: rolled for the player's level the first time, then remembered (null: nothing). A list of creatures is
// rolled anew some days after what it held has died (AshRefill).
const ash::esm::BaseObject* CellsRolled(const UWorld* World, const ash::esm::WorldDatabase& Db, const FString& CellName, int32 RefNum,
	const ash::esm::BaseObject& List)
{
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	UAshReferenceState* State = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
	if (!State) return nullptr;
	const bool bCreature = List.type == ash::esm::BaseType::LeveledCreature;
	if (bCreature) AshRefill::SettleList(GI, CellName, RefNum);
	const FString Key = FString::Printf(TEXT("%s#%d"), *CellName, RefNum);
	const FString* Had = State->Rolls.Find(Key);
	if (!Had)
	{
		UAshCharacterSubsystem* Ch = GI->GetSubsystem<UAshCharacterSubsystem>();
		ash::items::Rng Rng(uint64(FPlatformTime::Cycles64()) ^ uint64(GetTypeHash(Key)));
		const std::string Pick = ash::items::pickLeveled(Db, List, Ch ? Ch->Pc().level : 1, Rng);
		Had = &State->Rolls.Add(Key, FString(UTF8_TO_TCHAR(Pick.c_str())));
		if (bCreature && Pick.empty()) AshRefill::NoteEmpty(GI, CellName, RefNum);
	}
	return Had->IsEmpty() ? nullptr : Db.findBase(TCHAR_TO_UTF8(**Had));
}

// Gone from where its record put it: deleted, or moved by a script.
bool CellsGone(const UWorld* World, const FString& CellName, const ash::esm::CellRef& Ref)
{
	const UAshReferenceState* S = World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UAshReferenceState>() : nullptr;
	if (!S || (S->Deleted.IsEmpty() && S->Moved.IsEmpty())) return false;
	const FString Key = FString::Printf(TEXT("%s#%d#%s"), *CellName, int32(Ref.refNum), UTF8_TO_TCHAR(ash::esm::toLowerAscii(Ref.baseId).c_str()));
	return S->Deleted.Contains(Key) || (!GPlacingExtras && S->Moved.Contains(Key));
}

// A body whose time is up goes before it is built (AshRefill).
bool CellsCleared(const UWorld* World, const FString& CellName, const ash::esm::CellRef& Ref)
{
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	if (!GI) return false;
	const FString Key = FString::Printf(TEXT("%s#%d#%s"), *CellName, int32(Ref.refNum), *FName(UTF8_TO_TCHAR(ash::esm::toLowerAscii(Ref.baseId).c_str())).ToString());
	if (AshRefill::Due(GI, Key) != AshRefill::EDue::Goes) return false;
	AshRefill::Clear(GI, Key);
	return true;
}

// The importer's level-relative interior map path (SafePath of the cell name), still used by door travel until
// interiors are built at runtime too.
FString CellsSafePath(const FString& In)
{
	FString Out;
	for (TCHAR C : In.ToLower())
	{
		if (C == TEXT('\\') || C == TEXT('/')) Out.AppendChar(TEXT('/'));
		else if ((C >= TEXT('a') && C <= TEXT('z')) || (C >= TEXT('0') && C <= TEXT('9')) || C == TEXT('_')) Out.AppendChar(C);
		else Out.AppendChar(TEXT('_'));
	}
	return Out;
}

USoundBase* CellsSound(const UObject* Context, const ash::esm::WorldDatabase& Db, const std::string& Id)
{
	if (Id.empty()) return nullptr;
	const ash::esm::SoundData* S = Db.findSound(Id);
	return S ? AshSoundAsset(Context, CellsFromUtf8(S->file)) : nullptr;
}

AActor* SpawnAt(UWorld* World, UClass* Class, const FTransform& T)
{
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	P.bNoFail = true;
	return World->SpawnActor(Class, &T, P);
}

// A static mesh actor. The engine refuses to change the mesh of a static component once play has begun (which left
// cells built while walking empty), so the component is movable while the mesh is set.
AStaticMeshActor* SpawnMesh(UWorld* World, const FTransform& T, UStaticMesh* Mesh, bool bMovable = false)
{
	AStaticMeshActor* A = Cast<AStaticMeshActor>(SpawnAt(World, AStaticMeshActor::StaticClass(), T));
	UStaticMeshComponent* C = A->GetStaticMeshComponent();
	C->SetMobility(EComponentMobility::Movable);
	C->SetStaticMesh(Mesh);
	AshRugs::Lay(C);
	if (!bMovable) C->SetMobility(EComponentMobility::Static);
	return A;
}

void AddReference(AActor* A, const ash::esm::CellRef& Ref, const ash::esm::BaseObject& Base, const FString& CellName)
{
	UAshSpellShowSubsystem::Lying(A, Base);
	// The importer's rule: plain statics carry no reference unless scripted or persistent.
	if (Base.type == ash::esm::BaseType::Static && Base.script.empty() && !Ref.persistent) return;
	UAshReferenceComponent* C = NewObject<UAshReferenceComponent>(A, TEXT("Reference"));
	C->BaseId = FName(*CellsFromUtf8(ash::esm::toLowerAscii(Ref.baseId)));
	if (!Base.script.empty()) C->Script = FName(*CellsFromUtf8(ash::esm::toLowerAscii(Base.script)));
	C->Cell = CellName;
	C->RefNum = int32(Ref.refNum);
	C->bPersistent = Ref.persistent;
	if (!Ref.owner.empty()) C->Owner = FName(*CellsFromUtf8(ash::esm::toLowerAscii(Ref.owner)));
	C->LockLevel = FMath::Clamp(Ref.lockLevel.value_or(0), 0, 100);
	C->KeyId = CellsFromUtf8(Ref.key);
	C->TrapSpell = CellsFromUtf8(Ref.trap);
	C->Count = FMath::Max(1, FMath::Abs(Ref.count.value_or(1)));
	if (!Ref.faction.empty()) { C->Faction = FName(*CellsFromUtf8(ash::esm::toLowerAscii(Ref.faction))); C->FactionRank = FMath::Max(0, Ref.factionRank); }
	if (!Ref.ownerGlobal.empty()) C->OwnerGlobal = FName(*CellsFromUtf8(ash::esm::toLowerAscii(Ref.ownerGlobal)));
	for (int32 I = 0; I < 3; ++I) C->Angles[I] = FMath::RadiansToDegrees(Ref.rot[I]);
	C->StartAngles = C->Angles;
	A->AddInstanceComponent(C);
	C->RegisterComponent();
	C->PutAt = C->PlacedAt = A->GetActorTransform();
	// Where a script left it.
	if (const UGameInstance* GI = A->GetGameInstance())
		if (const UAshReferenceState* State = GI->GetSubsystem<UAshReferenceState>())
			// (A body is laid down by its combat component, which must still know the placed spot for those who come back.)
			if (const FTransform* Left = State->Posed.Find(C->Key()); Left && !State->Dead.Contains(C->Key()))
			{
				if (USceneComponent* Root = A->GetRootComponent()) Root->SetMobility(EComponentMobility::Movable);
				A->SetActorTransform(*Left);
				if (const FVector* Turned = State->PosedAngles.Find(C->Key())) C->Angles = *Turned;
				C->PutAt = *Left;
			}
	if (const UAshReferenceState* S = A->GetGameInstance() ? A->GetGameInstance()->GetSubsystem<UAshReferenceState>() : nullptr)
		if (const float* Scale = S->Scale.Find(C->Key())) A->SetActorScale3D(FVector(*Scale));
}

void AddLoopSound(AActor* A, const ash::esm::WorldDatabase& Db, const std::string& SoundId)
{
	const ash::esm::SoundData* SD = Db.findSound(SoundId);
	USoundWave* Wave = SD ? AshSoundAsset(A, CellsFromUtf8(SD->file), /*bLoop*/ true) : nullptr;
	if (!Wave) return;
	AshAddLoopSound(A, Wave, SD->volume / 255.f, 1.f, SD->minRange, SD->maxRange);
}

void AddDoor(AActor* A, const ash::esm::WorldDatabase& Db, const ash::esm::CellRef& Ref, const ash::esm::BaseObject& Base)
{
	UAshDoorComponent* C = NewObject<UAshDoorComponent>(A, TEXT("Door"));
	C->LockLevel = FMath::Clamp(Ref.lockLevel.value_or(0), 0, 100);
	C->KeyId = CellsFromUtf8(Ref.key);
	C->TrapSpell = CellsFromUtf8(Ref.trap);
	if (C->LockLevel > 0)
	{
		C->LockedSound = CellsSound(A, Db, "LockedDoor");
		C->UnlockSound = CellsSound(A, Db, "Open Lock");
	}
	C->OpenSound = CellsSound(A, Db, Base.sound);
	C->CloseSound = CellsSound(A, Db, Base.closeSound);
	if (!Ref.door)
	{
		C->bSwing = true;  // rotates at run time: the mesh is movable (set by the caller)
	}
	else
	{
		const ash::esm::DoorDestination& D = *Ref.door;
		const FTransform T = FAshCellBuilder::DoorArrival(D);
		C->DestLocation = T.GetLocation();
		C->DestYaw = float(T.Rotator().Yaw);
		if (D.cell.empty())
		{
			C->DestGrid = FIntPoint(FMath::FloorToInt(D.pos[0] / ash::esm::kCellSize), FMath::FloorToInt(D.pos[1] / ash::esm::kCellSize));
			// By the place's name, else its region's (the sea and the far wilds have neither).
			const ash::esm::MergedCell* Out = Db.findExterior(C->DestGrid.X, C->DestGrid.Y);
			const ash::esm::Region* Region = Out ? Db.findRegion(Out->header.region) : nullptr;
			C->DestCellName = Out && !Out->header.name.empty() ? CellsFromUtf8(Out->header.name)
				: Region && !Region->name.empty() ? CellsFromUtf8(Region->name) : FString(TEXT("outside"));
		}
		else
		{
			C->DestMap = FAshCellBuilder::InteriorMap(CellsFromUtf8(D.cell));
			C->DestCellName = CellsFromUtf8(D.cell);
		}
	}
	A->AddInstanceComponent(C);
	C->RegisterComponent();
	++GCellStats.Doors;
}
}  // namespace

const ash::esm::WorldDatabase* FAshCellBuilder::Records()
{
	if (!GEngine) return nullptr;
	for (const FWorldContext& C : GEngine->GetWorldContexts())
		if (C.OwningGameInstance)
			if (const UAshScriptSubsystem* S = C.OwningGameInstance->GetSubsystem<UAshScriptSubsystem>())
				if (S->World()) return S->World();
	return nullptr;
}

const FAshCellBuilder::FStats& FAshCellBuilder::GetStats() { return GCellStats; }

FTransform FAshCellBuilder::DoorArrival(const ash::esm::DoorDestination& D)
{
	// Pawn 100 cm above the stored point; yaw from the stored z rotation (clockwise from north, spec/esm.md §5.3).
	const FVector Loc = AshConvert::Position(D.pos, kCellsUnitScale) + FVector(0, 0, 100);
	return FTransform(FRotator(0.f, FMath::RadiansToDegrees(D.rot[2]) - 90.f, 0.f), Loc);
}

bool FAshCellBuilder::ExteriorExists(int32 X, int32 Y)
{
	const ash::esm::WorldDatabase* Db = Records();
	return Db && (Db->findLand(X, Y) || Db->findExterior(X, Y) || Edges().beyond(X, Y));
}

const ash::world::LandEdges& FAshCellBuilder::Edges() { return Made().edges(); }

const ash::esm::Land* FAshCellBuilder::Ground(int32 X, int32 Y)
{
	const ash::esm::WorldDatabase* Db = Records();
	const ash::esm::MergedLand* L = Db ? Db->findLand(X, Y) : nullptr;
	if (!L || !L->land.hasHeights) L = Made().land(X, Y);
	return L ? &L->land : nullptr;
}

const ash::world::MadeLand& FAshCellBuilder::Made()
{
	// The records stay as they are for as long as the game runs.
	static ash::world::MadeLand Known;
	static const ash::esm::WorldDatabase* Of = nullptr;
	if (const ash::esm::WorldDatabase* Db = Records(); Db && Db != Of)
	{
		const double T0 = FPlatformTime::Seconds();
		Of = Db;
		Known = ash::world::MadeLand(*Db, [](int Count, const std::function<void(int)>& One) { ParallelFor(Count, [&One](int32 I) { One(I); }); });
		UE_LOG(LogAshCells, Display, TEXT("Land edges: %d cuts through dry land, %d cells of made-up country beyond, %.0f ms"), int32(Known.edges().cuts().size()), int32(Known.all().size()), (FPlatformTime::Seconds() - T0) * 1000.0);
	}
	return Known;
}

bool FAshCellBuilder::BuildExterior(UWorld* World, int32 X, int32 Y, TArray<TWeakObjectPtr<AActor>>& Out)
{
	if (!Records() || !UAshAssetSubsystem::Get(World)) return false;
	FProgress All;
	ContinueExterior(World, X, Y, All, DBL_MAX, Out);
	return true;
}

bool FAshCellBuilder::ContinueExterior(UWorld* World, int32 X, int32 Y, FProgress& At, double Until, TArray<TWeakObjectPtr<AActor>>& Out)
{
	const ash::esm::WorldDatabase* Db = Records();
	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(World);
	if (!Db || !Assets) return true;
	const double T0 = FPlatformTime::Seconds();
	const auto Later = [&]() { At.Seconds += FPlatformTime::Seconds() - T0; return false; };
	if (!At.bLand)
	{
		if (Until != DBL_MAX && !Assets->LandReady(X, Y)) return Later();
		At.bLand = true;
		if (UStaticMesh* Terrain = Assets->TerrainCell(X, Y)) Out.Add(SpawnMesh(World, FTransform(UAshAssetSubsystem::TerrainOrigin(X, Y)), Terrain));
		if (FPlatformTime::Seconds() >= Until) return Later();
	}
	if (const ash::esm::MergedCell* Cell = Db->findExterior(X, Y); Cell && !PlaceSome(World, *Cell, FString::Printf(TEXT("%d,%d"), X, Y), At, Until, Out)) return Later();
	PlaceExtras(World, FString::Printf(TEXT("%d,%d"), X, Y), Out);
	++GCellStats.Cells;
	const double Dt = At.Seconds + FPlatformTime::Seconds() - T0;
	GCellStats.Seconds += Dt;
	UE_LOG(LogAshCells, Verbose, TEXT("Built cell %d,%d: %.3f s; models and pictures so far %.3f s"), X, Y, Dt, Assets->GetStats().Seconds);
	return true;
}

FString FAshCellBuilder::InteriorMap(const FString& CellName)
{
	return TEXT("/Engine/Maps/Entry?AshCell=") + CellsSafePath(CellName);
}

FString FAshCellBuilder::UrlCell(const UWorld* World)
{
	return World ? FString(World->URL.GetOption(TEXT("AshCell="), TEXT(""))) : FString();
}

namespace
{
// The room the world was built from. Asked for every frame in several places, so the last answer is kept.
const ash::esm::MergedCell* CellsRoom(const UWorld* World)
{
	const FString Safe = FAshCellBuilder::UrlCell(World);
	const ash::esm::WorldDatabase* Db = FAshCellBuilder::Records();
	if (Safe.IsEmpty() || !Db) return nullptr;
	static FString Asked;
	static const ash::esm::WorldDatabase* In = nullptr;
	static const ash::esm::MergedCell* Found = nullptr;
	if (Asked != Safe || In != Db)
	{
		Asked = Safe;
		In = Db;
		Found = nullptr;
		for (const auto& [Key, Cell] : Db->interiors())
			if (CellsSafePath(CellsFromUtf8(Cell.header.name)) == Safe) { Found = &Cell; break; }
	}
	return Found;
}
}  // namespace

FString FAshCellBuilder::InteriorName(const UWorld* World)
{
	const ash::esm::MergedCell* Cell = CellsRoom(World);
	return Cell ? CellsFromUtf8(Cell->header.name) : FString();
}

bool FAshCellBuilder::HasOwnSky(const ash::esm::MergedCell& Cell) { return Cell.header.isInterior() && (Cell.header.flags & 0x80); }

bool FAshCellBuilder::IsUnderSky(const UWorld* World)
{
	if (IsExteriorUrl(World)) return true;
	const ash::esm::MergedCell* Cell = CellsRoom(World);
	return Cell && HasOwnSky(*Cell);
}

FString FAshCellBuilder::CellLabel(const UWorld* World, const FVector& At, bool bOutdoors)
{
	const FString Inside = InteriorName(World);
	if (!bOutdoors && !Inside.IsEmpty()) return Inside;
	return FString::Printf(TEXT("%d,%d"), int32(FMath::FloorToInt(At.X / ash::esm::kCellSize)), int32(FMath::FloorToInt(At.Y / ash::esm::kCellSize)));
}

namespace
{
ash::esm::MergedCell CellsOne(const FAshPlacement& P)
{
	ash::esm::MergedCell Cell;
	ash::esm::PlacedRef R;
	R.ref.refNum = uint32(P.RefNum);
	R.ref.baseId = TCHAR_TO_UTF8(*P.BaseId);
	R.ref.persistent = true;
	R.ref.pos = {float(P.Position.X), float(P.Position.Y), float(P.Position.Z)};
	R.ref.rot = {0.f, 0.f, P.Yaw};
	Cell.refs.push_back(std::move(R));
	// The room it stands in, or it would pass for outdoors: with the sea at height 0 in a dry house.
	if (const ash::esm::WorldDatabase* Db = FAshCellBuilder::Records())
		if (const ash::esm::MergedCell* In = Db->findInterior(TCHAR_TO_UTF8(*P.Cell))) Cell.header = In->header;
	return Cell;
}
}  // namespace

void FAshCellBuilder::SweepBuild(UWorld* World, const ash::esm::MergedCell& Cell, TArray<TWeakObjectPtr<AActor>>& Out)
{
	PlaceRefs(World, Cell, CellsFromUtf8(Cell.header.name), Out);
}

void FAshCellBuilder::PlaceExtras(UWorld* World, const FString& CellName, TArray<TWeakObjectPtr<AActor>>& Out)
{
	const UAshReferenceState* S = World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UAshReferenceState>() : nullptr;
	if (!S || !Records()) return;
	AshRefill::SettleMoved(World->GetGameInstance(), CellName);
	TGuardValue<bool> Guard(GPlacingExtras, true);
	for (const auto& [Key, P] : S->Moved)
		if (!(AshRefill::IsSummoned(Key) && S->Dead.Contains(Key)) && P.Cell.Equals(CellName, ESearchCase::IgnoreCase)) PlaceRefs(World, CellsOne(P), P.Origin, Out);
}

void FAshCellBuilder::Spawn(UWorld* World, const FString& Key, const FAshPlacement& P)
{
	if (!World || !Records()) return;
	TArray<TWeakObjectPtr<AActor>> Out;
	FString X, Y;
	const bool bOutdoors = P.Cell.Split(TEXT(","), &X, &Y) && X.IsNumeric() && Y.IsNumeric();
	if (bOutdoors ? !IsExteriorUrl(World) : !InteriorName(World).Equals(P.Cell, ESearchCase::IgnoreCase)) return;
	AAshWorldStreamer* Streamer = nullptr;
	if (bOutdoors)
	{
		TActorIterator<AAshWorldStreamer> It(World);
		Streamer = It ? *It : nullptr;
		if (!Streamer || !Streamer->Adopt(FIntPoint(FCString::Atoi(*X), FCString::Atoi(*Y)), {})) return;  // not loaded: built later
	}
	TGuardValue<bool> Guard(GPlacingExtras, true);
	PlaceRefs(World, CellsOne(P), P.Origin, Out);
	if (Streamer) Streamer->Adopt(FIntPoint(FCString::Atoi(*X), FCString::Atoi(*Y)), Out);
}

void FAshCellBuilder::BuildAgain(UWorld* World, const FString& CellName, int32 RefNum)
{
	const ash::esm::WorldDatabase* Db = Records();
	if (!World || !Db) return;
	FString X, Y;
	const bool bOutdoors = IsExteriorUrl(World) && CellName.Split(TEXT(","), &X, &Y) && X.IsNumeric() && Y.IsNumeric();
	const FIntPoint Grid(FCString::Atoi(*X), FCString::Atoi(*Y));
	const ash::esm::MergedCell* Cell = bOutdoors ? Db->findExterior(Grid.X, Grid.Y) : Db->findInterior(TCHAR_TO_UTF8(*CellName));
	if (!Cell) return;
	TActorIterator<AAshWorldStreamer> Streamer(World);
	if (bOutdoors ? !Streamer || !Streamer->Adopt(Grid, {}) : !InteriorName(World).Equals(CellName, ESearchCase::IgnoreCase)) return;  // built later
	ash::esm::MergedCell One;
	One.header = Cell->header;
	for (const ash::esm::PlacedRef& P : Cell->refs)
		if (int32(P.ref.refNum) == RefNum) One.refs.push_back(P);
	TArray<TWeakObjectPtr<AActor>> Out;
	PlaceRefs(World, One, CellName, Out);
	if (bOutdoors) Streamer->Adopt(Grid, Out);
}

void FAshCellBuilder::OpenMap(const UObject* Context, const FString& Map)
{
	if (AshFilm::Playing())  // a script may send the player away in the step that starts a film
	{
		AshFilm::Then([Weak = TWeakObjectPtr<const UObject>(Context), Map]() { if (Weak.IsValid()) OpenMap(Weak.Get(), Map); });
		return;
	}
	FString Path = Map, Options;
	Map.Split(TEXT("?"), &Path, &Options);
	UGameplayStatics::OpenLevel(Context, FName(*Path), true, Options);
}

FString FAshCellBuilder::CurrentMap(const UWorld* World)
{
	const FString Cell = UrlCell(World);
	return !Cell.IsEmpty() ? InteriorMap(Cell) : IsExteriorUrl(World) ? ExteriorMap() : UGameplayStatics::GetCurrentLevelName(World);
}

FString FAshCellBuilder::ExteriorMap() { return TEXT("/Engine/Maps/Entry?AshWorld"); }

bool FAshCellBuilder::IsExteriorUrl(const UWorld* World) { return World && World->URL.HasOption(TEXT("AshWorld")); }

bool FAshCellBuilder::ArrivalInto(const FString& Cell, FTransform& Out)
{
	const ash::esm::WorldDatabase* Db = Records();
	if (!Db) return false;
	const std::string Name = ash::esm::toLowerAscii(TCHAR_TO_UTF8(*Cell));
	auto FindArrival = [&](const ash::esm::MergedCell& C) {
		for (const auto& P : C.refs)
			if (P.ref.door && ash::esm::toLowerAscii(P.ref.door->cell) == Name)
				if (const ash::esm::BaseObject* B = Db->findBase(P.ref.baseId); B && B->type == ash::esm::BaseType::Door &&
					ash::esm::toLowerAscii(B->model).rfind("marker_", 0) != 0)
				{
					Out = DoorArrival(*P.ref.door);
					return true;
				}
		return false;
	};
	for (const auto& [K, C] : Db->exteriors()) if (FindArrival(C)) return true;
	for (const auto& [K, C] : Db->interiors()) if (FindArrival(C)) return true;
	return false;
}

static float CellsCave(const ash::esm::WorldDatabase& Db, const ash::esm::MergedCell& Cell);

void FAshCellBuilder::BuildFromUrl(UWorld* World)
{
	AshLook::SetCave(0.f);
	if (UGameInstance* GI = World ? World->GetGameInstance() : nullptr; GI && GI->GetSubsystem<UAshReferenceState>()) AshRefill::Sweep(GI);
	if (IsExteriorUrl(World)) { BuildExteriorWorld(World); return; }
	const FString Wanted = UrlCell(World);
	const ash::esm::WorldDatabase* Db = Records();
	if (Wanted.IsEmpty() || !World->IsGameWorld() || !Db || !UAshAssetSubsystem::Get(World)) return;
	const double T0 = FPlatformTime::Seconds();
	const ash::esm::MergedCell* Cell = CellsRoom(World);
	if (!Cell)
	{
		UE_LOG(LogAshCells, Error, TEXT("No interior cell '%s'"), *Wanted);
		return;
	}
	if (!HasOwnSky(*Cell)) AshLook::SetCave(CellsCave(*Db, *Cell));
	if (HasOwnSky(*Cell)) BuildRoomSky(World, *Cell);
	else BuildInteriorEnvironment(World, *Cell);
	BuildRoomWater(World, *Cell);
	TArray<TWeakObjectPtr<AActor>> Spawned;  // live as long as the level does
	SAshLoadingScreen::Begin(1);
	PlaceRefs(World, *Cell, CellsFromUtf8(Cell->header.name), Spawned);
	SAshLoadingScreen::NextPart();
	PlaceExtras(World, CellsFromUtf8(Cell->header.name), Spawned);
	if (UAshAssetSubsystem* Own = UAshAssetSubsystem::Get(World); Own && Own->HasPacks()) Own->FinishPackTextures(nullptr, 6.0);

	// Start where a load door into this cell puts the player. Doors only: markers such as PrisonMarker also carry a
	// destination, and the census office one points outside its rooms.
	const std::string Name = ash::esm::toLowerAscii(Cell->header.name);
	FTransform Start = FTransform::Identity;
	ArrivalInto(CellsFromUtf8(Cell->header.name), Start);
	// A new game starts below deck on the prison ship, about a metre in front of Jiub, facing him (I).
	if (Name == "imperial prison ship")
		for (const ash::esm::PlacedRef& P : Cell->refs)
			if (ash::esm::toLowerAscii(P.ref.baseId) == "chargen name")
			{
				const float Th = P.ref.rot[2];
				ash::esm::DoorDestination D;
				D.pos = {P.ref.pos[0] + 100.f * FMath::Sin(Th), P.ref.pos[1] + 100.f * FMath::Cos(Th), P.ref.pos[2]};
				D.rot = {0.f, 0.f, Th + PI};
				Start = DoorArrival(D);
				break;
			}
	// On the floor, not a metre over the stored point: under a low ceiling the pawn was pushed out of the room and fell for ever.
	FHitResult Floor;
	if (const FVector Point = Start.GetLocation() - FVector(0, 0, 100); World->LineTraceSingleByChannel(Floor, Point + FVector(0, 0, 60), Point - FVector(0, 0, 300), ECC_Pawn))
		Start.SetLocation(Floor.ImpactPoint + FVector(0, 0, 93));
	// The empty map may bring a player start of its own; the game would pick between the two at random.
	for (TActorIterator<APlayerStart> It(World); It; ++It) It->Destroy();
	SpawnAt(World, APlayerStart::StaticClass(), Start);
	UE_LOG(LogAshCells, Display, TEXT("Built interior '%s': %d actors, %.2f s"), *CellsFromUtf8(Cell->header.name), Spawned.Num(),
		FPlatformTime::Seconds() - T0);
}

// Whether a room is a cave: most of the pieces it is built of come from the cave kits ("In_moldcave_10.nif"). Not tombs, shrines or ruins that have a hole in
// the wall. How many lamps it has says how dark it may be.
static float CellsCave(const ash::esm::WorldDatabase& Db, const ash::esm::MergedCell& Cell)
{
	int32 Pieces = 0, Caves = 0, Lamps = 0;
	for (const ash::esm::PlacedRef& P : Cell.refs)
	{
		const ash::esm::BaseObject* B = Db.findBase(P.ref.baseId);
		if (!B) continue;
		if (B->type == ash::esm::BaseType::Light && B->light && B->light->radius > 60) ++Lamps;
		if (B->type != ash::esm::BaseType::Static || B->model.empty()) continue;
		std::string Model = ash::esm::toLowerAscii(B->model);
		if (const size_t Cut = Model.find_last_of("\\/"); Cut != std::string::npos) Model.erase(0, Cut + 1);
		if (Model.rfind("in_", 0) != 0 || Model.find("rock") != std::string::npos || Model.find("boulder") != std::string::npos) continue;  // (loose rocks lie in ruins as well)
		++Pieces;
		Caves += Model.find("cave") != std::string::npos;
	}
	const float How = Pieces >= 4 && Caves * 2 > Pieces ? FMath::GetMappedRangeValueClamped(FVector2f(1.f, 11.f), FVector2f(0.4f, 1.f), float(Lamps)) : 0.f;
	UE_LOG(LogAshCells, Display, TEXT("%s: %d of %d pieces are cave, %d lamps: %.2f of a cave's dark"), *CellsFromUtf8(Cell.header.name), Caves, Pieces, Lamps, How);
	return How;
}

void FAshCellBuilder::BuildInteriorEnvironment(UWorld* World, const ash::esm::MergedCell& Cell)
{
	// The importer's numbers and reasons (docs/importer.md "Lights and environment", spec/esm.md CELL AMBI).
	const ash::esm::Cell& Header = Cell.header;
	auto Colour = [](uint32 V) { return FLinearColor(FColor(uint8(V & 0xff), uint8((V >> 8) & 0xff), uint8((V >> 16) & 0xff))); };
	FLinearColor Ambient(0.05f, 0.05f, 0.05f), Sunlight(0.f, 0.f, 0.f), Fog(0.1f, 0.1f, 0.1f);
	float FogDensity = 0.f;
	if (Header.ambient)
	{
		Ambient = Colour(Header.ambient->ambient);
		Sunlight = Colour(Header.ambient->sunlight);
		Fog = Colour(Header.ambient->fog);
		FogDensity = Header.ambient->fogDensity;
	}
	// Readability floor (remaster rule): caves and tombs store ambients near black once converted.
	if (Ambient.GetLuminance() * kCellsAmbientScale < kCellsMinAmbient)
	{
		const FLinearColor Base = Ambient.GetLuminance() > 1e-5f ? Ambient : FLinearColor(1.f, 1.f, 1.f);
		Ambient = Base * (kCellsMinAmbient / (Base.GetLuminance() * kCellsAmbientScale));
		Ambient.A = 1.f;
	}

	// Ambient: a sky light adding the cell's ambient colour evenly from every direction. A cube made at run time is
	// captured as black, so the engine's flat grey cube is tinted instead; kCellsGreyGain makes up for its grey, matched
	// by eye and by average brightness against the importer's baked cube.
	float GreyGain = kCellsGreyGain;
	FParse::Value(FCommandLine::Get(), TEXT("AshGain="), GreyGain);
	const float Peak = FMath::Max3(Ambient.R, Ambient.G, Ambient.B);
	ASkyLight* Sky = World->SpawnActorDeferred<ASkyLight>(ASkyLight::StaticClass(), FTransform::Identity);
	USkyLightComponent* SC = Sky->GetLightComponent();
	SC->SetMobility(EComponentMobility::Movable);
	SC->bRealTimeCapture = false;
	SC->SourceType = ESkyLightSourceType::SLS_SpecifiedCubemap;
	SC->bLowerHemisphereIsBlack = false;
	SC->Cubemap = LoadObject<UTextureCube>(nullptr, TEXT("/Engine/EngineResources/GrayTextureCube.GrayTextureCube"));
	SC->LightColor = (Ambient * (1.f / Peak)).ToFColor(/*bSRGB*/ true);
	SC->Intensity = kCellsAmbientScale * Peak * GreyGain;
	Sky->FinishSpawning(FTransform::Identity);
	SC->RecaptureSky();

	// "Sunlight": the original lights interiors with an unshadowed directional light of this colour (I).
	ULightComponent* RoomSun = nullptr;
	if (Sunlight.GetLuminance() > 0.001f)
	{
		ADirectionalLight* Sun = Cast<ADirectionalLight>(SpawnAt(World, ADirectionalLight::StaticClass(), FTransform(FRotator(-60.f, 45.f, 0.f))));
		ULightComponent* L = RoomSun = Sun->GetLightComponent();
		L->SetMobility(EComponentMobility::Movable);
		L->SetLightColor(Sunlight);
		L->SetIntensity(kCellsSunlightLux);
		L->SetCastShadows(false);
	}
	if (FogDensity > 0.f)
	{
		AExponentialHeightFog* F = Cast<AExponentialHeightFog>(SpawnAt(World, AExponentialHeightFog::StaticClass(), FTransform::Identity));
		F->GetComponent()->SetFogInscatteringColor(Fog);
		F->GetComponent()->SetFogDensity(0.002f * FogDensity);
		F->GetComponent()->SetFogHeightFalloff(0.001f);
	}
	// Fixed exposure: auto-exposure brightened dark rooms until they looked washed out.
	APostProcessVolume* PP = Cast<APostProcessVolume>(SpawnAt(World, APostProcessVolume::StaticClass(), FTransform::Identity));
	PP->bUnbound = true;
	FPostProcessSettings& P = PP->Settings;
	P.bOverride_AutoExposureMethod = true;
	P.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
	P.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	P.AutoExposureApplyPhysicalCameraExposure = false;
	P.bOverride_AutoExposureBias = true;
	P.AutoExposureBias = kCellsExposureBias;
	// The look in force, now and whenever it changes.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[Weak = TWeakObjectPtr<APostProcessVolume>(PP), Even = TWeakObjectPtr<USkyLightComponent>(SC), ClassicEven = SC->Intensity,
			RoomSun = TWeakObjectPtr<UDirectionalLightComponent>(Cast<UDirectionalLightComponent>(RoomSun)), Look = 0](float) mutable
		{
			if (!Weak.IsValid()) return false;
			if (Look == AshLook::Version()) return true;
			Look = AshLook::Version();
			AshLook::DressRoom(Even.Get(), ClassicEven, RoomSun.Get(), kCellsSunlightLux, Weak->Settings, kCellsExposureBias);
			return true;
		}));
}

void FAshCellBuilder::BuildRoomWater(UWorld* World, const ash::esm::MergedCell& Cell)
{
	const ash::esm::Cell& Header = Cell.header;
	// Water (flag 0x2): a plane over the area the references cover, 20 m margin. Tagged "AshWater": the asset
	// subsystem gives it the water material, and the player swims below it.
	if ((Header.flags & 0x2) && Header.waterHeight && !Cell.refs.empty())
	{
		FBox2D Area(ForceInit);
		for (const ash::esm::PlacedRef& R : Cell.refs)
		{
			const FVector At = AshConvert::Position(R.ref.pos, kCellsUnitScale);
			Area += FVector2D(At.X, At.Y);
		}
		Area = Area.ExpandBy(1500.f * kCellsUnitScale);
		FVector Centre(Area.GetCenter().X, Area.GetCenter().Y, *Header.waterHeight * kCellsUnitScale);
		if (const UGameInstance* GI = World->GetGameInstance())
			if (const UAshReferenceState* State = GI->GetSubsystem<UAshReferenceState>())
				if (const float* Level = State->Water.Find(CellsFromUtf8(Header.name))) Centre.Z = *Level;
		if (UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")))
		{
			AStaticMeshActor* W = SpawnMesh(World, FTransform(FQuat::Identity, Centre, FVector(Area.GetSize().X / 100.0, Area.GetSize().Y / 100.0, 1.0)), Plane);
			W->SetActorEnableCollision(false);
			W->GetStaticMeshComponent()->SetCastShadow(false);
			W->Tags.Add(TEXT("AshWater"));
		}
	}
}

void FAshCellBuilder::PlaceRefs(UWorld* World, const ash::esm::MergedCell& Cell, const FString& CellName, TArray<TWeakObjectPtr<AActor>>& Out)
{
	FProgress All;
	PlaceSome(World, Cell, CellName, All, DBL_MAX, Out);
}

bool FAshCellBuilder::PlaceSome(UWorld* World, const ash::esm::MergedCell& Cell, const FString& CellName, FProgress& At, double Until, TArray<TWeakObjectPtr<AActor>>& Out)
{
	using ash::esm::BaseType;
	const ash::esm::WorldDatabase& Db = *Records();
	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(World);
	const int32 Count = int32(Cell.refs.size());
	while (!At.bPeople && At.Next < Count)
	{
		if (FPlatformTime::Seconds() >= Until) return false;
		const ash::esm::PlacedRef& P = Cell.refs[size_t(At.Next++)];
		SAshLoadingScreen::Part(0.9f * At.Next / Count);  // the people come after the things
		ash::esm::CellRef Ref = P.ref;
		const ash::esm::BaseObject* Base = Db.findBase(Ref.baseId);
		if (!Base) { ++GCellStats.Skipped; continue; }
		// A placed levelled list is rolled for the player's level, and stays what it came up with.
		if (Base->type == BaseType::LeveledItem || Base->type == BaseType::LeveledCreature)
		{
			Base = CellsRolled(World, Db, CellName, int32(Ref.refNum), *Base);
			if (!Base) { ++GCellStats.Skipped; continue; }
			Ref.baseId = Base->id;
		}
		if (CellsGone(World, CellName, Ref)) continue;
		// Actors are spawned after the cell's scenery (below), so they have ground to stand on. Body parts and unknown
		// types place nothing.
		if (Base->type == BaseType::Npc || Base->type == BaseType::Creature || Base->type == BaseType::LeveledCreature) continue;
		if (Base->type == BaseType::BodyPart || Base->type == BaseType::Unknown)
		{
			++GCellStats.Skipped;
			continue;
		}
		const FTransform T(AshConvert::Rotation(ash::esm::refRotationMatrix(Ref.rot)), AshConvert::Position(Ref.pos, kCellsUnitScale), FVector(Ref.scale));
		// Logic markers (door, travel, north, prison...) use marker_*.nif: data for gameplay, not scenery.
		if (ash::esm::toLowerAscii(Base->model).rfind("marker_", 0) == 0) { ++GCellStats.Skipped; continue; }

		AActor* Seen = nullptr;  // what is seen of it
		if (!Base->model.empty())
		{
			const FAshRuntimeMesh& M = Assets->StaticMesh(Base->model);
			if (M.Mesh)
			{
				const bool bSwing = Base->type == BaseType::Door && !Ref.door;
				// Levers, gears and the like come in pieces that move; not what is picked up or opened.
				const FAshMovingModel* Moving = (Base->type == BaseType::Activator || Base->type == BaseType::Static) && !M.bEditorOnly ? Assets->Moving(Base->model) : nullptr;
				// What has the bones of a person is a figure, not a machine in pieces.
				const bool bFigure = Base->type == BaseType::Activator && UAshFigureComponent::Is(World, Base->model);
				const bool bTurns = M.bNight || M.bPicked;
				if (bFigure || bTurns) Moving = nullptr;
				AStaticMeshActor* A = SpawnMesh(World, T, Moving ? Moving->Pieces[0].Seen : M.Mesh.Get(), bSwing);
				Seen = A;
				if (Moving) A->GetStaticMeshComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				if (M.bEditorOnly) A->SetActorHiddenInGame(true);
				// The flame is inside the lamp. Its case kept nearly all the light in when one stood near, and from afar, where such small shadows are
				// left out, the doorway under it shone (the owner, 30 December).
				if (Base->type == BaseType::Light && A->GetStaticMeshComponent()) A->GetStaticMeshComponent()->SetCastShadow(false);
				AddReference(A, Ref, *Base, CellName);
				// After the reference: in a cell built during play a door looks up its remembered lock and swing at once.
				if (Base->type == BaseType::Door) AddDoor(A, Db, Ref, *Base);
				if (bTurns) UAshTurningComponent::Dress(A, Base->model, M.bNight, M.bPicked);
				if (Moving) UAshMovingComponent::Dress(A, *Moving);
				else if (bFigure) UAshFigureComponent::Dress(A, Base->model);
				Out.Add(A);
				++GCellStats.Statics;
			}
			else
				++GCellStats.Skipped;
		}

		if (Base->type == BaseType::Light && Base->light && !(Base->light->flags & kCellsLightNegative))
		{
			const auto& LD = *Base->light;
			// It hangs where the flame is, about the same point as the lamp itself, so that whatever moves the one moves the other alike.
			AActor* Light = SpawnAt(World, AActor::StaticClass(), FTransform::Identity);
			USceneComponent* Foot = NewObject<USceneComponent>(Light, TEXT("Root"));
			Foot->SetMobility(EComponentMobility::Movable);
			Light->SetRootComponent(Foot);
			Foot->RegisterComponent();
			Light->SetActorTransform(T);
			UPointLightComponent* C = NewObject<UPointLightComponent>(Light, TEXT("Light"));
			C->SetMobility(EComponentMobility::Movable);
			C->SetupAttachment(Foot);
			if (!Base->model.empty()) C->SetRelativeLocation(Assets->StaticMesh(Base->model).LightAt);
			// A light with nothing to be seen of it lights, and is not mirrored: still water showed its source, a small blue ball (the owner, 2 January 2027).
			else C->SetSpecularScale(0.f);
			C->SetLightColor(FColor(LD.r, LD.g, LD.b));
			// Outdoors the lanterns reach a little further than the originals (I); twice as far was too much (D119).
			const bool bOpenAir = IsUnderSky(World);
			C->SetAttenuationRadius(FMath::Max(1, LD.radius) * kCellsUnitScale * Ref.scale * (bOpenAir ? AshLook::LampReach() : 1.f));
			// Gentle falloff across the radius, like the original lights (I), instead of inverse-square.
			C->bUseInverseSquaredFalloff = false;
			C->SetLightFalloffExponent(kCellsLightFalloff);
			C->SetIntensityUnits(ELightUnits::Unitless);
			C->SetVisibility(!(LD.flags & kCellsLightOffByDefault));
			CellsFlicker(C, LD.flags, kCellsLightBrightness * (bOpenAir ? 2.f : 1.f), bOpenAir);
			if (!Base->sound.empty() && !(LD.flags & kCellsLightOffByDefault)) AddLoopSound(Light, Db, Base->sound);
			Light->AddInstanceComponent(C);
			C->RegisterComponent();
			AddReference(Light, Ref, *Base, CellName);
			if (Seen) Light->AttachToActor(Seen, FAttachmentTransformRules::KeepWorldTransform);  // who carries the lantern about carries its light (the owner, 1 January 2027)
			Out.Add(Light);
			++GCellStats.Lights;
		}
	}
	if (!At.bPeople) { At.bPeople = true; At.Next = 0; }
	while (At.Next < Count)
	{
		if (FPlatformTime::Seconds() >= Until) return false;
		const ash::esm::PlacedRef& P = Cell.refs[size_t(At.Next++)];
		ash::esm::CellRef Ref = P.ref;
		const ash::esm::BaseObject* Base = Db.findBase(Ref.baseId);
		if (!Base || (Base->type != BaseType::Npc && Base->type != BaseType::Creature && Base->type != BaseType::LeveledCreature)) continue;
		if (Base->type == BaseType::LeveledCreature)
		{
			Base = CellsRolled(World, Db, CellName, int32(Ref.refNum), *Base);
			if (!Base) continue;  // nothing this time
			Ref.baseId = Base->id;
		}
		if (CellsGone(World, CellName, Ref)) continue;
		if (!GPlacingExtras && CellsCleared(World, CellName, Ref)) continue;
		if (AActor* A = AshSpawnActor(World, Ref, *Base, Cell.header, CellName))
		{
			Out.Add(A);
			++GCellStats.Actors;
		}
		else
			++GCellStats.Skipped;
	}
	return true;
}

// Ash.SweepCells: build every interior in turn and report what is wrong with it (docs/testing.md): meshes that fail to
// load, and people placed with no floor under them. Run it in a map that names no real cell. The people are judged at
// their recorded positions, so flying creatures are left out.
static FAutoConsoleCommandWithWorld GAshSweepCellsCmd(TEXT("Ash.SweepCells"), TEXT("Ash.SweepCells: check every interior, then log totals"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		const ash::esm::WorldDatabase* Db = FAshCellBuilder::Records();
		UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(World);
		if (!Db || !Assets) return;
		struct FSweep
		{
			TArray<const ash::esm::MergedCell*> Cells;
			TArray<TWeakObjectPtr<AActor>> Spawned;
			int32 Next = 0, Wait = 0, Floating = 0, BadCells = 0, FailedBefore = 0;
		};
		TSharedRef<FSweep> S = MakeShared<FSweep>();
		for (const auto& [Key, Cell] : Db->interiors()) S->Cells.Add(&Cell);
		const TWeakObjectPtr<UWorld> Where(World);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([S, Where, Db, Assets](float)
		{
			UWorld* W = Where.Get();
			if (!W) return false;
			if (S->Spawned.IsEmpty())
			{
				if (S->Next >= S->Cells.Num())
				{
					UE_LOG(LogAshCells, Display, TEXT("Sweep done: %d interiors, %d people without a floor, %d cells with failed meshes"),
						S->Cells.Num(), S->Floating, S->BadCells);
					return false;
				}
				S->FailedBefore = Assets->GetStats().FailedMeshes;
				FAshCellBuilder::SweepBuild(W, *S->Cells[S->Next], S->Spawned);
				S->Wait = 2;  // the physics scene takes the new bodies on its next step
				if (S->Spawned.IsEmpty()) ++S->Next;
				return true;
			}
			if (--S->Wait > 0) return true;
			const ash::esm::MergedCell& Cell = *S->Cells[S->Next];
			const FString Name = CellsFromUtf8(Cell.header.name);
			if (Assets->GetStats().FailedMeshes > S->FailedBefore)
			{
				++S->BadCells;
				UE_LOG(LogAshCells, Warning, TEXT("Sweep: failed meshes in '%s'"), *Name);
			}
			FCollisionQueryParams Params(SCENE_QUERY_STAT(AshSweep), true);
			for (const TWeakObjectPtr<AActor>& A : S->Spawned)
				if (A.IsValid() && A->FindComponentByClass<UAshCombatComponent>()) Params.AddIgnoredActor(A.Get());
			for (const auto& P : Cell.refs)
			{
				const ash::esm::BaseObject* B = Db->findBase(P.ref.baseId);
				if (!B || B->type != ash::esm::BaseType::Npc) continue;
				const FVector At = AshConvert::Position(P.ref.pos, kCellsUnitScale);
				FHitResult Hit;
				if (W->LineTraceSingleByChannel(Hit, At + FVector(0, 0, 60), At - FVector(0, 0, 150), ECC_Visibility, Params)) continue;
				++S->Floating;
				// Spawning looks much further down (AshSpawnActor): say where they end up.
				const bool bBelow = W->LineTraceSingleByChannel(Hit, At + FVector(0, 0, 132), At - FVector(0, 0, 1320), ECC_Visibility, Params);
				UE_LOG(LogAshCells, Warning, TEXT("Sweep: no floor under %s in '%s' (at %s; floor %.0f cm below)"), UTF8_TO_TCHAR(B->id.c_str()), *Name,
					*At.ToCompactString(), bBelow ? float(At.Z - Hit.ImpactPoint.Z) : -1.f);
			}
			for (const TWeakObjectPtr<AActor>& A : S->Spawned)
				if (A.IsValid()) A->Destroy();
			S->Spawned.Reset();
			++S->Next;
			return true;
		}));
	}));
