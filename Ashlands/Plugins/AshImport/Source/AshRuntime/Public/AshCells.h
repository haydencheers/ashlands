// The cell builder (docs/architecture.md §6 step 4): cells spawned from the records as they stream in, instead of
// the importer's pre-built levels. Every mesh, texture and terrain tile comes from UAshAssetSubsystem, built from
// the player's files. The importer's PlaceCellRefs is the reference for what each record becomes; this file keeps
// the same rules (docs/importer.md "Cells").
#pragma once

#include "CoreMinimal.h"

#include <string>

class AActor;
class UWorld;
namespace ash::esm { struct MergedCell; struct CellRef; struct BaseObject; struct DoorDestination; class WorldDatabase; }
namespace ash::world { class LandEdges; class MadeLand; }
namespace ash::esm { struct Land; }

struct ASHRUNTIME_API FAshCellBuilder
{
	// The record database the game loaded (null before the scripts subsystem has started).
	static const ash::esm::WorldDatabase* Records();

	// Terrain and references of exterior cell (X, Y), spawned into World's persistent level. Out receives every actor
	// spawned, so the caller can destroy them when the cell unloads. Where the data has neither land nor a CELL record: sea floor.
	static bool BuildExterior(UWorld* World, int32 X, int32 Y, TArray<TWeakObjectPtr<AActor>>& Out);
	// The same a piece at a time: goes on from where it was until the clock says Until (or the end). True when all is there.
	struct FProgress { bool bLand = false, bPeople = false; int32 Next = 0; double Seconds = 0; };
	static bool ContinueExterior(UWorld* World, int32 X, int32 Y, FProgress& At, double Until, TArray<TWeakObjectPtr<AActor>>& Out);
	static bool ExteriorExists(int32 X, int32 Y);
	static const ash::world::LandEdges& Edges();  // where a plugin's land is cut off, and what lies beyond
	static const ash::world::MadeLand& Made();    // the ground there
	static const ash::esm::Land* Ground(int32 X, int32 Y);  // of the data or made up; null: there is none

	// A runtime interior is an empty engine map filled from the cell's records: "/Engine/Maps/Entry?AshCell=<name>".
	static FString InteriorMap(const FString& CellName);
	// The runtime exterior is the same empty map with "?AshWorld": sky, sea, distant land and the streamer (AshExterior.cpp).
	static FString ExteriorMap();
	static bool IsExteriorUrl(const UWorld* World);
	// Whether the sky is overhead: outdoors, and the five districts of Mournhold, which are rooms in the data but are marked to behave
	// like the outdoors (flag 0x80). Weather, daylight and lamps ask this; places, doors, maps and saves go by the room's name.
	static bool IsUnderSky(const UWorld* World);
	static bool HasOwnSky(const ash::esm::MergedCell& Cell);
	// Fills World if its URL names a cell: references, ambient light, fog, water and the player start.
	static void BuildFromUrl(UWorld* World);
	// The cell the world was built from (file-safe name), or empty.
	static FString UrlCell(const UWorld* World);
	// The interior's own name (as in the records), or empty outdoors.
	static FString InteriorName(const UWorld* World);
	// OpenLevel for a map that may carry "?options".
	// The cell label of a point: the loaded interior's name, or the outdoor cell "x,y" (original units).
	static FString CellLabel(const UWorld* World, const FVector& At, bool bOutdoors);
	// Show a placement now if the cell it is in is loaded.
	static void Spawn(UWorld* World, const FString& Key, const struct FAshPlacement& P);
	// One placed thing of a loaded cell anew: a creature list whose last creature has died and gone (AshRefill).
	static void BuildAgain(UWorld* World, const FString& CellName, int32 RefNum);
	static void OpenMap(const UObject* Context, const FString& Map);
	// What to open to start the current place again.
	static FString CurrentMap(const UWorld* World);

	// The pawn location and facing for a door's destination (the importer's DoorArrival).
	static FTransform DoorArrival(const ash::esm::DoorDestination& D);
	// Where the first door into a room puts one; false when none leads there.
	static bool ArrivalInto(const FString& Cell, FTransform& Out);

	struct FStats { int32 Cells = 0, Statics = 0, Lights = 0, Doors = 0, Skipped = 0, Actors = 0; double Seconds = 0; };
	static const FStats& GetStats();
	// Ash.SweepCells: a cell's references alone, without its environment or anything scripts added.
	static void SweepBuild(UWorld* World, const ash::esm::MergedCell& Cell, TArray<TWeakObjectPtr<AActor>>& Out);

private:
	static void PlaceRefs(UWorld* World, const ash::esm::MergedCell& Cell, const FString& CellName, TArray<TWeakObjectPtr<AActor>>& Out);
	static bool PlaceSome(UWorld* World, const ash::esm::MergedCell& Cell, const FString& CellName, FProgress& At, double Until, TArray<TWeakObjectPtr<AActor>>& Out);
	static void BuildExteriorWorld(UWorld* World);
	static void BuildRoomSky(UWorld* World, const ash::esm::MergedCell& Cell);  // AshExterior.cpp
	// What scripts moved into or made in a cell.
	static void PlaceExtras(UWorld* World, const FString& CellName, TArray<TWeakObjectPtr<AActor>>& Out);
	static void BuildInteriorEnvironment(UWorld* World, const ash::esm::MergedCell& Cell);
	static void BuildRoomWater(UWorld* World, const ash::esm::MergedCell& Cell);
};
