// esmdump: inspection CLI for ESM/ESP files, built on AshFormats.
//   esmdump stats  <file>...                 record counts per type
//   esmdump cells  <file>                    list cells (name / grid / ref counts)
//   esmdump cell   <file> <name|x,y>         dump one cell's references
//   esmdump refnums <master> <plugin>        compare ref numbers of cells present in both (observation)
//   esmdump world  <file>...                 load files in order into a WorldDatabase and summarise
//   esmdump layout <file> <TYPE,...>         subrecord tag/size histogram per record type
//   esmdump items  <file> <TYPE> [filter] [max]  decoded item, container, leveled list, ENCH and SPEL stats
//   esmdump character <file>...             races, classes, birthsigns, skills and a sample starting character
//   esmdump combat <file>... [actor id]     an actor's combat stats and sample hits (default: mudcrab, imperial guard, fargoth)
//   esmdump inv-records|inv-scripts|inv-conditions|inv-textvars|inv-magic|inv-items|inv-ai|inv-world|inv-globals <file>...
//                                           inventory surveys for docs/inventory.md (esmdump_inventory.cpp)
#include <cstdio>
#include <algorithm>
#include <cstdlib>
#include <map>
#include <set>
#include <string>

#include "ash/esm/EsmFile.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/esm/WorldRecords.h"
#include "ash/character/Character.h"
#include "ash/combat/Combat.h"

using namespace ash::esm;

static bool loadOrDie(const char* path, EsmFile& f) {
    EsmError err;
    if (!f.load(path, err)) {
        std::fprintf(stderr, "%s: %s (offset 0x%llx)\n", path, err.message.c_str(), (unsigned long long)err.offset);
        return false;
    }
    return true;
}

static std::string cellKey(const Cell& c) {
    if (c.isInterior()) return "i:" + toLowerAscii(c.name);
    return "e:" + std::to_string(c.gridX) + "," + std::to_string(c.gridY);
}

static int cmdStats(int argc, char** argv) {
    for (int i = 0; i < argc; ++i) {
        EsmFile f;
        if (!loadOrDie(argv[i], f)) return 1;
        std::map<std::string, int> counts;
        for (const Record& r : f.records()) counts[fourccToString(r.tag)]++;
        const FileHeader& h = f.header();
        std::printf("%s  version=%.2f type=%u records(header)=%u records(actual)=%zu\n", f.fileName().c_str(),
                    h.version, h.fileType, h.recordCount, f.records().size() - 1);
        for (const MasterRef& m : h.masters) std::printf("  master %s (%llu bytes)\n", m.name.c_str(), (unsigned long long)m.size);
        for (auto& [k, v] : counts) std::printf("  %s %d\n", k.c_str(), v);
    }
    return 0;
}

static int cmdCells(const char* path) {
    EsmFile f;
    if (!loadOrDie(path, f)) return 1;
    for (const Record& r : f.records()) {
        if (r.tag != fourcc("CELL")) continue;
        Cell c;
        EsmError err;
        if (!decodeCell(r, c, err)) {
            std::fprintf(stderr, "%s\n", err.message.c_str());
            return 1;
        }
        size_t persistent = 0;
        for (auto& ref : c.refs) persistent += ref.persistent;
        if (c.isInterior())
            std::printf("interior  %-50s refs=%zu persistent=%zu\n", toUtf8(c.name).c_str(), c.refs.size(), persistent);
        else
            std::printf("exterior  (%4d,%4d) %-36s refs=%zu persistent=%zu region=%s\n", c.gridX, c.gridY,
                        toUtf8(c.name).c_str(), c.refs.size(), persistent, c.region.c_str());
    }
    return 0;
}

static int cmdCell(const char* path, const std::string& which) {
    EsmFile f;
    if (!loadOrDie(path, f)) return 1;
    int gx = 0, gy = 0;
    bool byGrid = std::sscanf(which.c_str(), "%d,%d", &gx, &gy) == 2;
    for (const Record& r : f.records()) {
        if (r.tag != fourcc("CELL")) continue;
        Cell c;
        EsmError err;
        if (!decodeCell(r, c, err)) continue;
        bool match = byGrid ? (!c.isInterior() && c.gridX == gx && c.gridY == gy)
                            : toLowerAscii(c.name) == toLowerAscii(which);
        if (!match) continue;
        std::printf("CELL '%s' flags=0x%x grid=(%d,%d) region='%s' refs=%zu\n", toUtf8(c.name).c_str(), c.flags,
                    c.gridX, c.gridY, c.region.c_str(), c.refs.size());
        for (const CellRef& ref : c.refs) {
            std::printf("  #%-7u %c %-32s pos=(%9.2f %9.2f %8.2f) rot=(%5.2f %5.2f %5.2f) scale=%.2f", ref.refNum,
                        ref.persistent ? 'P' : 'T', ref.baseId.c_str(), ref.pos[0], ref.pos[1], ref.pos[2],
                        ref.rot[0], ref.rot[1], ref.rot[2], ref.scale);
            if (ref.door) std::printf(" -> '%s' (%.0f %.0f %.0f)", ref.door->cell.c_str(), ref.door->pos[0], ref.door->pos[1], ref.door->pos[2]);
            if (!ref.owner.empty()) std::printf(" owner=%s", ref.owner.c_str());
            if (ref.lockLevel) std::printf(" lock=%d", *ref.lockLevel);
            for (auto& u : ref.unknown) std::printf(" ?%s[%zu]", fourccToString(u.tag).c_str(), u.bytes.size());
            std::printf("\n");
        }
    }
    return 0;
}

// Observation: how does a plugin's CELL record refer to references that originate in its master?
static int cmdRefnums(const char* masterPath, const char* pluginPath) {
    EsmFile m, p;
    if (!loadOrDie(masterPath, m) || !loadOrDie(pluginPath, p)) return 1;
    std::map<std::string, Cell> masterCells;
    for (const Record& r : m.records()) {
        if (r.tag != fourcc("CELL")) continue;
        Cell c;
        EsmError err;
        if (decodeCell(r, c, err)) masterCells[cellKey(c)] = std::move(c);
    }
    size_t shared = 0, pluginRefs = 0, highByteSet = 0, sameNumSameBase = 0, sameNumDiffBase = 0, newNum = 0;
    std::map<uint32_t, size_t> highBytes;
    for (const Record& r : p.records()) {
        if (r.tag != fourcc("CELL")) continue;
        Cell c;
        EsmError err;
        if (!decodeCell(r, c, err)) continue;
        auto it = masterCells.find(cellKey(c));
        for (const CellRef& ref : c.refs) {
            ++pluginRefs;
            highBytes[ref.refNum >> 24]++;
            if (ref.refNum >> 24) ++highByteSet;
        }
        if (it == masterCells.end()) continue;
        ++shared;
        std::map<uint32_t, const CellRef*> byNum;
        for (const CellRef& ref : it->second.refs) byNum[ref.refNum] = &ref;
        for (const CellRef& ref : c.refs) {
            auto hit = byNum.find(ref.refNum & 0xffffff);
            if (hit == byNum.end()) ++newNum;
            else if (toLowerAscii(hit->second->baseId) == toLowerAscii(ref.baseId)) ++sameNumSameBase;
            else ++sameNumDiffBase;
        }
    }
    std::printf("plugin refs=%zu, cells also in master=%zu, refs with high byte set=%zu\n", pluginRefs, shared, highByteSet);
    for (auto& [hb, n] : highBytes) std::printf("  high byte %u: %zu refs\n", hb, n);
    std::printf("in shared cells: refnum matches master ref with same base=%zu, different base=%zu, refnum not in master cell=%zu\n",
                sameNumSameBase, sameNumDiffBase, newNum);
    return 0;
}

// Observation: framing anomalies in CELL reference lists (NAM0 meaning, groups not ending in DATA,
// unknown reference subrecords).
static int cmdFraming(const char* path) {
    EsmFile f;
    if (!loadOrDie(path, f)) return 1;
    std::map<std::string, size_t> nam0Pattern;
    int shown = 0;
    for (const Record& r : f.records()) {
        if (r.tag != fourcc("CELL")) continue;
        auto subs = r.subrecords();
        size_t frmrTotal = 0, frmrBefore = 0, nam0 = 0;
        bool seenNam0 = false, inRefs = false;
        std::string cellName;
        for (size_t i = 0; i < subs.size(); ++i) {
            const Subrecord& s = subs[i];
            if (!inRefs && s.tag == fourcc("NAME")) cellName = std::string(s.str());
            if (s.tag == fourcc("FRMR")) {
                if (inRefs && subs[i - 1].tag != fourcc("DATA") && subs[i - 1].tag != fourcc("NAM0")) {
                    std::printf("non-DATA end in '%s': ", cellName.c_str());
                    for (size_t j = (i >= 6 ? i - 6 : 0); j <= i; ++j) std::printf("%s ", fourccToString(subs[j].tag).c_str());
                    std::printf("\n");
                }
                inRefs = true;
                ++frmrTotal;
                if (!seenNam0) ++frmrBefore;
            }
            if (s.tag == fourcc("NAM0")) {
                seenNam0 = true;
                nam0 = s.get<uint32_t>();
            }
        }
        if (!seenNam0) continue;
        size_t after = frmrTotal - frmrBefore;
        std::string key = nam0 == after ? "nam0==after" : nam0 == frmrTotal ? "nam0==total" : nam0 > after ? "nam0>after" : "nam0<after";
        nam0Pattern[key]++;
        if (nam0 != after && shown++ < 12)
            std::printf("cell '%s': refs=%zu before=%zu after=%zu NAM0=%zu\n", cellName.c_str(), frmrTotal, frmrBefore, after, nam0);
    }
    for (auto& [k, v] : nam0Pattern) std::printf("%s: %zu cells\n", k.c_str(), v);
    for (const Record& r : f.records()) {
        if (r.tag != fourcc("CELL")) continue;
        Cell c;
        EsmError err;
        if (!decodeCell(r, c, err)) continue;
        for (auto& ref : c.refs)
            for (auto& u : ref.unknown)
                std::printf("unknown %s[%zu] on ref #%u '%s' in '%s'\n", fourccToString(u.tag).c_str(), u.bytes.size(),
                            ref.refNum, ref.baseId.c_str(), c.name.c_str());
    }
    return 0;
}

static int cmdWorld(int argc, char** argv) {
    WorldDatabase db;
    for (int i = 0; i < argc; ++i) {
        std::string err;
        if (!db.addFile(argv[i], err)) {
            std::fprintf(stderr, "%s\n", err.c_str());
            return 1;
        }
    }
    if (std::getenv("ASH_LIST_LTEX"))
        for (auto& [k, lt] : db.landTextures()) std::printf("ltex %u %u %s %s\n", k.first, k.second, lt.id.c_str(), lt.texture.c_str());
    db.printSummary(stdout);
    return 0;
}

// layout <file> <TYPE,...>: per record type, how often each subrecord tag occurs and with which sizes.
// Variable-length string subrecords are grouped under their tag alone.
static int cmdLayout(const char* path, const std::string& types) {
    EsmFile f;
    if (!loadOrDie(path, f)) return 1;
    std::set<std::string> want;
    for (size_t p = 0; p <= types.size();) {
        size_t q = types.find(',', p);
        if (q == std::string::npos) q = types.size();
        want.insert(types.substr(p, q - p));
        p = q + 1;
    }
    static const std::set<std::string> strings = {"NAME", "MODL", "FNAM", "SCRI", "ITEX", "TEXT", "BNAM", "CNAM", "SNAM", "INAM", "DESC"};
    std::map<std::string, std::map<std::string, int>> hist;
    std::map<std::string, int> counts;
    for (const Record& r : f.records()) {
        const std::string t = fourccToString(r.tag);
        if (!want.count(t)) continue;
        counts[t]++;
        for (const Subrecord& s : r.subrecords()) {
            std::string k = fourccToString(s.tag);
            if (!strings.count(k)) k += ":" + std::to_string(s.data.size());
            hist[t][k]++;
        }
    }
    for (auto& [t, h] : hist) {
        std::printf("%s x%d\n", t.c_str(), counts[t]);
        for (auto& [k, n] : h) std::printf("  %-10s %d\n", k.c_str(), n);
    }
    return 0;
}

// items <file> <TYPE> [id substring] [max]: decoded item stats (spec §4.16), one record per line.
// TYPE is a record tag (WEAP ARMO CLOT MISC BOOK ALCH INGR APPA LOCK PROB REPA LIGH CONT LEVI LEVC ENCH SPEL).
static void printEffects(const std::vector<MagicEffect>& effects) {
    for (const MagicEffect& e : effects)
        std::printf(" [eff %d sk %d at %d rng %d area %d dur %d mag %d-%d]", e.effect, e.skill, e.attribute, e.range, e.area,
                    e.duration, e.magnitudeMin, e.magnitudeMax);
}

static int cmdItems(const char* path, const std::string& type, const std::string& filter, int max) {
    EsmFile f;
    if (!loadOrDie(path, f)) return 1;
    int shown = 0, total = 0;
    for (const Record& r : f.records()) {
        if (fourccToString(r.tag) != type) continue;
        if (!filter.empty() && toLowerAscii(r.id()).find(filter) == std::string::npos) continue;
        ++total;
        if (shown >= max) continue;
        ++shown;
        if (type == "ENCH") {
            EnchantmentData e;
            if (!decodeEnchantment(r, e)) continue;
            std::printf("%s type=%d cost=%d charge=%d flags=0x%x", e.id.c_str(), e.type, e.cost, e.charge, e.flags);
            printEffects(e.effects);
            std::printf("\n");
            continue;
        }
        if (type == "SPEL") {
            SpellData s;
            if (!decodeSpell(r, s)) continue;
            std::printf("%s \"%s\" type=%d cost=%d flags=0x%x", s.id.c_str(), s.name.c_str(), s.type, s.cost, s.flags);
            printEffects(s.effects);
            std::printf("\n");
            continue;
        }
        BaseObject b;
        if (!decodeBaseObject(r, b)) continue;
        std::printf("%s \"%s\"", b.id.c_str(), b.name.c_str());
        if (const auto& i = b.item) {
            std::printf(" wt=%g val=%d", i->weight, i->value);
            if (i->health) std::printf(" hp=%d", i->health);
            if (i->enchantPoints) std::printf(" ench=%d", i->enchantPoints);
            if (!i->enchantment.empty()) std::printf(" enam=%s", i->enchantment.c_str());
            if (i->uses) std::printf(" uses=%d", i->uses);
            if (i->quality != 0) std::printf(" q=%g", i->quality);
        }
        if (const auto& w = b.weapon)
            std::printf(" type=%d speed=%g reach=%g chop=%d-%d slash=%d-%d thrust=%d-%d flags=0x%x", w->type, w->speed, w->reach,
                        w->chop[0], w->chop[1], w->slash[0], w->slash[1], w->thrust[0], w->thrust[1], w->flags);
        if (const auto& w = b.wearable) {
            std::printf(" type=%d", w->type);
            if (w->armor) std::printf(" ar=%d", w->armorRating);
        }
        if (const auto& k = b.book) std::printf(" scroll=%d skill=%d text=%zu", k->scroll ? 1 : 0, k->skill, k->text.size());
        if (const auto& p = b.potion) {
            std::printf(" autocalc=%d", p->autoCalc ? 1 : 0);
            printEffects(p->effects);
        }
        if (const auto& g = b.ingredient)
            for (int k = 0; k < 4; ++k) std::printf(" [%d %d %d]", g->effects[k], g->skills[k], g->attributes[k]);
        if (b.apparatusType) std::printf(" type=%d", *b.apparatusType);
        if (const auto& m = b.misc) std::printf(" flags=0x%x", m->flags);
        if (const auto& l = b.light) std::printf(" time=%d radius=%d flags=0x%x", l->time, l->radius, l->flags);
        if (const auto& c = b.container) {
            std::printf(" capacity=%g flags=0x%x", c->capacity, c->flags);
            for (const auto& [n, id] : c->contents) std::printf(" %dx%s", n, id.c_str());
        }
        if (const auto& l = b.leveled) {
            std::printf(" flags=0x%x none=%d", l->flags, l->chanceNone);
            for (const auto& e : l->entries) std::printf(" %s@%d", e.id.c_str(), e.level);
        }
        std::printf("\n");
    }
    if (total > shown) std::printf("... %d of %d shown\n", shown, total);
    return 0;
}

// character <file>...: races, classes, birthsigns and skills for character creation, and a sample
// starting character (spec §4.5, §4.15, §4.18, §4.19).
static int cmdCharacter(int argc, char** argv) {
    namespace ch = ash::character;
    WorldDatabase db;
    for (int i = 0; i < argc; ++i) {
        std::string err;
        if (!db.addFile(argv[i], err)) {
            std::fprintf(stderr, "%s\n", err.c_str());
            return 1;
        }
    }
    auto attrs = [](const int32_t (&a)[2]) { return std::to_string(a[0]) + "/" + std::to_string(a[1]); };
    std::vector<const RaceData*> races;
    for (const auto& [id, r] : db.races()) races.push_back(&r);
    std::sort(races.begin(), races.end(), [](auto* a, auto* b) { return a->id < b->id; });
    for (const RaceData* r : races) {
        std::printf("race %s \"%s\" flags=0x%x height=%g/%g weight=%g/%g\n  attributes(m/f):", r->id.c_str(), r->name.c_str(),
                    r->flags, r->height[0], r->height[1], r->weight[0], r->weight[1]);
        for (int a = 0; a < 8; ++a) std::printf(" %s=%s", ch::attributeName(a), attrs(r->attributes[a]).c_str());
        std::printf("\n  skills:");
        for (const auto& [s, b] : r->skillBonuses) std::printf(" %s+%d", ch::skillName(s), b);
        std::printf("\n  spells:");
        for (const std::string& s : r->spells) {
            const SpellData* sp = db.findSpell(s);
            std::printf(" %s(type %d)", s.c_str(), sp ? sp->type : -1);
        }
        std::printf("\n");
    }
    std::vector<const ClassData*> classes;
    for (const auto& [id, k] : db.classes()) classes.push_back(&k);
    std::sort(classes.begin(), classes.end(), [](auto* a, auto* b) { return a->id < b->id; });
    for (const ClassData* k : classes) {
        std::printf("class %s \"%s\" playable=%u spec=%s attributes=%s,%s services=0x%x\n  major:", k->id.c_str(), k->name.c_str(),
                    k->playable, ch::specializationName(k->specialization), ch::attributeName(k->attributes[0]),
                    ch::attributeName(k->attributes[1]), k->services);
        for (int32_t s : k->majorSkills()) std::printf(" %s;", ch::skillName(s));
        std::printf("\n  minor:");
        for (int32_t s : k->minorSkills()) std::printf(" %s;", ch::skillName(s));
        std::printf("\n");
    }
    std::vector<const BirthsignData*> signs;
    for (const auto& [id, b] : db.birthsigns()) signs.push_back(&b);
    std::sort(signs.begin(), signs.end(), [](auto* a, auto* b) { return a->id < b->id; });
    for (const BirthsignData* b : signs) {
        std::printf("birthsign %s \"%s\" texture=%s\n  spells:", b->id.c_str(), b->name.c_str(), b->texture.c_str());
        for (const std::string& s : b->spells) {
            const SpellData* sp = db.findSpell(s);
            std::printf(" %s(type %d", s.c_str(), sp ? sp->type : -1);
            if (sp)
                for (const MagicEffect& e : sp->effects) std::printf(" e%d:%d-%d", e.effect, e.magnitudeMin, e.magnitudeMax);
            std::printf(")");
        }
        std::printf("\n");
    }
    for (const SkillData& s : db.skills())
        std::printf("skill %2d %-13s attribute=%s spec=%s use=%g,%g,%g,%g\n", s.index, ch::skillName(s.index),
                    ch::attributeName(s.attribute), ch::specializationName(s.specialization), s.useValues[0], s.useValues[1],
                    s.useValues[2], s.useValues[3]);
    std::printf("fPCbaseMagickaMult=%g\n", db.gameFloat("fPCbaseMagickaMult", -1));
    std::printf("playable: %zu races, %zu classes, %zu birthsigns\n", ch::playableRaces(db).size(), ch::playableClasses(db).size(),
                ch::birthsigns(db).size());
    const auto pcs = ch::playableClasses(db);
    const auto sgs = ch::birthsigns(db);
    const std::string cls = db.findClass("Warrior") ? "Warrior" : (pcs.empty() ? "" : pcs.front()->id);
    const std::string sign = db.findBirthsign("Lady's Favor") ? "Lady's Favor" : (sgs.empty() ? "" : sgs.front()->id);
    const ch::Character c = ch::makeCharacter(db, "Sample", "Dark Elf", false, cls, sign);
    std::printf("sample: %s %s %s %s level %d health %d magicka %d fatigue %d\n  attributes:", c.race.c_str(),
                c.female ? "female" : "male", c.classId.c_str(), c.birthsign.c_str(), c.level, c.health, c.magicka, c.fatigue);
    for (int a = 0; a < ch::AttributeCount; ++a) std::printf(" %s=%d", ch::attributeName(a), c.attributes[a]);
    std::printf("\n  skills:");
    for (int s = 0; s < ch::kSkillCount; ++s) std::printf(" %s=%d;", ch::skillName(s), c.skills[s]);
    std::printf("\n  spells:");
    for (const std::string& s : c.spells) std::printf(" %s;", s.c_str());
    std::printf("\n");
    return 0;
}


// combat <file>... [actor id]: an actor's combat Stats and sample hits (spec/rules.md); with no actor id,
// the mudcrab, an Imperial Guard and Fargoth. The last argument is an actor id when it is not a file.
static int cmdCombat(int argc, char** argv) {
    namespace cb = ash::combat;
    namespace ch = ash::character;
    WorldDatabase db;
    std::vector<std::string> actors;
    for (int i = 0; i < argc; ++i) {
        const std::string a = argv[i];
        const std::string lower = toLowerAscii(a);
        if (lower.size() < 4 || (lower.substr(lower.size() - 4) != ".esm" && lower.substr(lower.size() - 4) != ".esp")) {
            actors.push_back(a);
            continue;
        }
        std::string err;
        if (!db.addFile(a, err)) {
            std::fprintf(stderr, "%s\n", err.c_str());
            return 1;
        }
    }
    if (actors.empty()) actors = {"mudcrab", "imperial guard", "fargoth"};
    for (const char* g : {"iCrimeTresspass", "iCrimePickPocket", "iCrimeAttack", "iCrimeKilling", "iCrimeThreshold",
                          "iCrimeThresholdMultiplier", "iDaysinPrisonMod", "iBaseArmorSkill", "iHelmWeight", "iCuirassWeight",
                          "iPauldronWeight", "iGauntletWeight", "iGreavesWeight", "iBootsWeight", "iShieldWeight"})
        std::printf("%s=%d\n", g, db.gameInt(g, -1));
    for (const char* g : {"fCrimeStealing", "fCrimeGoldDiscountMult", "fCrimeGoldTurnInMult", "fUnarmoredBase1", "fUnarmoredBase2",
                          "fLightMaxMod", "fMedMaxMod", "fCombatArmorMinMult", "fDamageStrengthBase", "fDamageStrengthMult",
                          "fFatigueAttackBase", "fWeaponFatigueMult", "fFatigueReturnBase", "fFatigueReturnMult",
                          "fMinHandToHandMult", "fMaxHandToHandMult", "fHandtoHandHealthPer", "fNPCbaseMagickaMult",
                          "fLevelUpHealthEndMult", "fMajorSkillBonus", "fMinorSkillBonus", "fMiscSkillBonus", "fSpecialSkillBonus"})
        std::printf("%s=%g\n", g, db.gameFloat(g, -1));
    const BaseObject* dagger = db.findBase("iron dagger");
    const BaseObject* longsword = db.findBase("silver longsword");
    for (const std::string& id : actors) {
        const BaseObject* o = db.findBase(id);
        if (!o || !o->actor) {
            std::printf("%s: not an actor\n", id.c_str());
            continue;
        }
        const cb::Stats s = cb::statsFor(db, *o);
        std::printf("%s %s \"%s\" level %d%s health %g magicka %g fatigue %g ai hello=%d fight=%d flee=%d alarm=%d services=0x%x\n",
                    baseTypeName(o->type), o->id.c_str(), o->name.c_str(), s.level,
                    o->actor->creature ? "" : (o->actor->stats.autoCalc ? " (autocalc)" : " (NPDT 52)"), s.maxHealth, s.maxMagicka,
                    s.maxFatigue, s.ai.hello, s.ai.fight, s.ai.flee, s.ai.alarm, s.ai.services);
        if (o->actor->creature)
            std::printf("  creature type %d soul %d combat/magic/stealth %d/%d/%d gold %d attacks %d-%d %d-%d %d-%d\n",
                        o->actor->creature->type, o->actor->creature->soul, o->actor->creature->combat, o->actor->creature->magic,
                        o->actor->creature->stealth, o->actor->creature->gold, s.creatureAttacks[0][0], s.creatureAttacks[0][1],
                        s.creatureAttacks[1][0], s.creatureAttacks[1][1], s.creatureAttacks[2][0], s.creatureAttacks[2][1]);
        std::printf("  attributes:");
        for (int a = 0; a < ch::AttributeCount; ++a) std::printf(" %s=%d", ch::attributeName(a), s.attributes[a]);
        std::printf("\n  skills:");
        for (int k = 0; k < ch::kSkillCount; ++k) std::printf(" %s=%d;", ch::skillName(k), s.skills[k]);
        std::printf("\n  armour rating (nothing worn) %.2f, regen %.2f/s, swing cost %.2f\n", cb::armorRating(db, s, {}),
                    cb::fatigueRegenPerSecond(s), cb::swingFatigueCost(s, nullptr, 1));
        for (float swing : {0.0f, 0.5f, 1.0f}) {
            const cb::Hit h2h = cb::meleeHit(s, nullptr, cb::AttackType::Chop, swing);
            std::printf("  swing %.1f: unarmed %.2f hp / %.2f fat%s", swing, h2h.damage, h2h.fatigueDamage, h2h.knockdown ? " KD" : "");
            for (const BaseObject* w : {dagger, longsword})
                if (w) {
                    const cb::Hit h = cb::meleeHit(s, w, cb::AttackType::Slash, swing);
                    std::printf(", %s slash %.2f%s", w->id.c_str(), h.damage, h.knockdown ? " KD" : "");
                }
            std::printf("\n");
        }
    }
    return 0;
}

int cmdScriptTools(const std::string& cmd, int argc, char** argv);
int cmdInventoryTools(const std::string& cmd, int argc, char** argv);

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: esmdump stats|cells|cell|refnums|world|layout|items|character|combat|scripts|scriptfuncs|inv-* <args>\n");
        return 2;
    }
    std::string cmd = argv[1];
    if (cmd == "stats") return cmdStats(argc - 2, argv + 2);
    if (cmd == "cells") return cmdCells(argv[2]);
    if (cmd == "layout" && argc >= 4) return cmdLayout(argv[2], argv[3]);
    if (cmd == "items" && argc >= 4)
        return cmdItems(argv[2], argv[3], argc >= 5 ? toLowerAscii(argv[4]) : "", argc >= 6 ? std::atoi(argv[5]) : 1000000);
    if (cmd == "cell" && argc >= 4) return cmdCell(argv[2], argv[3]);
    if (cmd == "refnums" && argc >= 4) return cmdRefnums(argv[2], argv[3]);
    if (cmd == "records" && argc >= 4) {
        // records <esm> <TYPE> [id substring] [max]: every subrecord of matching records, as text when
        // printable, otherwise hex (first 64 bytes).
        EsmFile f;
        EsmError e;
        if (!f.load(argv[2], e)) return 1;
        const std::string type = argv[3];
        const std::string filter = argc >= 5 ? toLowerAscii(argv[4]) : "";
        int max = argc >= 6 ? std::atoi(argv[5]) : 20, shown = 0;
        for (const Record& r : f.records()) {
            if (fourccToString(r.tag) != type) continue;
            if (!filter.empty() && toLowerAscii(r.id()).find(filter) == std::string::npos) continue;
            if (shown++ >= max) break;
            std::printf("%s '%s' flags=0x%x\n", type.c_str(), std::string(r.id()).c_str(), r.flags);
            for (const Subrecord& s : r.subrecords()) {
                bool text = !s.data.empty();
                for (size_t i = 0; i < s.data.size(); ++i) {
                    uint8_t c = s.data[i];
                    if (!(c >= 32 && c < 127) && !(c == 0 && i + 1 == s.data.size())) { text = false; break; }
                }
                std::printf("  %s (%zu) ", fourccToString(s.tag).c_str(), s.data.size());
                if (text) std::printf("\"%s\"", std::string(s.str()).c_str());
                else for (size_t i = 0; i < s.data.size() && i < 64; ++i) std::printf("%02x ", s.data[i]);
                std::printf("\n");
            }
        }
        return 0;
    }
    if (cmd == "heights" && argc >= 7) {
        // heights <esm> <cellX> <cellY> <vx> <vy>: world heights (raw * scale) in a 7x7 window.
        std::string err;
        WorldDatabase db;
        if (!db.addFile(argv[2], err)) return 1;
        const MergedLand* ml = db.findLand(std::atoi(argv[3]), std::atoi(argv[4]));
        if (!ml) return 1;
        auto h = accumulateHeights(ml->land);
        int vx = std::atoi(argv[5]), vy = std::atoi(argv[6]);
        for (int y = vy + 3; y >= vy - 3; --y) {
            for (int x = vx - 3; x <= vx + 3; ++x)
                if (x >= 0 && y >= 0 && x < kLandVerts && y < kLandVerts) std::printf("%7.0f", h[size_t(y) * kLandVerts + x] * kLandHeightScale);
            std::printf("\n");
        }
        return 0;
    }
    if (int rc = cmdScriptTools(cmd, argc - 2, argv + 2); rc >= 0) return rc;
    if (int rc = cmdInventoryTools(cmd, argc - 2, argv + 2); rc >= 0) return rc;
    if (cmd == "world") return cmdWorld(argc - 2, argv + 2);
    if (cmd == "character") return cmdCharacter(argc - 2, argv + 2);
    if (cmd == "combat") return cmdCombat(argc - 2, argv + 2);
    if (cmd == "framing") return cmdFraming(argv[2]);
    std::fprintf(stderr, "unknown command\n");
    return 2;
}
