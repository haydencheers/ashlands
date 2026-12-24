// esmdump inventory commands (docs/inventory.md). Read-only surveys of what the masters use; every
// command takes the files in load order (Morrowind.esm Tribunal.esm Bloodmoon.esm) and prints markdown.
//   esmdump inv-records    <file>...   record counts per file
//   esmdump inv-scripts    <file>...   script functions: uses, distinct scripts / result fragments, uses per file
//   esmdump inv-conditions <file>...   INFO filters and SCVR conditions: counts per kind / function, per file
//   esmdump inv-textvars   <file>...   %Name and ^Name tokens in dialogue, journal, books, scripts, GMSTs
//   esmdump inv-magic      <file>...   magic effects used by spells, enchantments, potions, ingredients
//   esmdump inv-items      <file>...   item records and placed-reference features (locks, traps, owners, souls)
//   esmdump inv-ai         <file>...   AI packages, AI settings, services bits, travel destinations, path grids
//   esmdump inv-world      <file>...   cells, regions, weather, sound generators, character records
//   esmdump inv-globals    <file>...   GMST categories, GLOB references from scripts and dialogue
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "ash/dialogue/Dialogue.h"
#include "ash/esm/EsmFile.h"
#include "ash/esm/WorldRecords.h"
#include "ash/script/Functions.h"
#include "ash/script/Parser.h"
#include "ash/script/Script.h"

using namespace ash::esm;

namespace {

constexpr size_t kMaxFiles = 3;
using PerFile = std::array<size_t, kMaxFiles>;

bool loadAll(int argc, char** argv, std::vector<EsmFile>& files) {
    files.resize(size_t(argc));
    for (int i = 0; i < argc; ++i) {
        EsmError e;
        if (!files[size_t(i)].load(argv[i], e)) {
            std::fprintf(stderr, "%s: %s\n", argv[i], e.message.c_str());
            return false;
        }
    }
    if (files.size() > kMaxFiles) {
        std::fprintf(stderr, "at most %zu files\n", kMaxFiles);
        return false;
    }
    return true;
}

std::string fileHeader(const std::vector<EsmFile>& files) {
    std::string s;
    for (const EsmFile& f : files) s += " | " + f.fileName();
    return s;
}
std::string fileSep(const std::vector<EsmFile>& files) {
    std::string s;
    for (size_t i = 0; i < files.size(); ++i) s += "|---";
    return s;
}
std::string perFile(const PerFile& p, size_t n) {
    std::string s;
    for (size_t i = 0; i < n; ++i) s += " | " + std::to_string(p[i]);
    return s;
}
size_t total(const PerFile& p) { return p[0] + p[1] + p[2]; }

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(uint8_t(c)));
    return s;
}

// ---- inv-records --------------------------------------------------------------------------------

int cmdRecords(std::vector<EsmFile>& files) {
    std::map<std::string, PerFile> counts;
    for (size_t i = 0; i < files.size(); ++i)
        for (const Record& r : files[i].records()) counts[fourccToString(r.tag)][i]++;
    std::printf("| Record%s | Total |\n|---%s|---|\n", fileHeader(files).c_str(), fileSep(files).c_str());
    for (auto& [k, v] : counts) std::printf("| %s%s | %zu |\n", k.c_str(), perFile(v, files.size()).c_str(), total(v));
    return 0;
}

// ---- inv-scripts ----------------------------------------------------------------------------------

struct ScriptItem {
    size_t file = 0;
    std::string label;
    std::string source;
    bool fragment = false;
};

void collectScripts(std::vector<EsmFile>& files, std::vector<ScriptItem>& out) {
    for (size_t i = 0; i < files.size(); ++i) {
        std::string topic;
        for (const Record& r : files[i].records()) {
            if (r.tag == fourcc("SCPT")) {
                ash::script::ScriptRecord s;
                if (ash::script::decodeScript(r, s)) out.push_back({i, s.id, s.source, false});
            } else if (r.tag == fourcc("DIAL")) {
                topic = std::string(r.id());
            } else if (r.tag == fourcc("INFO")) {
                std::string inam;
                for (const Subrecord& s : r.subrecords()) {
                    if (s.tag == fourcc("INAM")) inam = std::string(s.str());
                    if (s.tag == fourcc("BNAM")) {
                        std::string src(reinterpret_cast<const char*>(s.data.data()), s.data.size());
                        while (!src.empty() && src.back() == '\0') src.pop_back();
                        out.push_back({i, topic + "/" + inam, src, true});
                    }
                }
            }
        }
    }
}

ash::script::ParseResult parseItem(const ScriptItem& it) {
    return it.fragment ? ash::script::parseFragment(it.source) : ash::script::parseScript(it.source);
}

int cmdScripts(std::vector<EsmFile>& files) {
    std::vector<ScriptItem> items;
    collectScripts(files, items);
    struct Use {
        std::string spelling;
        size_t uses = 0, scripts = 0, fragments = 0;
        PerFile byFile{};
        bool known = false;
    };
    std::map<std::string, Use> uses;
    size_t parsed = 0, failed = 0, nScripts = 0, nFragments = 0;
    for (const ScriptItem& it : items) {
        ash::script::ParseResult r = parseItem(it);
        (it.fragment ? nFragments : nScripts)++;
        if (!r.ok) { ++failed; continue; }
        ++parsed;
        std::set<std::string> here;
        ash::script::forEachCall(r.script.body, [&](const ash::script::Expr& call, bool) {
            std::string k = lower(call.text);
            Use& u = uses[k];
            if (const ash::script::FunctionSig* sig = ash::script::findFunction(call.text)) { u.spelling = sig->name; u.known = true; }
            else if (u.spelling.empty()) u.spelling = call.text;
            u.uses++;
            u.byFile[it.file]++;
            here.insert(k);
        });
        for (const std::string& k : here) (it.fragment ? uses[k].fragments : uses[k].scripts)++;
    }
    std::printf("scripts %zu, result fragments %zu, parsed %zu, failed %zu, distinct functions %zu\n\n", nScripts, nFragments, parsed,
                failed, uses.size());
    std::vector<std::pair<size_t, std::string>> sorted;
    for (auto& [k, u] : uses) sorted.push_back({u.uses, k});
    std::sort(sorted.begin(), sorted.end(), [](auto& a, auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
    std::printf("| Function | Uses | Scripts | Results%s | In table |\n|---|---|---|---%s|---|\n", fileHeader(files).c_str(), fileSep(files).c_str());
    for (auto& [n, k] : sorted) {
        const Use& u = uses[k];
        std::printf("| %s | %zu | %zu | %zu%s | %s |\n", u.spelling.c_str(), u.uses, u.scripts, u.fragments, perFile(u.byFile, files.size()).c_str(),
                    u.known ? "yes" : "no");
    }
    return 0;
}

// ---- inv-conditions -----------------------------------------------------------------------------

const char* kindName(ash::dialogue::ConditionKind k) {
    using K = ash::dialogue::ConditionKind;
    switch (k) {
        case K::Function: return "Function";
        case K::Global: return "Global";
        case K::Local: return "Local";
        case K::Journal: return "Journal";
        case K::Item: return "Item";
        case K::Dead: return "Dead";
        case K::NotId: return "Not ID";
        case K::NotFaction: return "Not Faction";
        case K::NotClass: return "Not Class";
        case K::NotRace: return "Not Race";
        case K::NotCell: return "Not Cell";
        case K::NotLocal: return "Not Local";
    }
    return "?";
}

int cmdConditions(std::vector<EsmFile>& files) {
    std::map<std::string, PerFile> kinds, functions, headers;
    std::map<std::string, std::set<std::string>> distinctNames;  // kind -> names
    size_t infos = 0, bad = 0;
    for (size_t i = 0; i < files.size(); ++i) {
        for (const Record& r : files[i].records()) {
            if (r.tag != fourcc("INFO")) continue;
            ash::dialogue::Response resp;
            std::string err;
            if (!ash::dialogue::decodeResponse(r, resp, &err)) { ++bad; continue; }
            ++infos;
            headers["INFO records"][i]++;
            if (!resp.actor.empty()) headers["Speaker ID (ONAM)"][i]++;
            if (!resp.race.empty()) headers["Speaker race (RNAM)"][i]++;
            if (!resp.cls.empty()) headers["Speaker class (CNAM)"][i]++;
            if (!resp.faction.empty()) headers["Speaker faction (FNAM)"][i]++;
            if (!resp.cell.empty()) headers["Speaker cell (ANAM)"][i]++;
            if (!resp.pcFaction.empty()) headers["PC faction (DNAM)"][i]++;
            if (resp.npcRank >= 0) headers["Speaker rank"][i]++;
            if (resp.pcRank >= 0) headers["PC rank"][i]++;
            if (resp.gender >= 0) headers["Speaker sex"][i]++;
            if (resp.type != ash::dialogue::TopicType::Journal && resp.disposition > 0) headers["Minimum disposition"][i]++;
            if (!resp.sound.empty()) headers["Voice file (SNAM)"][i]++;
            if (!resp.result.empty()) headers["Result script (BNAM)"][i]++;
            if (resp.questName) headers["Quest name (QSTN)"][i]++;
            if (resp.questFinished) headers["Quest finished (QSTF)"][i]++;
            if (resp.questRestart) headers["Quest restart (QSTR)"][i]++;
            for (const auto& c : resp.conditions) {
                kinds[kindName(c.kind)][i]++;
                if (c.kind == ash::dialogue::ConditionKind::Function) {
                    char buf[96];
                    std::snprintf(buf, sizeof buf, "%02u %s", unsigned(c.function), ash::dialogue::functionName(c.function));
                    functions[buf][i]++;
                } else {
                    distinctNames[kindName(c.kind)].insert(lower(c.name));
                }
            }
        }
    }
    std::printf("INFO records %zu (undecodable %zu)\n\n", infos, bad);
    std::printf("| Header filter / field%s | Total |\n|---%s|---|\n", fileHeader(files).c_str(), fileSep(files).c_str());
    for (auto& [k, v] : headers) std::printf("| %s%s | %zu |\n", k.c_str(), perFile(v, files.size()).c_str(), total(v));
    std::printf("\n| Condition kind%s | Total | Distinct names |\n|---%s|---|---|\n", fileHeader(files).c_str(), fileSep(files).c_str());
    for (auto& [k, v] : kinds)
        std::printf("| %s%s | %zu | %zu |\n", k.c_str(), perFile(v, files.size()).c_str(), total(v), distinctNames[k].size());
    std::printf("\n| Function code%s | Total |\n|---%s|---|\n", fileHeader(files).c_str(), fileSep(files).c_str());
    for (auto& [k, v] : functions) std::printf("| %s%s | %zu |\n", k.c_str(), perFile(v, files.size()).c_str(), total(v));
    return 0;
}

// ---- inv-textvars ---------------------------------------------------------------------------------

int cmdTextVars(std::vector<EsmFile>& files) {
    // token -> source -> count
    std::map<std::string, std::map<std::string, size_t>> tokens;
    std::map<std::string, PerFile> tokenFiles;
    std::set<std::string> sources;
    auto scan = [&](std::string_view text, const std::string& source, size_t file) {
        for (size_t p = 0; p < text.size(); ++p) {
            char c = text[p];
            if (c != '%' && c != '^') continue;
            size_t q = p + 1;
            while (q < text.size() && (std::isalnum(uint8_t(text[q])) || text[q] == '_')) ++q;
            if (q > p + 1 && std::isdigit(uint8_t(text[p + 1]))) continue;  // "%1": not a token
            if (q == p + 1) continue;
            std::string tok = std::string(1, c) + lower(std::string(text.substr(p + 1, q - p - 1)));
            tokens[tok][source]++;
            tokenFiles[tok][file]++;
            sources.insert(source);
        }
    };
    for (size_t i = 0; i < files.size(); ++i) {
        bool journal = false;
        for (const Record& r : files[i].records()) {
            if (r.tag == fourcc("DIAL")) {
                auto d = r.find(fourcc("DATA"));
                journal = d && !d->data.empty() && d->data[0] == 4;
            } else if (r.tag == fourcc("INFO")) {
                if (auto n = r.find(fourcc("NAME"))) scan(std::string_view(reinterpret_cast<const char*>(n->data.data()), n->data.size()), journal ? "journal" : "dialogue", i);
            } else if (r.tag == fourcc("BOOK")) {
                if (auto t = r.find(fourcc("TEXT"))) scan(std::string_view(reinterpret_cast<const char*>(t->data.data()), t->data.size()), "book", i);
            } else if (r.tag == fourcc("SCPT")) {
                ash::script::ScriptRecord s;
                if (!ash::script::decodeScript(r, s)) continue;
                // Only text inside quotes (MessageBox / Say text).
                bool in = false;
                size_t start = 0;
                for (size_t p = 0; p < s.source.size(); ++p) {
                    if (s.source[p] == '\n') in = false;
                    if (s.source[p] != '"') continue;
                    if (in) scan(std::string_view(s.source).substr(start, p - start), "script string", i);
                    else start = p + 1;
                    in = !in;
                }
            } else if (r.tag == fourcc("GMST")) {
                if (auto t = r.find(fourcc("STRV"))) scan(std::string_view(reinterpret_cast<const char*>(t->data.data()), t->data.size()), "GMST", i);
            }
        }
    }
    std::printf("| Token");
    for (auto& s : sources) std::printf(" | %s", s.c_str());
    std::printf("%s |\n|---", fileHeader(files).c_str());
    for (size_t k = 0; k < sources.size(); ++k) std::printf("|---");
    std::printf("%s|\n", fileSep(files).c_str());
    for (auto& [tok, bySource] : tokens) {
        std::printf("| %s", tok.c_str());
        for (auto& s : sources) std::printf(" | %zu", bySource.count(s) ? bySource.at(s) : 0);
        std::printf("%s |\n", perFile(tokenFiles[tok], files.size()).c_str());
    }
    return 0;
}

// ---- inv-magic -------------------------------------------------------------------------------------

int cmdMagic(std::vector<EsmFile>& files) {
    // Effect names: the GMST strings named sEffect<Name> appear in effect-index order in Morrowind.esm (I: 137 of
    // them for MGEF indices 0..136; Tribunal and Bloodmoon add sEffectSummonFabricant, sEffectSummonCreature01..05
    // for 137..142).
    // The label is the GMST text (the last file wins), else the GMST name without "sEffect".
    std::vector<std::string> names;
    std::map<std::string, size_t> seen;
    for (EsmFile& f : files)
        for (const Record& r : f.records()) {
            if (r.tag != fourcc("GMST")) continue;
            std::string n(r.id());
            if (n.size() <= 7 || n.compare(0, 7, "sEffect") != 0 || n == "sEffects") continue;
            auto it = seen.find(lower(n));
            if (it == seen.end()) { it = seen.emplace(lower(n), names.size()).first; names.push_back(n.substr(7)); }
            if (auto v = r.find(fourcc("STRV")); v && !v->str().empty()) names[it->second] = toUtf8(v->str());
        }
    struct Row {
        std::map<std::string, size_t> by;
        PerFile files{};
        std::set<std::string> ranges;
    };
    std::map<int, Row> rows;
    std::map<std::string, PerFile> recordKinds;
    PerFile mgef{};
    static const char* kSpellTypes[] = {"spell", "ability", "blight", "disease", "curse", "power"};
    static const char* kEnchTypes[] = {"ench once", "ench strike", "ench used", "ench constant"};
    static const char* kRanges[] = {"self", "touch", "target"};
    auto add = [&](int effect, const std::string& col, size_t file, int range) {
        Row& r = rows[effect];
        r.by[col]++;
        r.files[file]++;
        if (range >= 0 && range < 3) r.ranges.insert(kRanges[range]);
    };
    for (size_t i = 0; i < files.size(); ++i)
        for (const Record& r : files[i].records()) {
            if (r.tag == fourcc("MGEF")) mgef[i]++;
            if (r.tag == fourcc("SPEL")) {
                SpellData s;
                if (!decodeSpell(r, s)) continue;
                std::string t = s.type >= 0 && s.type < 6 ? kSpellTypes[s.type] : "spell?";
                recordKinds["SPEL " + t][i]++;
                for (auto& e : s.effects) add(e.effect, t, i, e.range);
            } else if (r.tag == fourcc("ENCH")) {
                EnchantmentData en;
                if (!decodeEnchantment(r, en)) continue;
                std::string t = en.type >= 0 && en.type < 4 ? kEnchTypes[en.type] : "ench?";
                recordKinds["ENCH " + t.substr(5)][i]++;
                for (auto& e : en.effects) add(e.effect, t, i, e.range);
            } else if (r.tag == fourcc("ALCH") || r.tag == fourcc("INGR")) {
                BaseObject b;
                if (!decodeBaseObject(r, b)) continue;
                if (b.potion) {
                    recordKinds["ALCH"][i]++;
                    for (auto& e : b.potion->effects) add(e.effect, "potion", i, e.range);
                }
                if (b.ingredient) {
                    recordKinds["INGR"][i]++;
                    for (int e : b.ingredient->effects)
                        if (e >= 0) add(e, "ingredient", i, -1);
                }
            }
        }
    const std::vector<std::string> cols = {"spell", "ability", "blight", "disease", "curse", "power", "ench once", "ench strike",
                                           "ench used", "ench constant", "potion", "ingredient"};
    std::printf("MGEF records%s\n\n", perFile(mgef, files.size()).c_str());
    std::printf("| Record kind%s | Total |\n|---%s|---|\n", fileHeader(files).c_str(), fileSep(files).c_str());
    for (auto& [k, v] : recordKinds) std::printf("| %s%s | %zu |\n", k.c_str(), perFile(v, files.size()).c_str(), total(v));
    std::printf("\n| # | Effect");
    for (auto& c : cols) std::printf(" | %s", c.c_str());
    std::printf(" | Total | Ranges%s |\n|---|---", fileHeader(files).c_str());
    for (size_t k = 0; k < cols.size(); ++k) std::printf("|---");
    std::printf("|---|---%s|\n", fileSep(files).c_str());
    size_t unused = 0;
    for (int e = 0; e < int(names.size()); ++e) {
        auto it = rows.find(e);
        if (it == rows.end()) {
            ++unused;
            std::printf("| %d | %s", e, names[size_t(e)].c_str());
            for (size_t k = 0; k < cols.size(); ++k) std::printf(" | ");
            std::printf(" | 0 | %s |\n", std::string(files.size() * 3, ' ').c_str());
            continue;
        }
        const Row& r = it->second;
        std::printf("| %d | %s", e, names[size_t(e)].c_str());
        size_t t = 0;
        for (auto& c : cols) {
            size_t n = r.by.count(c) ? r.by.at(c) : 0;
            t += n;
            if (n) std::printf(" | %zu", n); else std::printf(" | ");
        }
        std::string rg;
        for (auto& x : r.ranges) rg += (rg.empty() ? "" : ", ") + x;
        std::printf(" | %zu | %s%s |\n", t, rg.c_str(), perFile(r.files, files.size()).c_str());
    }
    for (auto& [e, r] : rows)
        if (e < 0 || e >= int(names.size())) std::printf("| %d | (no name) | ... | %zu |\n", e, total(r.files));
    std::printf("\neffects named %zu, used %zu, unused %zu\n", names.size(), rows.size(), unused);
    return 0;
}

// ---- inv-items -------------------------------------------------------------------------------------

int cmdItems(std::vector<EsmFile>& files) {
    std::map<std::string, PerFile> base, refs;
    std::map<std::string, size_t> leveledFlags;
    for (size_t i = 0; i < files.size(); ++i)
        for (const Record& r : files[i].records()) {
            if (r.tag == fourcc("CELL")) {
                Cell c;
                EsmError err;
                if (!decodeCell(r, c, err)) continue;
                for (const CellRef& ref : c.refs) {
                    refs["references"][i]++;
                    if (ref.persistent) refs["persistent"][i]++;
                    if (ref.lockLevel && *ref.lockLevel > 0) refs["locked (FLTV > 0)"][i]++;
                    if (!ref.key.empty()) refs["has key (KNAM)"][i]++;
                    if (!ref.trap.empty()) refs["trapped (TNAM)"][i]++;
                    if (!ref.owner.empty()) refs["owned by NPC (ANAM)"][i]++;
                    if (!ref.ownerGlobal.empty()) refs["owner global (BNAM)"][i]++;
                    if (!ref.faction.empty()) refs["owned by faction (CNAM)"][i]++;
                    if (ref.factionRank >= 0) refs["faction rank (INDX)"][i]++;
                    if (!ref.soul.empty()) refs["soul (XSOL)"][i]++;
                    if (ref.charge) refs["enchant charge (XCHG)"][i]++;
                    if (ref.health) refs["health / uses (INTV)"][i]++;
                    if (ref.count && *ref.count != 1) refs["stack count (NAM9 != 1)"][i]++;
                    if (ref.door) refs[ref.door->cell.empty() ? "door to exterior (DODT)" : "door to interior (DODT+DNAM)"][i]++;
                    if (ref.scale != 1.0f) refs["scaled (XSCL)"][i]++;
                    if (!ref.unknown.empty()) refs["other subrecords kept raw"][i]++;
                }
                continue;
            }
            auto bt = baseTypeForTag(r.tag);
            if (!bt) continue;
            BaseObject b;
            if (!decodeBaseObject(r, b)) { base[fourccToString(r.tag) + " (undecodable)"][i]++; continue; }
            const std::string t = fourccToString(r.tag);
            base[t + " total"][i]++;
            if (!b.script.empty()) base[t + " scripted"][i]++;
            if (b.item && !b.item->enchantment.empty()) base[t + " enchanted"][i]++;
            if (r.tag == fourcc("MISC")) {
                if (b.misc && (b.misc->flags & kMiscKey)) base["MISC key flag"][i]++;
                if (lower(b.id).rfind("misc_soulgem", 0) == 0) base["MISC soul gem (id misc_soulgem*)"][i]++;
                if (lower(b.id).rfind("gold_", 0) == 0) base["MISC gold (id gold_*)"][i]++;
            }
            if (b.book) {
                if (b.book->scroll) base["BOOK scroll"][i]++;
                if (b.book->skill >= 0) base["BOOK skill book"][i]++;
            }
            if (b.light) {
                if (b.light->flags & 0x2) base["LIGH carriable (flag 0x2)"][i]++;  // I
                if (!b.sound.empty()) base["LIGH with sound"][i]++;
            }
            if (b.container) {
                if (b.container->flags & kContainerOrganic) base["CONT organic"][i]++;
                if (b.container->flags & kContainerRespawns) base["CONT respawns"][i]++;
                bool restock = false;
                for (auto& [n, id] : b.container->contents) restock |= n < 0;
                if (restock) base["CONT with restocking entries (count < 0)"][i]++;
                base["CONT item entries"][i] += b.container->contents.size();
            }
            if (b.actor) {
                base[t + " inventory entries"][i] += b.actor->inventory.size();
                bool restock = false;
                for (auto& [n, id] : b.actor->inventory) restock |= n < 0;
                if (restock) base[t + " with restocking entries"][i]++;
                base[t + " spell entries"][i] += b.actor->spells.size();
            }
            if (b.leveled) {
                base[t + " entries"][i] += b.leveled->entries.size();
                if (b.leveled->chanceNone) base[t + " chance none > 0"][i]++;
                leveledFlags[t + " flags " + std::to_string(b.leveled->flags)]++;
            }
            if (b.weapon) {
                static const char* kW[] = {"short blade", "long blade", "long blade 2h", "blunt 1h", "blunt 2h close", "blunt 2h wide",
                                           "spear", "axe 1h", "axe 2h", "bow", "crossbow", "thrown", "arrow", "bolt"};
                base[std::string("WEAP type ") + (b.weapon->type >= 0 && b.weapon->type < 14 ? kW[b.weapon->type] : "?")][i]++;
                if (b.weapon->flags & kWeaponSilver) base["WEAP silver"][i]++;
                if (b.weapon->flags & kWeaponIgnoreResist) base["WEAP ignores normal weapon resistance"][i]++;
            }
            if (b.potion && b.potion->autoCalc) base["ALCH auto-calculated value"][i]++;
        }
    std::printf("| Base record feature%s | Total |\n|---%s|---|\n", fileHeader(files).c_str(), fileSep(files).c_str());
    for (auto& [k, v] : base) std::printf("| %s%s | %zu |\n", k.c_str(), perFile(v, files.size()).c_str(), total(v));
    std::printf("\n| Leveled list flags | Records |\n|---|---|\n");
    for (auto& [k, v] : leveledFlags) std::printf("| %s | %zu |\n", k.c_str(), v);
    std::printf("\n| Placed reference feature (CELL records as stored in each file)%s | Total |\n|---%s|---|\n", fileHeader(files).c_str(),
                fileSep(files).c_str());
    for (auto& [k, v] : refs) std::printf("| %s%s | %zu |\n", k.c_str(), perFile(v, files.size()).c_str(), total(v));
    return 0;
}

// ---- inv-ai ------------------------------------------------------------------------------------------

int cmdAi(std::vector<EsmFile>& files) {
    std::map<std::string, PerFile> rows;
    std::map<int, PerFile> serviceBits, creaFlags, npcFlags;
    std::map<int, std::map<std::string, size_t>> serviceClasses;  // bit -> class/creature id -> count
    std::map<std::string, size_t> wanderIdle;
    for (size_t i = 0; i < files.size(); ++i)
        for (const Record& r : files[i].records()) {
            if (r.tag == fourcc("PGRD")) {
                rows["PGRD path grids"][i]++;
                for (const Subrecord& s : r.subrecords()) {
                    if (s.tag == fourcc("PGRP")) rows["PGRD points"][i] += s.data.size() / 16;
                    if (s.tag == fourcc("PGRC")) rows["PGRD connections"][i] += s.data.size() / 4;
                }
                continue;
            }
            const bool npc = r.tag == fourcc("NPC_"), crea = r.tag == fourcc("CREA");
            if (!npc && !crea) continue;
            const std::string t = npc ? "NPC_" : "CREA";
            rows[t + " records"][i]++;
            std::set<std::string> packs;
            size_t dests = 0;
            uint32_t services = 0, flags = 0;
            std::string cls;
            for (const Subrecord& s : r.subrecords()) {
                const std::string tag = fourccToString(s.tag);
                if (tag == "AI_W" || tag == "AI_T" || tag == "AI_F" || tag == "AI_E" || tag == "AI_A") {
                    rows[t + " package " + tag][i]++;
                    packs.insert(tag);
                    if (tag == "AI_W" && s.data.size() >= 14) {
                        bool any = false;
                        for (size_t k = 6; k < 14; ++k) any |= s.data[k] != 0;
                        wanderIdle[any ? "AI_W with idle chances" : "AI_W without idle chances"]++;
                        if (s.get<int16_t>(0) == 0) wanderIdle["AI_W distance 0 (stands in place)"]++;
                    }
                }
                if (tag == "CNDT") rows[t + " CNDT (escort/follow cell)"][i]++;
                if (tag == "DODT") ++dests;
                if (tag == "AIDT") services = s.get<uint32_t>(8);
                if (tag == "FLAG") flags = s.get<uint32_t>(0);
                if (tag == "CNAM") cls = lower(std::string(s.str()));
                if (tag == "SCRI") rows[t + " scripted"][i]++;
            }
            if (packs.size() > 1) rows[t + " with more than one package kind"][i]++;
            if (packs.empty()) rows[t + " with no package"][i]++;
            if (dests) {
                rows[t + " with travel destinations"][i]++;
                rows[t + " travel destinations (DODT)"][i] += dests;
            }
            if (services) rows[t + " with services"][i]++;
            for (int b = 0; b < 32; ++b)
                if (services & (1u << b)) {
                    serviceBits[b][i]++;
                    serviceClasses[b][npc ? cls : "(creature)"]++;
                }
            for (int b = 0; b < 32; ++b)
                if (flags & (1u << b)) (npc ? npcFlags : creaFlags)[b][i]++;
        }
    std::printf("| AI feature%s | Total |\n|---%s|---|\n", fileHeader(files).c_str(), fileSep(files).c_str());
    for (auto& [k, v] : rows) std::printf("| %s%s | %zu |\n", k.c_str(), perFile(v, files.size()).c_str(), total(v));
    std::printf("\n| AI_W detail | Records |\n|---|---|\n");
    for (auto& [k, v] : wanderIdle) std::printf("| %s | %zu |\n", k.c_str(), v);
    std::printf("\n| AIDT services bit%s | Total | Most common NPC classes |\n|---%s|---|---|\n", fileHeader(files).c_str(), fileSep(files).c_str());
    for (auto& [b, v] : serviceBits) {
        std::vector<std::pair<size_t, std::string>> top;
        for (auto& [c, n] : serviceClasses[b]) top.push_back({n, c});
        std::sort(top.rbegin(), top.rend());
        std::string s;
        for (size_t k = 0; k < top.size() && k < 4; ++k) s += (k ? ", " : "") + top[k].second + " " + std::to_string(top[k].first);
        std::printf("| 0x%x%s | %zu | %s |\n", 1u << b, perFile(v, files.size()).c_str(), total(v), s.c_str());
    }
    std::printf("\n| NPC_ FLAG bit%s | Total |\n|---%s|---|\n", fileHeader(files).c_str(), fileSep(files).c_str());
    for (auto& [b, v] : npcFlags) std::printf("| 0x%x%s | %zu |\n", 1u << b, perFile(v, files.size()).c_str(), total(v));
    std::printf("\n| CREA FLAG bit%s | Total |\n|---%s|---|\n", fileHeader(files).c_str(), fileSep(files).c_str());
    for (auto& [b, v] : creaFlags) std::printf("| 0x%x%s | %zu |\n", 1u << b, perFile(v, files.size()).c_str(), total(v));
    return 0;
}

// ---- inv-world ---------------------------------------------------------------------------------------

int cmdWorld(std::vector<EsmFile>& files) {
    std::map<std::string, PerFile> rows;
    std::map<int, PerFile> cellFlags;
    static const char* kWeather[] = {"clear", "cloudy", "foggy", "overcast", "rain", "thunder", "ash", "blight", "snow", "blizzard"};
    static const char* kGen[] = {"left foot", "right foot", "swim left", "swim right", "moan", "roar", "scream", "land"};
    std::map<std::string, PerFile> weather, gens;
    std::vector<std::string> startScripts;
    for (size_t i = 0; i < files.size(); ++i)
        for (const Record& r : files[i].records()) {
            const std::string tag = fourccToString(r.tag);
            if (tag == "CELL") {
                Cell c;
                EsmError err;
                if (!decodeCell(r, c, err)) continue;
                rows[c.isInterior() ? "CELL interior" : "CELL exterior"][i]++;
                if (c.isInterior() && (c.flags & 0x80)) rows["CELL interior flagged 0x80 (behaves like exterior, I)"][i]++;
                if (!c.isInterior() && !c.name.empty()) rows["CELL exterior with a name"][i]++;
                if (c.isInterior() && c.waterHeight) rows["CELL interior with water height"][i]++;
                for (int b = 0; b < 32; ++b)
                    if (c.flags & (1u << b)) cellFlags[b][i]++;
            } else if (tag == "REGN") {
                Region g;
                if (!decodeRegion(r, g)) continue;
                rows["REGN regions"][i]++;
                if (!g.sleepCreature.empty()) rows["REGN with sleep creature list"][i]++;
                rows["REGN ambient sound entries"][i] += g.sounds.size();
                for (size_t w = 0; w < g.weatherChances.size() && w < 10; ++w)
                    if (g.weatherChances[w]) weather[kWeather[w]][i]++;
            } else if (tag == "SNDG") {
                SoundGenData s;
                if (!decodeSoundGen(r, s)) continue;
                gens[s.type >= 0 && s.type < 8 ? kGen[s.type] : "type " + std::to_string(s.type)][i]++;
                if (s.creature.empty()) gens["(generic, no creature)"][i]++;
            } else if (tag == "SSCR") {
                for (const Subrecord& s : r.subrecords())
                    if (s.tag == fourcc("NAME")) startScripts.push_back(files[i].fileName() + ": " + std::string(s.str()));
            } else if (tag == "RACE") {
                RaceData d;
                if (decodeRace(r, d)) { rows["RACE"][i]++; if (d.flags & kRacePlayable) rows["RACE playable"][i]++; }
            } else if (tag == "CLAS") {
                ClassData d;
                if (decodeClass(r, d)) { rows["CLAS"][i]++; if (d.playable) rows["CLAS playable"][i]++; }
            } else if (tag == "BSGN" || tag == "FACT" || tag == "SKIL" || tag == "SOUN" || tag == "LAND" || tag == "LTEX" || tag == "GLOB" ||
                       tag == "DIAL") {
                rows[tag][i]++;
                if (tag == "DIAL") {
                    auto d = r.find(fourcc("DATA"));
                    static const char* kT[] = {"topic", "voice", "greeting", "persuasion", "journal"};
                    if (d && !d->data.empty() && d->data[0] < 5) rows[std::string("DIAL ") + kT[d->data[0]]][i]++;
                }
            }
        }
    std::printf("| World record / feature%s | Total |\n|---%s|---|\n", fileHeader(files).c_str(), fileSep(files).c_str());
    for (auto& [k, v] : rows) std::printf("| %s%s | %zu |\n", k.c_str(), perFile(v, files.size()).c_str(), total(v));
    std::printf("\n| CELL flag bit%s |\n|---%s|\n", fileHeader(files).c_str(), fileSep(files).c_str());
    for (auto& [b, v] : cellFlags) std::printf("| 0x%x%s |\n", 1u << b, perFile(v, files.size()).c_str());
    std::printf("\n| Weather (regions with chance > 0)%s |\n|---%s|\n", fileHeader(files).c_str(), fileSep(files).c_str());
    for (auto& [k, v] : weather) std::printf("| %s%s |\n", k.c_str(), perFile(v, files.size()).c_str());
    std::printf("\n| SNDG type%s | Total |\n|---%s|---|\n", fileHeader(files).c_str(), fileSep(files).c_str());
    for (auto& [k, v] : gens) std::printf("| %s%s | %zu |\n", k.c_str(), perFile(v, files.size()).c_str(), total(v));
    std::printf("\nStart scripts (SSCR):\n");
    for (auto& s : startScripts) std::printf("- %s\n", s.c_str());
    return 0;
}

// ---- inv-globals -----------------------------------------------------------------------------------

const char* gmstCategory(const std::string& name) {
    const std::string n = lower(name);
    if (!n.empty() && n[0] == 's') {
        if (n.rfind("seffect", 0) == 0) return "text: magic effect names";
        if (n.rfind("sskill", 0) == 0 || n.rfind("sattribute", 0) == 0 || n.rfind("sspecialization", 0) == 0) return "text: skill / attribute names";
        if (n.rfind("smagic", 0) == 0 || n.rfind("sspell", 0) == 0 || n.rfind("senchant", 0) == 0) return "text: magic UI";
        return "text: other UI / messages";
    }
    struct K { const char* key; const char* cat; };
    static const K kKeys[] = {
        {"werewolf", "werewolf"}, {"vampire", "vampire"},
        {"crime", "crime"}, {"bounty", "crime"}, {"pickpocket", "crime"}, {"jail", "crime"}, {"prison", "crime"}, {"alarm", "crime"},
        {"theft", "crime"}, {"trespass", "crime"}, {"murder", "crime"}, {"assault", "crime"}, {"lawful", "crime"}, {"sneak", "stealth"},
        {"pick", "security"}, {"trap", "security"}, {"lock", "security"},
        {"barter", "barter / services"}, {"merc", "barter / services"}, {"travel", "barter / services"}, {"repair", "barter / services"},
        {"training", "barter / services"}, {"trainer", "barter / services"}, {"spellvalue", "barter / services"}, {"spellmak", "barter / services"},
        {"enchant", "magic: enchanting"}, {"soul", "magic: enchanting"},
        {"potion", "magic: alchemy"}, {"ingred", "magic: alchemy"}, {"alchemy", "magic: alchemy"},
        {"magic", "magic"}, {"spell", "magic"}, {"effect", "magic"}, {"resist", "magic"}, {"summon", "magic"}, {"levitat", "magic"},
        {"dispo", "disposition / persuasion"}, {"perdie", "disposition / persuasion"}, {"permin", "disposition / persuasion"},
        {"pertemp", "disposition / persuasion"}, {"bribe", "disposition / persuasion"}, {"intimidate", "disposition / persuasion"},
        {"taunt", "disposition / persuasion"}, {"admire", "disposition / persuasion"}, {"persuasion", "disposition / persuasion"},
        {"reaction", "disposition / persuasion"}, {"rep", "disposition / persuasion"},
        {"combat", "combat"}, {"damage", "combat"}, {"weapon", "combat"}, {"knock", "combat"}, {"block", "combat"}, {"handto", "combat"},
        {"projectile", "combat"}, {"swing", "combat"}, {"hit", "combat"}, {"armor", "combat"}, {"fight", "combat / AI"}, {"flee", "combat / AI"},
        {"attack", "combat"}, {"critical", "combat"}, {"thrown", "combat"}, {"arrow", "combat"}, {"stagger", "combat"},
        {"level", "leveling / skills"}, {"skill", "leveling / skills"}, {"attrib", "leveling / skills"}, {"luck", "leveling / skills"},
        {"jump", "movement"}, {"swim", "movement"}, {"walk", "movement"}, {"run", "movement"}, {"athlet", "movement"}, {"fall", "movement"},
        {"encumbr", "movement"}, {"speed", "movement"}, {"acrobat", "movement"},
        {"fatigue", "fatigue / health"}, {"health", "fatigue / health"}, {"rest", "rest / time"}, {"sleep", "rest / time"}, {"hour", "rest / time"},
        {"ai", "AI"}, {"greet", "AI / dialogue"}, {"voice", "AI / dialogue"}, {"idle", "AI"}, {"wander", "AI"}, {"npc", "AI"}, {"creature", "AI"},
        {"light", "rendering / UI"}, {"interior", "rendering / UI"}, {"fog", "rendering / UI"}, {"cell", "rendering / UI"}, {"menu", "rendering / UI"},
        {"barter", "barter / services"}, {"gold", "barter / services"}, {"value", "barter / services"},
    };
    for (const K& k : kKeys)
        if (n.find(k.key) != std::string::npos) return k.cat;
    return "other";
}

void collectNamesInExpr(const ash::script::Expr& e, std::vector<std::string>& out) {
    using ash::script::ExprKind;
    if (e.kind == ExprKind::Name) out.push_back(e.text);
    if (e.kind == ExprKind::Call) {
        for (const auto& c : e.children)
            if (c.kind == ExprKind::Name) out.push_back(c.text);  // numeric arguments may be globals
        return;
    }
    for (const auto& c : e.children) collectNamesInExpr(c, out);
}
void collectNames(const std::vector<ash::script::Stmt>& body, std::vector<std::string>& out) {
    using ash::script::StmtKind;
    for (const auto& s : body) {
        if (s.kind == StmtKind::Set) {
            if (s.object.empty()) out.push_back(s.name);
            collectNamesInExpr(s.value, out);
        }
        if (s.kind == StmtKind::Call) collectNamesInExpr(s.value, out);
        for (const auto& b : s.branches) {
            if (b.hasCondition) collectNamesInExpr(b.condition, out);
            collectNames(b.body, out);
        }
    }
}

int cmdGlobals(std::vector<EsmFile>& files) {
    std::map<std::string, PerFile> gmstCats;
    PerFile gmstTotal{};
    std::map<std::string, size_t> globalFile;  // global -> first file
    std::map<std::string, std::string> globalSpelling;
    for (size_t i = 0; i < files.size(); ++i)
        for (const Record& r : files[i].records()) {
            if (r.tag == fourcc("GMST")) {
                gmstTotal[i]++;
                gmstCats[gmstCategory(std::string(r.id()))][i]++;
            } else if (r.tag == fourcc("GLOB")) {
                std::string l = lower(std::string(r.id()));
                if (!globalFile.count(l)) { globalFile[l] = i; globalSpelling[l] = std::string(r.id()); }
            }
        }
    // References: scripts (names not declared locally) and result fragments, dialogue conditions, text variables.
    std::map<std::string, std::array<size_t, 3>> refs;  // global -> scripts, fragments, conditions
    std::vector<ScriptItem> items;
    collectScripts(files, items);
    for (const ScriptItem& it : items) {
        auto r = parseItem(it);
        if (!r.ok) continue;
        std::set<std::string> locals;
        for (auto& v : r.script.locals) locals.insert(lower(v.name));
        std::vector<std::string> names;
        collectNames(r.script.body, names);
        std::set<std::string> here;
        for (auto& n : names) {
            std::string l = lower(n);
            if (!locals.count(l) && globalFile.count(l)) here.insert(l);
        }
        for (auto& g : here) refs[g][it.fragment ? 1 : 0]++;
    }
    for (size_t i = 0; i < files.size(); ++i)
        for (const Record& r : files[i].records()) {
            if (r.tag != fourcc("INFO")) continue;
            ash::dialogue::Response resp;
            if (!ash::dialogue::decodeResponse(r, resp)) continue;
            for (auto& c : resp.conditions)
                if (c.kind == ash::dialogue::ConditionKind::Global && globalFile.count(lower(c.name))) refs[lower(c.name)][2]++;
        }
    std::printf("GMST records%s (later files override earlier ones by name)\n\n", perFile(gmstTotal, files.size()).c_str());
    std::printf("| GMST category (by name keyword)%s | Total |\n|---%s|---|\n", fileHeader(files).c_str(), fileSep(files).c_str());
    std::vector<std::pair<size_t, std::string>> sorted;
    for (auto& [k, v] : gmstCats) sorted.push_back({total(v), k});
    std::sort(sorted.rbegin(), sorted.rend());
    for (auto& [n, k] : sorted) std::printf("| %s%s | %zu |\n", k.c_str(), perFile(gmstCats[k], files.size()).c_str(), n);
    size_t byScript = 0, byDialogue = 0, none = 0;
    std::printf("\n| Global | First file | Scripts | Result fragments | Dialogue conditions |\n|---|---|---|---|---|\n");
    for (auto& [g, f] : globalFile) {
        auto& v = refs[g];
        if (v[0] || v[1]) ++byScript;
        if (v[2]) ++byDialogue;
        if (!v[0] && !v[1] && !v[2]) ++none;
        std::printf("| %s | %s | %zu | %zu | %zu |\n", globalSpelling[g].c_str(), files[f].fileName().c_str(), v[0], v[1], v[2]);
    }
    std::printf("\nglobals %zu: referenced by scripts or results %zu, by dialogue conditions %zu, by neither %zu\n", globalFile.size(), byScript,
                byDialogue, none);
    return 0;
}

}  // namespace

int cmdInventoryTools(const std::string& cmd, int argc, char** argv) {
    static const char* kCmds[] = {"inv-records", "inv-scripts", "inv-conditions", "inv-textvars", "inv-magic",
                                  "inv-items",   "inv-ai",      "inv-world",      "inv-globals"};
    bool known = false;
    for (const char* c : kCmds) known |= cmd == c;
    if (!known) return -1;
    std::vector<EsmFile> files;
    if (!loadAll(argc, argv, files)) return 1;
    if (cmd == "inv-records") return cmdRecords(files);
    if (cmd == "inv-scripts") return cmdScripts(files);
    if (cmd == "inv-conditions") return cmdConditions(files);
    if (cmd == "inv-textvars") return cmdTextVars(files);
    if (cmd == "inv-magic") return cmdMagic(files);
    if (cmd == "inv-items") return cmdItems(files);
    if (cmd == "inv-ai") return cmdAi(files);
    if (cmd == "inv-world") return cmdWorld(files);
    return cmdGlobals(files);
}
