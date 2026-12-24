#include "AshCells.h"

#include "AshActors.h"

#include "AshAssets.h"
#include "AshDoors.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "AshUnits.h"
#include "AshVoice.h"

#include "Components/AudioComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/PointLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundWave.h"

#include "ash/esm/WorldDatabase.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshCells, Log, All);

namespace
{
FString CellsFromUtf8(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
constexpr float kCellsUnitScale = AshConvert::DefaultUnitScale;

// Light flag bits (LHDT, spec/esm.md §4.2), as the importer reads them.
constexpr uint32 kCellsLightNegative = 0x0004;
constexpr uint32 kCellsLightOffByDefault = 0x0020;
// The importer's light settings (FAshImportSettings defaults, tuned visually, docs/importer.md).
constexpr float kCellsLightBrightness = 1.5f;
constexpr float kCellsLightFalloff = 2.f;

FAshCellBuilder::FStats GCellStats;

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

USoundBase* CellsSound(const ash::esm::WorldDatabase& Db, const std::string& Id)
{
	if (Id.empty()) return nullptr;
	const ash::esm::SoundData* S = Db.findSound(Id);
	return S ? AshSoundAsset(CellsFromUtf8(S->file)) : nullptr;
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
	if (!bMovable) C->SetMobility(EComponentMobility::Static);
	return A;
}

void AddReference(AActor* A, const ash::esm::CellRef& Ref, const ash::esm::BaseObject& Base, const FString& CellName)
{
	// The importer's rule: plain statics carry no reference unless scripted or persistent.
	if (Base.type == ash::esm::BaseType::Static && Base.script.empty() && !Ref.persistent) return;
	UAshReferenceComponent* C = NewObject<UAshReferenceComponent>(A, TEXT("Reference"));
	C->BaseId = FName(*CellsFromUtf8(ash::esm::toLowerAscii(Ref.baseId)));
	if (!Base.script.empty()) C->Script = FName(*CellsFromUtf8(ash::esm::toLowerAscii(Base.script)));
	C->Cell = CellName;
	C->RefNum = int32(Ref.refNum);
	C->bPersistent = Ref.persistent;
	A->AddInstanceComponent(C);
	C->RegisterComponent();
}

void AddLoopSound(AActor* A, const ash::esm::WorldDatabase& Db, const std::string& SoundId)
{
	const ash::esm::SoundData* SD = Db.findSound(SoundId);
	USoundWave* Wave = SD ? Cast<USoundWave>(AshSoundAsset(CellsFromUtf8(SD->file))) : nullptr;
	if (!Wave) return;
	Wave->bLooping = true;  // light sounds are only used as loops (fire, lava, Dwemer machinery)
	UAudioComponent* C = NewObject<UAudioComponent>(A, TEXT("LoopSound"));
	C->SetupAttachment(A->GetRootComponent());
	C->SetSound(Wave);
	C->VolumeMultiplier = SD->volume / 255.f;
	C->bAutoActivate = true;
	// The importer's guess (I): full volume within min x 50 cm, silent at max x 100 cm, clamped to 5-50 m; ranges of
	// 0 use the actor attenuation (2 m, 25 m).
	C->bOverrideAttenuation = true;
	FSoundAttenuationSettings& Att = C->AttenuationOverrides;
	Att.bAttenuate = true;
	Att.bSpatialize = true;
	Att.AttenuationShape = EAttenuationShape::Sphere;
	if (SD->maxRange > 0)
	{
		const float Inner = SD->minRange * 50.f;
		const float Outer = FMath::Clamp(SD->maxRange * 100.f, 500.f, 5000.f);
		Att.AttenuationShapeExtents = FVector(Inner, 0.f, 0.f);
		Att.FalloffDistance = FMath::Max(Outer - Inner, 100.f);
	}
	else
	{
		Att.AttenuationShapeExtents = FVector(200.f, 0.f, 0.f);
		Att.FalloffDistance = 2300.f;
	}
	A->AddInstanceComponent(C);
	C->RegisterComponent();
}

void AddDoor(AActor* A, const ash::esm::WorldDatabase& Db, const ash::esm::CellRef& Ref, const ash::esm::BaseObject& Base)
{
	UAshDoorComponent* C = NewObject<UAshDoorComponent>(A, TEXT("Door"));
	C->LockLevel = FMath::Clamp(Ref.lockLevel.value_or(0), 0, 100);
	C->KeyId = CellsFromUtf8(Ref.key);
	C->TrapSpell = CellsFromUtf8(Ref.trap);
	if (C->LockLevel > 0)
	{
		C->LockedSound = CellsSound(Db, "LockedDoor");
		C->UnlockSound = CellsSound(Db, "Open Lock");
	}
	C->OpenSound = CellsSound(Db, Base.sound);
	C->CloseSound = CellsSound(Db, Base.closeSound);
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
			C->DestCellName = FString::Printf(TEXT("exterior %d,%d"), C->DestGrid.X, C->DestGrid.Y);
		}
		else
		{
			C->DestMap = TEXT("/Game/Morrowind/Maps/Interiors/") + CellsSafePath(CellsFromUtf8(D.cell));
			C->DestCellName = CellsFromUtf8(D.cell);
		}
	}
	A->AddInstanceComponent(C);
	C->RegisterComponent();
	++GCellStats.Doors;
}
}  // namespace

bool FAshCellBuilder::Enabled()
{
	static const bool bOn = FParse::Param(FCommandLine::Get(), TEXT("AshRuntimeCells"));
	return bOn;
}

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
	return Db && (Db->findLand(X, Y) || Db->findExterior(X, Y));
}

bool FAshCellBuilder::BuildExterior(UWorld* World, int32 X, int32 Y, TArray<TWeakObjectPtr<AActor>>& Out)
{
	const ash::esm::WorldDatabase* Db = Records();
	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(World);
	if (!Db || !Assets || !ExteriorExists(X, Y)) return false;
	const double T0 = FPlatformTime::Seconds();
	if (UStaticMesh* Terrain = Assets->TerrainCell(X, Y))
	{
		Out.Add(SpawnMesh(World, FTransform(UAshAssetSubsystem::TerrainOrigin(X, Y)), Terrain));
	}
	if (const ash::esm::MergedCell* Cell = Db->findExterior(X, Y))
		PlaceRefs(World, *Cell, FString::Printf(TEXT("%d,%d"), X, Y), Out);
	++GCellStats.Cells;
	const double Dt = FPlatformTime::Seconds() - T0;
	GCellStats.Seconds += Dt;
	UE_LOG(LogAshCells, Verbose, TEXT("Built cell %d,%d: %d actors, %.3f s"), X, Y, Out.Num(), Dt);
	return true;
}

void FAshCellBuilder::PlaceRefs(UWorld* World, const ash::esm::MergedCell& Cell, const FString& CellName, TArray<TWeakObjectPtr<AActor>>& Out)
{
	using ash::esm::BaseType;
	const ash::esm::WorldDatabase& Db = *Records();
	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(World);
	for (const ash::esm::PlacedRef& P : Cell.refs)
	{
		const ash::esm::CellRef& Ref = P.ref;
		const ash::esm::BaseObject* Base = Db.findBase(Ref.baseId);
		if (!Base) { ++GCellStats.Skipped; continue; }
		// Actors are spawned after the cell's scenery (below), so they have ground to stand on. Leveled items, body parts
		// and unknown types place nothing.
		if (Base->type == BaseType::Npc || Base->type == BaseType::Creature || Base->type == BaseType::LeveledCreature) continue;
		if (Base->type == BaseType::LeveledItem || Base->type == BaseType::BodyPart || Base->type == BaseType::Unknown)
		{
			++GCellStats.Skipped;
			continue;
		}
		const FTransform T(AshConvert::Rotation(ash::esm::refRotationMatrix(Ref.rot)), AshConvert::Position(Ref.pos, kCellsUnitScale), FVector(Ref.scale));
		// Logic markers (door, travel, north, prison...) use marker_*.nif: data for gameplay, not scenery.
		if (ash::esm::toLowerAscii(Base->model).rfind("marker_", 0) == 0) { ++GCellStats.Skipped; continue; }

		if (!Base->model.empty())
		{
			const FAshRuntimeMesh& M = Assets->StaticMesh(Base->model);
			if (M.Mesh)
			{
				const bool bSwing = Base->type == BaseType::Door && !Ref.door;
				AStaticMeshActor* A = SpawnMesh(World, T, M.Mesh, bSwing);
				if (M.bEditorOnly) A->SetActorHiddenInGame(true);
				if (Base->type == BaseType::Door) AddDoor(A, Db, Ref, *Base);
				AddReference(A, Ref, *Base, CellName);
				Out.Add(A);
				++GCellStats.Statics;
			}
			else
				++GCellStats.Skipped;
		}

		if (Base->type == BaseType::Light && Base->light && !(Base->light->flags & kCellsLightNegative))
		{
			const auto& LD = *Base->light;
			APointLight* Light = Cast<APointLight>(SpawnAt(World, APointLight::StaticClass(), FTransform(T.GetLocation())));
			UPointLightComponent* C = Cast<UPointLightComponent>(Light->GetLightComponent());
			C->SetMobility(EComponentMobility::Movable);
			C->SetLightColor(FColor(LD.r, LD.g, LD.b));
			C->SetAttenuationRadius(FMath::Max(1, LD.radius) * kCellsUnitScale * Ref.scale);
			// Gentle falloff across the radius, like the original lights (I), instead of inverse-square.
			C->bUseInverseSquaredFalloff = false;
			C->SetLightFalloffExponent(kCellsLightFalloff);
			C->SetIntensityUnits(ELightUnits::Unitless);
			C->SetIntensity(kCellsLightBrightness);
			C->SetCastShadows(false);
			C->SetVisibility(!(LD.flags & kCellsLightOffByDefault));
			if (!Base->sound.empty() && !(LD.flags & kCellsLightOffByDefault)) AddLoopSound(Light, Db, Base->sound);
			AddReference(Light, Ref, *Base, CellName);
			Out.Add(Light);
			++GCellStats.Lights;
		}
	}
	for (const ash::esm::PlacedRef& P : Cell.refs)
	{
		const ash::esm::BaseObject* Base = Db.findBase(P.ref.baseId);
		if (!Base || (Base->type != BaseType::Npc && Base->type != BaseType::Creature && Base->type != BaseType::LeveledCreature)) continue;
		if (AActor* A = AshSpawnActor(World, P.ref, *Base, Cell.header, CellName))
		{
			Out.Add(A);
			++GCellStats.Actors;
		}
		else
			++GCellStats.Skipped;
	}
}
