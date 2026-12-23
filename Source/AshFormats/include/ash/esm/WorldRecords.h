// Typed decoding of the records needed to import the game world. Spec: spec/esm.md §4-8.
#pragma once

#include "ash/Export.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "ash/esm/EsmFile.h"

namespace ash::esm {

// ---- Base objects (spec §4) -------------------------------------------------------------------

enum class BaseType : uint8_t {
    Static, Activator, Door, Light, Container, Misc, Weapon, Armor, Clothing, Book, Potion,
    Ingredient, Apparatus, Lockpick, Probe, RepairItem, Npc, Creature, LeveledCreature,
    LeveledItem, BodyPart, Unknown
};
ASH_API const char* baseTypeName(BaseType t);
// Maps a record tag to a placeable base type, or nullopt for non-placeable records.
ASH_API std::optional<BaseType> baseTypeForTag(FourCC tag);

struct LightData {  // LHDT
    float weight = 0;
    int32_t value = 0;
    int32_t time = 0;    // -1: infinite (I)
    int32_t radius = 0;
    uint8_t r = 0, g = 0, b = 0, a = 0;
    uint32_t flags = 0;
};

// Fields common to all placeable objects; type-specific stat blocks are decoded elsewhere.
struct BaseObject {
    BaseType type = BaseType::Unknown;
    FourCC tag = 0;
    uint32_t recordFlags = 0;
    std::string id;          // as stored (case preserved)
    std::string model;      // MODL, relative to meshes\ ; may be empty
    std::string name;       // FNAM display name
    std::string script;     // SCRI
    std::string icon;       // ITEX
    std::optional<LightData> light;
};
ASH_API bool decodeBaseObject(const Record& r, BaseObject& out);

// ---- CELL (spec §5) ---------------------------------------------------------------------------

constexpr float kCellSize = 8192.0f;  // spec §5.1, verified by test

struct DoorDestination {
    std::array<float, 3> pos{};
    std::array<float, 3> rot{};
    std::string cell;  // DNAM; empty = exterior destination
};

struct RawSubrecord {
    FourCC tag = 0;
    std::vector<uint8_t> bytes;
};

struct CellRef {
    uint32_t refNum = 0;          // FRMR
    std::string baseId;           // NAME
    bool persistent = false;      // appeared before NAM0 (I)
    float scale = 1.0f;           // XSCL
    std::array<float, 3> pos{};   // DATA
    std::array<float, 3> rot{};   // DATA, radians
    std::string owner;            // ANAM
    std::string ownerGlobal;      // BNAM
    std::string faction;          // CNAM
    int32_t factionRank = -1;     // INDX
    std::string soul;             // XSOL
    std::optional<float> charge;  // XCHG
    std::optional<int32_t> health;  // INTV
    std::optional<int32_t> count;   // NAM9
    std::optional<DoorDestination> door;  // DODT/DNAM
    std::optional<int32_t> lockLevel;     // FLTV
    std::string key;              // KNAM
    std::string trap;             // TNAM
    std::optional<uint8_t> unam;  // UNAM, 1 byte, meaning unknown (seen once)
    std::vector<RawSubrecord> unknown;  // tolerated, preserved (spec §5.2 ESP note)
};

struct CellAmbient {
    uint32_t ambient = 0, sunlight = 0, fog = 0;  // RGBA as stored
    float fogDensity = 0;
};

struct Cell {
    std::string name;
    uint32_t flags = 0;
    int32_t gridX = 0, gridY = 0;     // meaningful for exteriors only
    std::string region;               // RGNN
    std::optional<uint32_t> mapColor; // NAM5
    std::optional<float> waterHeight; // WHGT or INTV
    std::optional<CellAmbient> ambient;
    std::optional<uint32_t> temporaryRefCount;  // NAM0
    std::vector<CellRef> refs;

    bool isInterior() const { return (flags & 0x1) != 0; }
};
ASH_API bool decodeCell(const Record& r, Cell& out, EsmError& err);

// ---- LAND (spec §6) ---------------------------------------------------------------------------

constexpr int kLandVerts = 65;            // per side
constexpr float kLandVertexSpacing = 128.0f;  // world units between vertices (8192 / 64)
// Vertical scale: world height = accumulated raw height * kLandHeightScale (spec §6, verified by
// the flora placement test).
constexpr float kLandHeightScale = 8.0f;
constexpr int kLandTexTiles = 16;         // per side

struct Land {
    int32_t gridX = 0, gridY = 0;
    uint32_t dataFlags = 0;
    bool hasHeights = false, hasNormals = false, hasColors = false, hasTextures = false, hasWnam = false;
    float heightBase = 0;                                      // VHGT f32
    std::array<int8_t, kLandVerts * kLandVerts> heightDeltas{};  // VHGT raw deltas, row-major as stored
    std::array<int8_t, kLandVerts * kLandVerts * 3> normals{};
    std::array<uint8_t, kLandVerts * kLandVerts * 3> colors{};
    std::array<uint16_t, kLandTexTiles * kLandTexTiles> textures{};  // VTEX as stored
    std::array<int8_t, 81> wnam{};
};
ASH_API bool decodeLand(const Record& r, Land& out, EsmError& err);

// Height decoding hypothesis H1 (spec §6): returns 65*65 heights (row-major, row = Y) in raw
// delta units, i.e. before the vertical scale factor. Kept separate so tests can verify it.
ASH_API std::array<float, kLandVerts * kLandVerts> accumulateHeights(const Land& land);

// VTEX value for texture tile (x east, y north), 0..15 each. Storage is 4x4 blocks of 4x4 tiles
// (spec §6.3, verified by seam continuity). The value is LTEX index + 1, 0 = default texture.
ASH_API uint16_t landTextureAt(const Land& land, int x, int y);

// Rotation matrix for a reference's DATA rotation (radians), as-stored convention (v' = M v,
// row-major): M = Rx(-x) * Ry(-y) * Rz(-z) with right-handed axis rotations (spec §5.3).
ASH_API std::array<float, 9> refRotationMatrix(const std::array<float, 3>& rot);

// ---- LTEX / REGN (spec §7-8) ------------------------------------------------------------------

struct LandTexture {
    std::string id;
    uint32_t index = 0;
    std::string texture;
};
ASH_API bool decodeLandTexture(const Record& r, LandTexture& out);

struct RegionSound {
    std::string sound;
    uint8_t chance = 0;
};
struct Region {
    std::string id, name, sleepCreature;
    std::vector<uint8_t> weatherChances;
    uint32_t mapColor = 0;
    std::vector<RegionSound> sounds;
};
ASH_API bool decodeRegion(const Record& r, Region& out);

}  // namespace ash::esm
