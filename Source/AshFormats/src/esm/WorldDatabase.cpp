#include "ash/esm/WorldDatabase.h"
#include "ash/items/Items.h"
#include "ash/magic/Alchemy.h"
#include "ash/magic/Making.h"
#include "ash/magic/Magic.h"

namespace ash::esm {

bool WorldDatabase::addFile(const std::string& path, std::string& err) {
    auto file = std::make_unique<EsmFile>();
    EsmError e;
    if (!file->load(path, e)) {
        err = path + ": " + e.message + " at offset " + std::to_string(e.offset);
        return false;
    }
    const uint16_t fileIndex = uint16_t(files_.size());
    for (const Record& r : file->records()) {
        if (auto type = baseTypeForTag(r.tag)) {
            BaseObject b;
            if (decodeBaseObject(r, b)) bases_[toLowerAscii(b.id)] = std::move(b);
            continue;
        }
        switch (r.tag) {
            case fourcc("CELL"): {
                Cell c;
                if (!decodeCell(r, c, e)) {
                    err = path + ": " + e.message + " at offset " + std::to_string(e.offset);
                    return false;
                }
                mergeCell(std::move(c), fileIndex);
                break;
            }
            case fourcc("LAND"): {
                MergedLand ml;
                if (!decodeLand(r, ml.land, e)) {
                    err = path + ": " + e.message;
                    return false;
                }
                ml.sourceFile = fileIndex;
                lands_[{ml.land.gridX, ml.land.gridY}] = std::move(ml);
                break;
            }
            case fourcc("LTEX"): {
                LandTexture t;
                if (decodeLandTexture(r, t)) landTextures_[{fileIndex, t.index}] = std::move(t);
                break;
            }
            case fourcc("RACE"): {
                RaceData rd;
                if (decodeRace(r, rd)) races_[toLowerAscii(rd.id)] = std::move(rd);
                break;
            }
            case fourcc("FACT"): {
                FactionData fd;
                if (decodeFaction(r, fd)) factions_[toLowerAscii(fd.id)] = std::move(fd);
                break;
            }
            case fourcc("CLAS"): {
                ClassData cd;
                if (decodeClass(r, cd)) classes_[toLowerAscii(cd.id)] = std::move(cd);
                break;
            }
            case fourcc("BSGN"): {
                BirthsignData bd;
                if (decodeBirthsign(r, bd)) birthsigns_[toLowerAscii(bd.id)] = std::move(bd);
                break;
            }
            case fourcc("MGEF"): {
                MagicEffectData me;
                if (decodeMagicEffectData(r, me) && me.index >= 0 && size_t(me.index) < magicEffects_.size())
                    magicEffects_[size_t(me.index)] = std::move(me);
                break;
            }
            case fourcc("SKIL"): {
                SkillData sk;
                if (decodeSkill(r, sk) && sk.index < int32_t(skills_.size())) skills_[size_t(sk.index)] = std::move(sk);
                break;
            }
            case fourcc("GMST"): {
                // NAME, then FLTV (float), INTV (int) or STRV (string). An s-prefixed NAME alone is an empty string (spec §4.10).
                std::string name;
                bool typed = false;
                for (const Subrecord& s : r.subrecords()) {
                    if (s.tag == fourcc("NAME")) name = toLowerAscii(s.str());
                    else if (s.tag == fourcc("FLTV") && s.data.size() >= 4) { gmstFloat_[name] = s.get<float>(0); typed = true; }
                    else if (s.tag == fourcc("INTV") && s.data.size() >= 4) { gmstInt_[name] = s.get<int32_t>(0); typed = true; }
                    else if (s.tag == fourcc("STRV")) { gmstString_[name] = std::string(s.str()); typed = true; }
                }
                if (!typed && !name.empty() && name[0] == 's') gmstString_[name].clear();
                break;
            }
            case fourcc("GLOB"): {
                // NAME, FNAM type letter (s short, l long, f float), FLTV value; all types store a float.
                std::string name;
                for (const Subrecord& s : r.subrecords()) {
                    if (s.tag == fourcc("NAME")) name = toLowerAscii(s.str());
                    else if (s.tag == fourcc("FNAM") && !s.str().empty() && s.str()[0] != 'f') {
                        wholeGlobals_.insert(name);
                        if (s.str()[0] == 's') shortGlobals_.insert(name);
                    }
                    else if (s.tag == fourcc("FLTV") && s.data.size() >= 4) globals_[name] = s.get<float>(0);
                }
                // Whole numbers are kept whole: 59 of the originals' hold a stray fraction, a number far too large or none at all where 0 is meant,
                // and scripts ask whether they are 0. The end of the main quest does (D106).
                if (const auto v = globals_.find(name); v != globals_.end() && wholeGlobals_.count(name))
                    v->second = v->second == v->second && std::fabs(v->second) < 2147483648.f ? float(shortGlobals_.count(name) ? int16_t(int32_t(v->second)) : int32_t(v->second)) : 0.f;
                break;
            }
            case fourcc("PGRD"): {
                nav::PathGrid pg;
                if (!nav::decodePathGrid(r, pg)) break;
                // Interiors have grid 0,0, as one outdoor cell does: the name tells them apart.
                const std::string key = toLowerAscii(pg.cell);
                if (pg.gridX == 0 && pg.gridY == 0 && interiors_.count(key)) interiorPaths_[key] = std::move(pg);
                else exteriorPaths_[{pg.gridX, pg.gridY}] = std::move(pg);
                break;
            }
            case fourcc("SSCR"): {
                // NAME is the id of a script that runs from the start of a game.
                for (const Subrecord& s : r.subrecords())
                    if (s.tag == fourcc("NAME")) startScripts_.insert(toLowerAscii(s.str()));
                break;
            }
            case fourcc("ENCH"): {
                EnchantmentData ed;
                if (decodeEnchantment(r, ed)) enchantments_[toLowerAscii(ed.id)] = std::move(ed);
                break;
            }
            case fourcc("SPEL"): {
                SpellData sd;
                if (decodeSpell(r, sd)) spells_[toLowerAscii(sd.id)] = std::move(sd);
                break;
            }
            case fourcc("SOUN"): {
                SoundData sd;
                if (decodeSound(r, sd)) sounds_[toLowerAscii(sd.id)] = std::move(sd);
                break;
            }
            case fourcc("SNDG"): {
                SoundGenData g;
                if (decodeSoundGen(r, g)) {
                    const std::string key = toLowerAscii(g.id);
                    auto it = std::find_if(soundGens_.begin(), soundGens_.end(), [&](const SoundGenData& o) { return toLowerAscii(o.id) == key; });
                    if (it != soundGens_.end()) *it = std::move(g);
                    else soundGens_.push_back(std::move(g));
                }
                break;
            }
            case fourcc("SCPT"): {
                script::ScriptRecord s;
                if (script::decodeScript(r, s)) {
                    s.sourceFile = fileIndex;
                    scripts_[toLowerAscii(s.id)] = std::move(s);
                }
                break;
            }
            case fourcc("REGN"): {
                Region g;
                if (decodeRegion(r, g)) regions_[toLowerAscii(g.id)] = std::move(g);
                break;
            }
            default: break;
        }
    }
    files_.push_back(std::move(file));
    return true;
}

void WorldDatabase::mergeCell(Cell&& cell, uint16_t fileIndex) {
    MergedCell& m = cell.isInterior() ? interiors_[toLowerAscii(cell.name)]
                                      : exteriors_[{cell.gridX, cell.gridY}];
    std::vector<CellRef> incoming = std::move(cell.refs);
    cell.refs.clear();
    if (m.sourceFiles.empty()) {
        m.header = std::move(cell);
    } else {
        // Later header replaces earlier; keep an earlier name if the later one is empty.
        std::string keepName = m.header.name;
        m.header = std::move(cell);
        if (m.header.name.empty()) m.header.name = keepName;
    }
    m.sourceFiles.push_back(fileIndex);

    // H4: match on ref number within the cell (low 24 bits; high byte meaning U).
    std::unordered_map<uint32_t, size_t> byNum;
    byNum.reserve(m.refs.size());
    for (size_t i = 0; i < m.refs.size(); ++i) byNum[m.refs[i].ref.refNum & 0xffffffu] = i;
    for (CellRef& ref : incoming) {
        auto hit = m.sourceFiles.size() > 1 ? byNum.find(ref.refNum & 0xffffffu) : byNum.end();
        if (hit != byNum.end()) {
            m.refs[hit->second] = {std::move(ref), fileIndex, m.refs[hit->second].order};
        } else {
            byNum[ref.refNum & 0xffffffu] = m.refs.size();
            m.refs.push_back({std::move(ref), fileIndex, placed_++});
        }
    }
}

const BaseObject* WorldDatabase::findBase(std::string_view id) const {
    const std::string key = toLowerAscii(id);
    auto it = bases_.find(key);
    if (it != bases_.end()) return &it->second;
    if (items::isSingle(key)) return findBase(items::kindOf(key));  // one thing with a history of its own
    // An item the player has enchanted: the item as it was, carrying the enchantment its id spells out.
    std::string from;
    EnchantmentData enchantment;
    if (magic::enchantedParts(key, from, enchantment)) {
        if (auto made = made_.find(key); made != made_.end()) return &made->second;
        auto base = bases_.find(from);
        if (base == bases_.end() || !base->second.item || enchantment.effects.empty()) return nullptr;
        BaseObject item = base->second;
        item.id = key;
        item.item->enchantment = key;
        item.item->value += enchantment.cost * 10;
        if (const std::string called = magic::makersName(key); !called.empty()) item.name = called;
        else item.name += std::string(" of ") + magic::effectName(enchantment.effects.front().effect);
        return &made_.emplace(key, std::move(item)).first->second;
    }
    std::vector<MagicEffect> effects;
    if (!magic::potionEffects(key, effects)) return nullptr;
    if (auto made = made_.find(key); made != made_.end()) return &made->second;
    BaseObject potion;
    // It looks like a potion the data already has.
    if (auto like = bases_.find("p_restore_health_s"); like != bases_.end()) potion = like->second;
    potion.type = BaseType::Potion;
    potion.id = key;
    potion.script.clear();
    potion.item = ItemData{};
    potion.item->weight = 0.5f;
    potion.potion = PotionData{};
    potion.potion->effects = effects;
    float value = 0;
    for (const MagicEffect& e : effects) value += float(e.magnitudeMin) * float(e.duration) / 20.f;
    potion.item->value = std::max(1, int(value));
    const int first = effects.front().effect;
    const std::string called = magic::makersName(key);
    potion.name = !called.empty() ? called : std::string("Potion of ") + magic::effectName(first);
    return &made_.emplace(key, std::move(potion)).first->second;
}


float WorldDatabase::gameFloat(std::string_view name, float def) const {
    auto it = gmstFloat_.find(toLowerAscii(name));
    return it == gmstFloat_.end() ? def : it->second;
}

float WorldDatabase::globalValue(std::string_view name, float def) const {
    auto it = globals_.find(toLowerAscii(name));
    return it == globals_.end() ? def : it->second;
}

int32_t WorldDatabase::gameInt(std::string_view name, int32_t def) const {
    auto it = gmstInt_.find(toLowerAscii(name));
    return it == gmstInt_.end() ? def : it->second;
}

const SoundData* WorldDatabase::findSound(std::string_view id) const {
    auto it = sounds_.find(toLowerAscii(id));
    return it == sounds_.end() ? nullptr : &it->second;
}

const SoundData* WorldDatabase::findCreatureSound(const BaseObject& creature, SoundGenType type) const {
    auto find = [&](const std::string& who) -> const SoundData* {
        const std::string w = toLowerAscii(who);
        for (const auto& g : soundGens_)
            if (g.type == int32_t(type) && toLowerAscii(g.creature) == w) return findSound(g.sound);
        return nullptr;
    };
    if (const SoundData* s = find(creature.id)) return s;
    if (creature.actor && !creature.actor->cls.empty())
        if (const SoundData* s = find(creature.actor->cls)) return s;
    return find("");
}

const RaceData* WorldDatabase::findRace(std::string_view id) const {
    auto it = races_.find(toLowerAscii(id));
    return it == races_.end() ? nullptr : &it->second;
}

const MergedCell* WorldDatabase::findInterior(std::string_view name) const {
    auto it = interiors_.find(toLowerAscii(name));
    return it == interiors_.end() ? nullptr : &it->second;
}

const MergedCell* WorldDatabase::findExterior(int32_t x, int32_t y) const {
    auto it = exteriors_.find({x, y});
    return it == exteriors_.end() ? nullptr : &it->second;
}

const MergedLand* WorldDatabase::findLand(int32_t x, int32_t y) const {
    auto it = lands_.find({x, y});
    return it == lands_.end() ? nullptr : &it->second;
}

const nav::PathGrid* WorldDatabase::findPathGrid(std::string_view interior) const {
    auto it = interiorPaths_.find(toLowerAscii(interior));
    return it == interiorPaths_.end() ? nullptr : &it->second;
}

const nav::PathGrid* WorldDatabase::findPathGrid(int32_t x, int32_t y) const {
    auto it = exteriorPaths_.find({x, y});
    return it == exteriorPaths_.end() ? nullptr : &it->second;
}

const LandTexture* WorldDatabase::findLandTexture(uint16_t sourceFile, uint16_t vtexValue) const {
    if (vtexValue == 0) return nullptr;  // H2: 0 = default texture
    auto it = landTextures_.find({sourceFile, uint32_t(vtexValue - 1)});
    return it == landTextures_.end() ? nullptr : &it->second;
}

void WorldDatabase::printSummary(std::FILE* out) const {
    std::fprintf(out, "load order:\n");
    for (size_t i = 0; i < files_.size(); ++i)
        std::fprintf(out, "  [%zu] %s (%zu records)\n", i, files_[i]->fileName().c_str(), files_[i]->records().size() - 1);
    size_t refs = 0, unresolved = 0;
    std::map<std::string, size_t> missing;
    auto count = [&](const MergedCell& c) {
        for (const PlacedRef& p : c.refs) {
            ++refs;
            if (!findBase(p.ref.baseId)) {
                ++unresolved;
                missing[toLowerAscii(p.ref.baseId)]++;
            }
        }
    };
    for (auto& [k, c] : interiors_) count(c);
    for (auto& [k, c] : exteriors_) count(c);
    std::fprintf(out, "base objects: %zu\ninteriors: %zu\nexteriors: %zu\nlands: %zu\nregions: %zu\nland textures: %zu\n",
                 bases_.size(), interiors_.size(), exteriors_.size(), lands_.size(), regions_.size(), landTextures_.size());
    std::fprintf(out, "references: %zu (unresolved base IDs: %zu)\n", refs, unresolved);
    int shown = 0;
    for (auto& [id, n] : missing) {
        if (shown++ >= 10) break;
        std::fprintf(out, "  missing base '%s' x%zu\n", id.c_str(), n);
    }
}

}  // namespace ash::esm

namespace ash::esm {
const script::ScriptRecord* WorldDatabase::findScript(std::string_view name) const {
    auto it = scripts_.find(toLowerAscii(name));
    return it == scripts_.end() ? nullptr : &it->second;
}

const Region* WorldDatabase::findRegion(std::string_view id) const {
    auto it = regions_.find(toLowerAscii(id));
    return it == regions_.end() ? nullptr : &it->second;
}
}  // namespace ash::esm

namespace ash::esm {
const FactionData* WorldDatabase::findFaction(std::string_view id) const {
    auto it = factions_.find(toLowerAscii(id));
    return it == factions_.end() ? nullptr : &it->second;
}

const ClassData* WorldDatabase::findClass(std::string_view id) const {
    auto it = classes_.find(toLowerAscii(id));
    return it == classes_.end() ? nullptr : &it->second;
}

const BirthsignData* WorldDatabase::findBirthsign(std::string_view id) const {
    auto it = birthsigns_.find(toLowerAscii(id));
    return it == birthsigns_.end() ? nullptr : &it->second;
}

std::string WorldDatabase::gameString(std::string_view name, std::string_view def) const {
    auto it = gmstString_.find(toLowerAscii(name));
    return it == gmstString_.end() ? std::string(def) : it->second;
}
}  // namespace ash::esm

namespace ash::esm {
const BaseObject* WorldDatabase::findItem(std::string_view id) const {
    const BaseObject* b = findBase(id);
    return b && b->item ? b : nullptr;
}

const EnchantmentData* WorldDatabase::findEnchantment(std::string_view id) const {
    const std::string key = toLowerAscii(id);
    auto it = enchantments_.find(key);
    if (it != enchantments_.end()) return &it->second;
    if (auto made = madeEnchantments_.find(key); made != madeEnchantments_.end()) return &made->second;
    std::string from;
    EnchantmentData made;
    if (!magic::enchantedParts(key, from, made)) return nullptr;
    return &madeEnchantments_.emplace(key, std::move(made)).first->second;
}

const SpellData* WorldDatabase::findSpell(std::string_view id) const {
    const std::string key = toLowerAscii(id);
    auto it = spells_.find(key);
    if (it != spells_.end()) return &it->second;
    if (auto made = madeSpells_.find(key); made != madeSpells_.end()) return &made->second;
    SpellData spell;
    if (!magic::spellEffects(key, spell.effects)) return nullptr;
    spell.id = key;
    spell.name = magic::makersName(key);
    if (spell.name.empty()) spell.name = std::string(magic::effectName(spell.effects.front().effect)) + " (made)";
    spell.flags = 0x1;  // its cost comes from its effects
    return &madeSpells_.emplace(key, std::move(spell)).first->second;
}
}  // namespace ash::esm
