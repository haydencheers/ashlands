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
// ---- Actors and what they wear (spec §4.1-§4.4) ------------------------------------------------

// NPC_ NPDT (spec §4.1.1). Two forms: 12 bytes when the NPC's stats are auto-calculated (FLAG 0x10),
// 52 bytes otherwise. Only the 52-byte form stores attributes, skills and derived stats.
struct NpcStats {
    uint8_t size = 0;           // 12 or 52; 0 = no NPDT
    bool autoCalc = false;      // 12-byte form (matches FLAG 0x10 in every master NPC_, V)
    int16_t level = 0;          // +0 both forms
    uint8_t disposition = 0;    // base disposition: 12-byte +2, 52-byte +44
    uint8_t reputation = 0;     // 12-byte +3, 52-byte +45
    uint8_t rank = 0;           // rank in the ANAM faction: 12-byte +4, 52-byte +46
    int32_t gold = 0;           // 12-byte +8, 52-byte +48
    // 52-byte form only.
    uint8_t attributes[8] = {}; // +2: Strength Intelligence Willpower Agility Speed Endurance Personality Luck (I)
    uint8_t skills[27] = {};    // +10: skill index order Block ... Hand To Hand (I)
    uint16_t health = 0;        // +38 (I)
    uint16_t magicka = 0;       // +40 (I)
    uint16_t fatigue = 0;       // +42 (I)
};
constexpr uint32_t kNpcAutoCalc = 0x10;

struct ActorData {             // NPC_ and CREA
    std::string race;          // RNAM (NPC)
    std::string head, hair;    // BNAM, KNAM: body part IDs (NPC)
    std::string cls;           // CNAM: class (NPC); for CREA, the sound-generator creature (I)
    std::string faction;       // ANAM (NPC): faction ID; empty = none
    NpcStats stats;            // NPDT (NPC only; CREA's 96-byte NPDT is not decoded here)
    uint32_t flags = 0;        // FLAG. NPC: 0x1 female (V), 0x10 auto-calculated stats (V). CREA: see spec §4.2
    float scale = 1;           // XSCL (CREA)
    std::vector<std::pair<int32_t, std::string>> inventory;  // NPCO: count, item ID
    std::vector<std::string> spells;   // NPCS: spells, powers and diseases (ids)
    // AI_W wander package (spec §4.7). Only the first AI_W is kept.
    bool wanders = false;
    int16_t wanderDistance = 0;  // original units from the start point
    int16_t wanderDuration = 0;  // hours (I)
    uint8_t idleChances[8] = {}; // percent weights for Idle2..Idle9 (I)
};
constexpr uint32_t kNpcFemale = 0x1;

struct BodyPartData {          // BODY: BYDT + FNAM
    uint8_t part = 0;          // spec §4.3 body part index (0 head ... 14 tail)
    uint8_t vampire = 0;
    uint8_t flags = 0;         // 0x1 female, 0x2 not playable (I)
    uint8_t type = 0;          // 0 skin, 1 clothing, 2 armour
    std::string race;          // FNAM
};

struct WearablePart {          // INDX + BNAM/CNAM
    uint8_t slot = 0;          // spec §4.4 equipment slot (0 head ... 26 tail)
    std::string male, female;  // body part IDs; female empty = use male
};
struct WearableData {          // CLOT / ARMO
    bool armor = false;
    int32_t type = 0;          // CTDT / AODT first i32: clothing or armour slot type (spec §4.4)
    float weight = 0;          // CTDT / AODT +4 (I; boots weights match their in-game classes)
    std::vector<WearablePart> parts;
};

struct LeveledEntry {
    std::string id;
    uint16_t level = 0;
};
struct LeveledData {           // LEVC / LEVI
    uint32_t flags = 0;        // DATA (I: 0x1 all levels <= PC, 0x2 each item)
    uint8_t chanceNone = 0;    // NNAM, percent
    std::vector<LeveledEntry> entries;  // CNAM/INAM + INTV
};

struct BaseObject {
    BaseType type = BaseType::Unknown;
    FourCC tag = 0;
    uint32_t recordFlags = 0;
    std::string id;          // as stored (case preserved)
    std::string model;      // MODL, relative to meshes\ ; may be empty
    std::string name;       // FNAM display name
    std::string script;     // SCRI
    std::string icon;       // ITEX
    std::string sound;      // SNAM: DOOR open sound, LIGH loop sound (SOUN id; spec §4.13)
    std::string closeSound; // ANAM: DOOR close sound
    std::optional<LightData> light;
    std::optional<ActorData> actor;        // NPC_, CREA
    std::optional<BodyPartData> body;      // BODY
    std::optional<WearableData> wearable;  // CLOT, ARMO
    std::optional<LeveledData> leveled;    // LEVC, LEVI
};
ASH_API bool decodeBaseObject(const Record& r, BaseObject& out);

struct RaceData {              // RACE (spec §4.5)
    std::string id, name;
    uint32_t flags = 0;        // RADT +136: 0x1 playable, 0x2 beast (I; beast verified by the Argonian and Khajiit records)
    float height[2] = {1, 1};  // male, female (RADT +120)
    float weight[2] = {1, 1};  // male, female (RADT +128)
};
constexpr uint32_t kRaceBeast = 0x2;
ASH_API bool decodeRace(const Record& r, RaceData& out);

// FACT (spec §4.14).
struct FactionRank {           // FADT rank row
    std::string name;          // RNAM (index = rank)
    int32_t attribute[2] = {}; // minimum values of the faction's two attributes (I)
    int32_t skill[2] = {};     // minimum: one favoured skill at skill[0], two at skill[1] (I)
    int32_t reputation = 0;    // minimum faction reputation (I)
};
struct FactionReaction {       // ANAM + INTV
    std::string faction;
    int32_t reaction = 0;      // -3..3 in the masters
};
struct FactionData {
    std::string id, name;      // NAME, FNAM
    int32_t attributes[2] = {};        // FADT +0: favoured attribute indices
    std::vector<FactionRank> ranks;    // one per RNAM (10 at most); FADT rows 0..9
    int32_t skills[7] = {};            // FADT +208: favoured skill indices, -1 = unused (I)
    uint32_t flags = 0;                // FADT +236: 0x1 hidden from the player (I)
    std::vector<FactionReaction> reactions;
    // RNAM of a rank; "" if out of range.
    std::string rankName(int rank) const { return rank >= 0 && size_t(rank) < ranks.size() ? ranks[size_t(rank)].name : std::string(); }
};
ASH_API bool decodeFaction(const Record& r, FactionData& out);

// CLAS (spec §4.15). Only what dialogue and the UI need.
struct ClassData {
    std::string id, name, description;  // NAME, FNAM, DESC
    int32_t attributes[2] = {};          // CLDT +0 (I)
    int32_t specialization = 0;          // CLDT +8: 0 combat, 1 magic, 2 stealth (I)
    int32_t skills[10] = {};             // CLDT +12: (minor, major) pairs (I)
    uint32_t playable = 0;               // CLDT +52 (I)
    uint32_t services = 0;               // CLDT +56: auto-calculated services flags (I)
};
ASH_API bool decodeClass(const Record& r, ClassData& out);

// SOUN (spec §4.8): a sound effect file with volume and range.
struct SoundData {
    std::string id;
    std::string file;          // FNAM, relative to Data Files\\Sound
    uint8_t volume = 255;      // DATA +0 (0..255)
    uint8_t minRange = 0;      // DATA +1; 0 = engine default (I)
    uint8_t maxRange = 0;      // DATA +2; 0 = engine default (I)
};
ASH_API bool decodeSound(const Record& r, SoundData& out);

// REGN weather (spec §8): Region::weatherChances, in percent, in this order; Morrowind.esm stores the first 8, Bloodmoon 10.
enum class Weather : uint8_t { Clear, Cloudy, Foggy, Overcast, Rain, Thunder, Ash, Blight, Snow, Blizzard, Count };
// SNDG (spec §4.9): which sound a creature makes for an event.
enum class SoundGenType : int32_t { LeftFoot = 0, RightFoot = 1, SwimLeft = 2, SwimRight = 3, Moan = 4, Roar = 5, Scream = 6, Land = 7 };
struct SoundGenData {
    std::string id;
    int32_t type = 0;          // DATA, SoundGenType
    std::string creature;      // CNAM: creature ID (empty: generic, I)
    std::string sound;         // SNAM: SOUN ID
};
ASH_API bool decodeSoundGen(const Record& r, SoundGenData& out);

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
