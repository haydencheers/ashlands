// Load-order merge of world data across ESM/ESP files. This is what the Unreal importer consumes.
//
// Merge rules (spec/esm.md; confidence noted):
//  - Base objects: keyed by lower-cased ID; a later file replaces the earlier definition (I).
//  - Cells: interiors keyed by lower-cased name, exteriors by grid (I). Header fields from a later
//    file replace earlier ones; references are merged.
//  - References: a later file's reference whose ref number matches one already in the same cell
//    replaces it; otherwise it is added (hypothesis H4, U — check with `esmdump refnums`).
//  - Plugins (spec/plugins.md) say by a number's high byte which of their masters it belongs to. Each plugin has a slot of its own, 1 to 126,
//    that stays the same whatever the order: what it adds is numbered (slot << 24) | its own number, so no two plugins meet.
//  - LAND: keyed by grid; later replaces earlier (I).
//  - LTEX: indices are scoped to the file that defines them (hypothesis H5, U), so each LAND
//    remembers which file it came from.
#pragma once

#include "ash/nav/PathGrid.h"
#include "ash/Export.h"

#include <cstdio>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "ash/esm/EsmFile.h"
#include "ash/esm/WorldRecords.h"
#include "ash/script/Script.h"

namespace ash::esm {

struct PlacedRef {
    CellRef ref;
    uint16_t sourceFile = 0;  // index into WorldDatabase::files()
    uint32_t order = 0;       // place in the files' own order, over all cells
};

struct MergedCell {
    Cell header;              // refs field unused; see refs below
    std::vector<PlacedRef> refs;
    std::vector<uint16_t> sourceFiles;  // every file that touched this cell, in load order
};

struct MergedLand {
    Land land;
    uint16_t sourceFile = 0;
    uint16_t textureFile = 0;  // whose list of ground textures its numbers mean
};

class ASH_API WorldDatabase {
public:
    // Move-only (owns unique_ptrs); explicit so exported (dllexport) classes compile.
    WorldDatabase() = default;
    WorldDatabase(const WorldDatabase&) = delete;
    WorldDatabase& operator=(const WorldDatabase&) = delete;
    WorldDatabase(WorldDatabase&&) = default;
    WorldDatabase& operator=(WorldDatabase&&) = default;

    // Appends a file to the load order and merges its records.
    bool addFile(const std::string& path, std::string& err);
    // The same for a plugin with its slot. A master of it that is not loaded is an error.
    bool addPlugin(const std::string& path, int slot, std::string& err);
    bool addPlugin(std::unique_ptr<EsmFile> file, int slot, std::string& err);  // one that is in memory already
    // What was wrong with single records of plugins, which were left out while the rest was taken: the last one's.
    const std::vector<std::string>& leftOut() const { return leftOut_; }
    int slotOf(size_t file) const { return file < slots_.size() ? slots_[file] : 0; }

    const std::vector<std::unique_ptr<EsmFile>>& files() const { return files_; }

    const BaseObject* findBase(std::string_view id) const;
    // A base object that is an item (BaseObject::item set), or null. Case-insensitive.
    const BaseObject* findItem(std::string_view id) const;
    // A thing of this game's own that the original has not. One of the same id in the files stays as it is.
    void addOwn(BaseObject b);
    const EnchantmentData* findEnchantment(std::string_view id) const;
    const SpellData* findSpell(std::string_view id) const;
    const RaceData* findRace(std::string_view id) const;
    const FactionData* findFaction(std::string_view id) const;
    const ClassData* findClass(std::string_view id) const;
    const SoundData* findSound(std::string_view id) const;
    const Region* findRegion(std::string_view id) const;
    // GMST game settings (spec §4.10); the default when absent or of another type.
    float gameFloat(std::string_view name, float def) const;
    int32_t gameInt(std::string_view name, int32_t def) const;
    // GMST string (STRV), as stored (Windows-1252; see toUtf8). The default when absent or of another type.
    // A string GMST (s prefix) with NAME only counts as the empty string.
    std::string gameString(std::string_view name, std::string_view def) const;
    // GLOB global variables (spec §4.12): every type is stored as a float. The default when absent.
    float globalValue(std::string_view name, float def) const;
    // Every GLOB by lower-cased name (values as stored; ratskilled is NaN in Morrowind.esm).
    const std::unordered_map<std::string, float>& globals() const { return globals_; }
    // Declared short or long: scripts keep no fraction in it.
    bool wholeGlobal(const std::string& lowerName) const { return wholeGlobals_.count(lowerName) != 0; }
    // Sound for a creature event (spec §4.9): SNDG for the creature ID, else for its sound-generator creature
    // (CREA CNAM), else a generic SNDG with no creature.
    const SoundData* findCreatureSound(const BaseObject& creature, SoundGenType type) const;
    const MergedCell* findInterior(std::string_view name) const;
    const MergedCell* findExterior(int32_t x, int32_t y) const;
    const MergedLand* findLand(int32_t x, int32_t y) const;
    // Land texture by VTEX value for a LAND from the given file (H2/H5). Null for "default".
    const LandTexture* findLandTexture(uint16_t sourceFile, uint16_t vtexValue) const;

    const std::unordered_map<std::string, BaseObject>& baseObjects() const { return bases_; }
    const std::map<std::string, MergedCell>& interiors() const { return interiors_; }
    const std::map<std::pair<int32_t, int32_t>, MergedCell>& exteriors() const { return exteriors_; }
    const std::map<std::pair<int32_t, int32_t>, MergedLand>& lands() const { return lands_; }
    const std::unordered_map<std::string, Region>& regions() const { return regions_; }
    const std::unordered_map<std::string, RaceData>& races() const { return races_; }
    const std::unordered_map<std::string, FactionData>& factions() const { return factions_; }
    const std::unordered_map<std::string, ClassData>& classes() const { return classes_; }
    // BSGN by lower-cased ID; a later file replaces the earlier definition.
    const std::unordered_map<std::string, BirthsignData>& birthsigns() const { return birthsigns_; }
    const BirthsignData* findBirthsign(std::string_view id) const;
    // MGEF: indexed by effect index; an entry no file defined has index -1.
    const std::vector<MagicEffectData>& magicEffects() const { return magicEffects_; }
    // PGRD: an interior's pathgrid by cell name, or an outdoor cell's by grid; null when it has none.
    const nav::PathGrid* findPathGrid(std::string_view interior) const;
    const nav::PathGrid* findPathGrid(int32_t x, int32_t y) const;
    // SKIL: 27 entries indexed by skill index; an entry no file defined has index -1.
    const std::vector<SkillData>& skills() const { return skills_; }
    const std::unordered_map<std::string, SoundData>& sounds() const { return sounds_; }
    const std::unordered_map<std::string, EnchantmentData>& enchantments() const { return enchantments_; }
    const std::unordered_map<std::string, SpellData>& spells() const { return spells_; }
    const std::vector<SoundGenData>& soundGens() const { return soundGens_; }
    // SCPT scripts keyed by lower-cased name; a later file replaces a script of the same name
    // (spec/scripts.md §1).
    const std::map<std::string, script::ScriptRecord>& scripts() const { return scripts_; }
    const script::ScriptRecord* findScript(std::string_view name) const;
    // SSCR: scripts started with a new game and after loading one, lower-cased.
    const std::set<std::string>& startScripts() const { return startScripts_; }
    // Land textures keyed by (source file, LTEX index), in load order.
    const std::map<std::pair<uint16_t, uint32_t>, LandTexture>& landTextures() const { return landTextures_; }

    void printSummary(std::FILE* out) const;

private:
    bool merge(std::unique_ptr<EsmFile> file, int slot, std::string& err);
    void mergeCell(Cell&& cell, uint16_t fileIndex);
    // Which cell a reference is in now that a plugin took out of the one its number belongs to. Keys as the maps' own, land cells "x,y".
    MergedCell& cellFor(const std::string& key);
    std::map<std::pair<std::string, uint32_t>, std::string> strayed_;
    std::vector<std::string> leftOut_;
    std::unordered_map<std::string, int> listsFrom_;  // the last plugin that had a levelled list
    std::vector<int> slots_;                    // of each file; 0: one of the game's own
    std::vector<uint32_t> numbering_;           // of the file being merged: high byte -> slot

    std::vector<std::unique_ptr<EsmFile>> files_;
    uint32_t placed_ = 0;
    std::unordered_map<std::string, BaseObject> bases_;
    // Potions made in play, built from their ids when first asked for (ash/magic/Alchemy.h).
    mutable std::unordered_map<std::string, BaseObject> made_;
    mutable std::unordered_map<std::string, EnchantmentData> madeEnchantments_;
    mutable std::unordered_map<std::string, SpellData> madeSpells_;
    std::map<std::string, MergedCell> interiors_;
    std::map<std::pair<int32_t, int32_t>, MergedCell> exteriors_;
    std::map<std::pair<int32_t, int32_t>, MergedLand> lands_;
    std::map<std::string, nav::PathGrid> interiorPaths_;
    std::map<std::pair<int32_t, int32_t>, nav::PathGrid> exteriorPaths_;
    std::unordered_map<std::string, Region> regions_;
    std::unordered_map<std::string, RaceData> races_;
    std::unordered_map<std::string, SoundData> sounds_;
    std::unordered_map<std::string, EnchantmentData> enchantments_;
    std::unordered_map<std::string, SpellData> spells_;
    std::vector<SoundGenData> soundGens_;  // later files replace records with the same ID
    std::map<std::string, script::ScriptRecord> scripts_;
    std::set<std::string> startScripts_;
    std::unordered_map<std::string, float> gmstFloat_;
    std::unordered_map<std::string, int32_t> gmstInt_;
    std::unordered_map<std::string, std::string> gmstString_;
    std::unordered_map<std::string, FactionData> factions_;
    std::unordered_map<std::string, ClassData> classes_;
    std::unordered_map<std::string, BirthsignData> birthsigns_;
    std::vector<SkillData> skills_ = std::vector<SkillData>(27);
    std::vector<MagicEffectData> magicEffects_ = std::vector<MagicEffectData>(143);
    std::unordered_map<std::string, float> globals_;
    std::unordered_set<std::string> wholeGlobals_, shortGlobals_;
    // (file index, LTEX index) -> texture
    std::map<std::pair<uint16_t, uint32_t>, LandTexture> landTextures_;
};

}  // namespace ash::esm
