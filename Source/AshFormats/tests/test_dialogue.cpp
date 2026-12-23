// Tests for spec/dialogue.md: SCVR decoding, the load-order merge, and response selection.
#include <climits>
#include <map>
#include <memory>
#include <set>

#include "ash/dialogue/Dialogue.h"
#include "ash/esm/EsmFile.h"
#include "test.h"

using namespace ash::dialogue;
using ash::esm::EsmFile;
using ash::esm::fourcc;
using ash::esm::toLowerAscii;

#define REQUIRE_MASTERS()            \
    do {                            \
        if (masters().size() != 3) { \
            CHECK(masters().size() == 3); \
            return;                 \
        }                           \
    } while (0)

namespace {

const char* const kMasters[] = {"Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"};

// The three masters, loaded once.
const std::vector<std::unique_ptr<EsmFile>>& masters() {
    static std::vector<std::unique_ptr<EsmFile>> files = [] {
        std::vector<std::unique_ptr<EsmFile>> v;
        for (const char* n : kMasters) {
            auto f = std::make_unique<EsmFile>();
            ash::esm::EsmError e;
            if (!f->load(ashtest::dataDir() + "/" + n, e)) return std::vector<std::unique_ptr<EsmFile>>{};
            v.push_back(std::move(f));
        }
        return v;
    }();
    return files;
}

// Merges the masters with the given indices (in that order).
bool merge(DialogueDatabase& db, std::initializer_list<size_t> which) {
    uint16_t i = 0;
    for (size_t w : which) {
        std::string err;
        if (!db.addFile(*masters()[w], i++, err)) {
            std::printf("    %s\n", err.c_str());
            return false;
        }
    }
    return true;
}

bool chainClean(const ChainCheck& c) { return !c.prevMismatch && !c.nextMismatch && !c.dangling && !c.duplicates; }

}  // namespace

// ---- SCVR decoding (synthetic) ------------------------------------------------------------------

TEST(dialogue_scvr_function) {
    Condition c;
    CHECK(decodeCondition("01380", c));
    CHECK_EQ(int(c.slot), 0);
    CHECK(c.kind == ConditionKind::Function);
    CHECK_EQ(int(c.function), int(fn::PcSex));
    CHECK(c.op == CompareOp::Equal);
    CHECK(c.name.empty());
    CHECK(std::string(functionName(c.function)) == "PC Sex");

    CHECK(decodeCondition("51503", c));
    CHECK_EQ(int(c.slot), 5);
    CHECK_EQ(int(c.function), int(fn::Choice));
    CHECK(c.op == CompareOp::GreaterEqual);
    CHECK(decodeCondition("21725", c));
    CHECK_EQ(int(c.function), int(fn::Werewolf));
    CHECK(c.op == CompareOp::LessEqual);
}

TEST(dialogue_scvr_named) {
    Condition c;
    CHECK(decodeCondition("12sX3Random100", c));
    CHECK(c.kind == ConditionKind::Global);
    CHECK_EQ(c.varType, 's');
    CHECK(c.op == CompareOp::GreaterEqual);
    CHECK(c.name == "Random100");

    CHECK(decodeCondition("33fX4timer", c));
    CHECK(c.kind == ConditionKind::Local);
    CHECK_EQ(c.varType, 'f');
    CHECK(c.op == CompareOp::Less);

    CHECK(decodeCondition("04JX3A1_1_FindSpymaster", c));
    CHECK(c.kind == ConditionKind::Journal);
    CHECK(c.name == "A1_1_FindSpymaster");

    const std::pair<const char*, ConditionKind> cases[] = {
        {"05IX2Gold_001", ConditionKind::Item},     {"06DX0foryn gilnith", ConditionKind::Dead},
        {"07XX0ygfa", ConditionKind::NotId},        {"08FX0Redoran", ConditionKind::NotFaction},
        {"09CX1Guard", ConditionKind::NotClass},    {"0ARX0Khajiit", ConditionKind::NotRace},
        {"0BLX0Wolverine Hall", ConditionKind::NotCell}, {"0CsX0NoLore", ConditionKind::NotLocal},
    };
    for (auto& [s, kind] : cases) {
        CHECK(decodeCondition(s, c));
        CHECK(c.kind == kind);
        CHECK(c.isNegated() == (kind >= ConditionKind::NotId));
        CHECK(encodeCondition(c) == s);
    }
}

TEST(dialogue_scvr_rejects) {
    Condition c;
    std::string err;
    CHECK(!decodeCondition("0138", c, &err));        // too short
    CHECK(!decodeCondition("61380", c, &err));       // slot 6
    CHECK(!decodeCondition("0D380", c, &err));       // unknown type
    CHECK(!decodeCondition("01386", c, &err));       // unknown operator
    CHECK(!decodeCondition("01990", c, &err));       // function code out of range
    CHECK(!decodeCondition("01a10", c, &err));       // not digits
    CHECK(!decodeCondition("01380x", c, &err));      // function with a name
    CHECK(!decodeCondition("04IX0quest", c, &err));  // letters don't match the type
    CHECK(!decodeCondition("02dX0var", c, &err));    // bad variable type
    CHECK(!decodeCondition("04JX0", c, &err));       // no name
}

TEST(dialogue_compare_ops) {
    CHECK(compare(CompareOp::Equal, 2, 2));
    CHECK(compare(CompareOp::NotEqual, 1, 2));
    CHECK(compare(CompareOp::Greater, 3, 2) && !compare(CompareOp::Greater, 2, 2));
    CHECK(compare(CompareOp::GreaterEqual, 2, 2));
    CHECK(compare(CompareOp::Less, 1, 2) && !compare(CompareOp::Less, 2, 2));
    CHECK(compare(CompareOp::LessEqual, 2, 2));
    CHECK(std::string(compareOpSymbol(CompareOp::LessEqual)) == "<=");
}

// ---- Data: survey oracles -----------------------------------------------------------------------

TEST(dialogue_topic_type_counts) {
    REQUIRE_DATA();
    REQUIRE_MASTERS();
    // DIAL counts per type (Topic, Voice, Greeting, Persuasion, Journal) per file; INFO totals.
    const size_t expect[3][5] = {{1698, 8, 10, 10, 632}, {264, 4, 5, 0, 620}, {220, 5, 5, 1, 629}};
    const size_t expectInfo[3] = {23693, 6757, 6504};
    for (size_t f = 0; f < 3; ++f) {
        size_t counts[5] = {}, infos = 0, typeMismatch = 0;
        int current = -1;
        for (const auto& r : masters()[f]->records()) {
            if (r.tag == fourcc("DIAL")) {
                auto d = r.find(fourcc("DATA"));
                CHECK(d && d->data.size() == 1);
                current = d->data[0];
                CHECK(current >= 0 && current <= 4);
                if (current >= 0 && current <= 4) counts[current]++;
            } else if (r.tag == fourcc("INFO")) {
                ++infos;
                Response resp;
                std::string err;
                if (!decodeResponse(r, resp, &err)) {
                    std::printf("    %s\n", err.c_str());
                    CHECK(false);
                    continue;
                }
                // DATA's first u32 repeats the topic type.
                if (int(resp.type) != current) ++typeMismatch;
                CHECK_EQ(int(resp.dataUnknown), 0);
                CHECK(resp.gender >= -1 && resp.gender <= 1);
                CHECK(!resp.deleted);
                CHECK_EQ(resp.recordFlags, 0u);
            }
        }
        for (int t = 0; t < 5; ++t) CHECK_EQ(counts[t], expect[f][t]);
        CHECK_EQ(infos, expectInfo[f]);
        CHECK_EQ(typeMismatch, size_t(0));
    }
}

TEST(dialogue_service_topics) {
    REQUIRE_DATA();
    REQUIRE_MASTERS();
    // The non-topic, non-journal DIALs are a fixed set of engine-known names (spec §2).
    DialogueDatabase db;
    CHECK(merge(db, {0, 1, 2}));
    std::map<TopicType, std::set<std::string>> names;
    for (const Topic& t : db.topics())
        if (t.type != TopicType::Topic && t.type != TopicType::Journal) names[t.type].insert(t.id);
    for (auto& [type, ids] : names) {
        std::printf("    %s:", topicTypeName(type));
        for (auto& id : ids) std::printf(" '%s'", id.c_str());
        std::printf("\n");
    }
    CHECK_EQ(names[TopicType::Voice].size(), size_t(8));
    CHECK_EQ(names[TopicType::Greeting].size(), size_t(10));
    CHECK_EQ(names[TopicType::Persuasion].size(), size_t(10));
}

TEST(dialogue_conditions_decode_everywhere) {
    REQUIRE_DATA();
    REQUIRE_MASTERS();
    // Every SCVR decodes, is followed by its value, and slots ascend within a response.
    std::map<char, size_t> kinds;
    std::set<int> functions;
    size_t total = 0, floats = 0;
    for (const auto& f : masters())
        for (const auto& r : f->records()) {
            if (r.tag != fourcc("INFO")) continue;
            Response resp;
            if (!decodeResponse(r, resp)) continue;  // reported by the counts test
            int lastSlot = -1;
            for (const Condition& c : resp.conditions) {
                ++total;
                kinds[char(c.kind)]++;
                if (c.kind == ConditionKind::Function) functions.insert(c.function);
                floats += c.isFloat;
                CHECK(int(c.slot) > lastSlot);
                lastSlot = c.slot;
                // FLTV only after float variables (spec §4.1).
                if (c.isFloat) CHECK(c.varType == 'f');
            }
            CHECK(resp.conditions.size() <= 6);
        }
    CHECK_EQ(total, size_t(36656));
    CHECK_EQ(floats, size_t(40));
    CHECK_EQ(kinds['1'], size_t(7161));
    CHECK_EQ(kinds['4'], size_t(12610));
    CHECK_EQ(kinds['C'], size_t(3086));
    CHECK_EQ(functions.size(), size_t(42));
    CHECK(functions.count(fn::Choice) && functions.count(fn::Werewolf));
}

// ---- Data: merge --------------------------------------------------------------------------------

TEST(dialogue_merge_single_and_pairs_are_exact) {
    REQUIRE_DATA();
    REQUIRE_MASTERS();
    // Morrowind alone, and Morrowind plus either expansion: the merged order reproduces every
    // stored PNAM/NNAM exactly (spec §5).
    const std::vector<std::vector<size_t>> orders = {{0}, {0, 1}, {0, 2}};
    const size_t expectResponses[] = {23693, 27940, 28142};
    for (size_t o = 0; o < orders.size(); ++o) {
        DialogueDatabase db;
        bool ok = false;
        if (orders[o].size() == 1) ok = merge(db, {orders[o][0]});
        else ok = merge(db, {orders[o][0], orders[o][1]});
        CHECK(ok);
        size_t responses = 0, dirty = 0;
        for (const Topic& t : db.topics()) {
            responses += t.responses.size();
            if (!chainClean(db.check(t))) ++dirty;
        }
        CHECK_EQ(responses, expectResponses[o]);
        CHECK_EQ(dirty, size_t(0));
        CHECK_EQ(db.stats().placedByNext + db.stats().placedAtEnd, size_t(0));
        CHECK_EQ(db.stats().infosDeleted, size_t(0));
    }
}

TEST(dialogue_merge_full_load_order) {
    REQUIRE_DATA();
    REQUIRE_MASTERS();
    DialogueDatabase db;
    CHECK(merge(db, {0, 1, 2}));
    const MergeStats& s = db.stats();
    CHECK_EQ(db.topics().size(), size_t(2884));
    CHECK_EQ(s.infosAdded, size_t(31822));
    CHECK_EQ(s.infosReplaced, size_t(5132));
    CHECK_EQ(s.topicTypeChanged, size_t(0));
    CHECK_EQ(s.infoWithoutTopic, size_t(0));
    CHECK_EQ(s.placedByNext + s.placedAtEnd, size_t(0));

    // Every response is placed exactly once and every stored link names a response of the topic.
    // Bloodmoon was authored against Morrowind alone, so where Tribunal and Bloodmoon both insert
    // between the same two responses the stored links cannot all hold. Every remaining mismatch must
    // be such a Tribunal/Bloodmoon junction.
    size_t responses = 0, junctions = 0, dirtyTopics = 0;
    std::set<std::string> ids;
    size_t crossTopic = 0;
    for (const Topic& t : db.topics()) {
        responses += t.responses.size();
        const ChainCheck c = db.check(t);
        CHECK_EQ(c.dangling, size_t(0));
        CHECK_EQ(c.duplicates, size_t(0));
        if (!chainClean(c)) ++dirtyTopics;
        for (size_t i = 0; i + 1 < t.responses.size(); ++i) {
            const Response& a = t.responses[i];
            const Response& b = t.responses[i + 1];
            if (a.next == b.id && b.prev == a.id) continue;
            ++junctions;
            const std::set<uint16_t> files = {a.sourceFile, b.sourceFile};
            CHECK(files == std::set<uint16_t>({1, 2}));
        }
        if (!t.responses.empty()) {
            CHECK(t.responses.front().prev.empty() || t.responses.front().sourceFile != 0);
        }
        for (const Response& r : t.responses) crossTopic += !ids.insert(r.id).second;  // INAM is unique per topic only
    }
    CHECK_EQ(responses, size_t(31822));
    CHECK_EQ(dirtyTopics, size_t(20));
    CHECK(junctions > 0 && junctions <= 40);
    std::printf("    %zu Tribunal/Bloodmoon junctions in %zu topics; %zu INAMs repeat an INAM of another topic\n", junctions, dirtyTopics, crossTopic);
}

TEST(dialogue_journals) {
    REQUIRE_DATA();
    REQUIRE_MASTERS();
    DialogueDatabase db;
    CHECK(merge(db, {0, 1, 2}));
    // Journal entries are not stored in index order: the masters list them ascending, descending or
    // mixed (spec §6). Lookups are by index, so order is irrelevant to the game.
    size_t journals = 0, withName = 0, nameNotFirst = 0, nameNonZero = 0, withFinished = 0, restart = 0;
    size_t ascending = 0, descending = 0, mixed = 0, duplicateIndex = 0, empty = 0, multiName = 0;
    for (const Topic& t : db.topics()) {
        for (const Response& r : t.responses) {
            // Quest flags only on journal entries; journal entries carry no filters.
            if (t.type != TopicType::Journal) CHECK(!r.questName && !r.questFinished && !r.questRestart);
            if (t.type == TopicType::Journal) {
                CHECK(r.conditions.empty() && r.actor.empty() && r.race.empty() && r.cls.empty() && r.faction.empty() &&
                      r.cell.empty() && r.pcFaction.empty() && r.npcRank == -1 && r.gender == -1 && r.pcRank == -1);
            }
        }
        if (t.type != TopicType::Journal) continue;
        ++journals;
        if (t.responses.empty()) ++empty;
        size_t names = 0;
        for (const Response& r : t.responses) names += r.questName;
        if (names > 1) { ++multiName; std::printf("    %zu quest names in %s\n", names, t.id.c_str()); }
        if (const Response* name = t.questNameEntry()) {
            ++withName;
            nameNotFirst += &t.responses.front() != name;
            nameNonZero += name->journalIndex() != 0;
        }
        bool finished = false, up = true, down = true;
        std::set<int32_t> seen;
        int32_t last = INT32_MIN;
        for (const Response& r : t.responses) {
            finished |= r.questFinished;
            restart += r.questRestart;
            if (r.questName) continue;
            if (!seen.insert(r.journalIndex()).second) ++duplicateIndex;
            if (last != INT32_MIN) {
                up &= r.journalIndex() > last;
                down &= r.journalIndex() < last;
            }
            last = r.journalIndex();
        }
        if (up) ++ascending;
        else if (down) ++descending;
        else ++mixed;
        withFinished += finished;
    }
    std::printf("    journals %zu (empty %zu): quest name %zu (not first %zu, index != 0: %zu), finished %zu, restart flags %zu\n",
                journals, empty, withName, nameNotFirst, nameNonZero, withFinished, restart);
    std::printf("    entry order: ascending %zu, descending %zu, mixed %zu; repeated indices %zu\n", ascending, descending,
                mixed, duplicateIndex);
    CHECK_EQ(journals, size_t(758));
    CHECK_EQ(empty, size_t(3));
    CHECK_EQ(multiName, size_t(3));
    CHECK_EQ(ascending, size_t(691));
    CHECK_EQ(descending, size_t(59));
    CHECK_EQ(withFinished, size_t(530));
    CHECK_EQ(withName, size_t(676));
    CHECK_EQ(nameNotFirst, size_t(0));
    CHECK_EQ(nameNonZero, size_t(1));  // BM_Airship_a: quest name entry at index 5
    CHECK_EQ(restart, size_t(4));
    CHECK_EQ(duplicateIndex, size_t(0));

    // Spot check: the first main quest entry, with the quest name added by the expansions.
    const Topic* t = db.find("a1_1_findspymaster");
    CHECK(t != nullptr);
    if (t) {
        CHECK(t->type == TopicType::Journal);
        const Response* qn = t->questNameEntry();
        CHECK(qn && qn->text == "Report to Caius Cosades");
        const Response* e = t->journalEntry(1);
        CHECK(e && e->text.rfind("My orders are to go to the town of Balmora", 0) == 0);
        const Response* last = t->journalEntry(22);
        CHECK(last && last->questFinished);
        CHECK(t->journalEntry(3) == nullptr);
    }
    // Morrowind.esm alone has no quest flags at all.
    DialogueDatabase mw;
    CHECK(merge(mw, {0}));
    for (const Topic& tt : mw.topics())
        for (const Response& r : tt.responses) CHECK(!r.questName && !r.questFinished && !r.questRestart);
}

TEST(dialogue_references_resolve) {
    REQUIRE_DATA();
    REQUIRE_MASTERS();
    // IDs defined anywhere in the masters, lower-cased.
    std::set<std::string> npcs, creatures, races, classes, factions, cells, items, globals;
    const std::set<std::string> itemTags = {"MISC", "WEAP", "ARMO", "CLOT", "BOOK", "ALCH", "INGR",
                                            "APPA", "LOCK", "PROB", "REPA", "LIGH", "LEVI"};
    for (const auto& f : masters())
        for (const auto& r : f->records()) {
            const std::string tag = ash::esm::fourccToString(r.tag);
            const std::string id = toLowerAscii(r.id());
            if (tag == "NPC_") npcs.insert(id);
            else if (tag == "CREA") creatures.insert(id);
            else if (tag == "RACE") races.insert(id);
            else if (tag == "CLAS") classes.insert(id);
            else if (tag == "FACT") factions.insert(id);
            else if (tag == "GLOB") globals.insert(id);
            else if (itemTags.count(tag)) items.insert(id);
            else if (tag == "CELL" && !id.empty()) cells.insert(id);
            else if (tag == "REGN") {
                // An exterior cell without a name is called by its region's name (spec §3.2).
                if (auto fn = r.find(fourcc("FNAM"))) cells.insert(toLowerAscii(fn->str()));
            } else if (tag == "GMST" && id == "sdefaultcellname") {
                if (auto s = r.find(fourcc("STRV"))) cells.insert(toLowerAscii(s->str()));
            }
        }
    std::set<std::string> actors = npcs;
    actors.insert(creatures.begin(), creatures.end());

    DialogueDatabase db;
    CHECK(merge(db, {0, 1, 2}));
    std::map<std::string, std::set<std::string>> missing;
    size_t checked = 0, creatureSpeakers = 0, noFaction = 0;
    std::set<std::string> anams;
    auto need = [&](const std::set<std::string>& set, const std::string& v, const char* what) {
        if (v.empty()) return;
        ++checked;
        if (!set.count(toLowerAscii(v))) missing[what].insert(v);
    };
    for (const Topic& t : db.topics())
        for (const Response& r : t.responses) {
            need(actors, r.actor, "ONAM actor");
            creatureSpeakers += !r.actor.empty() && creatures.count(toLowerAscii(r.actor));
            need(races, r.race, "RNAM race");
            need(classes, r.cls, "CNAM class");
            if (r.faction == "FFFF") ++noFaction;
            else need(factions, r.faction, "FNAM faction");
            need(factions, r.pcFaction, "DNAM pc faction");
            need(cells, r.cell, "ANAM cell");
            if (!r.cell.empty()) anams.insert(toLowerAscii(r.cell));
            for (const Condition& c : r.conditions) {
                switch (c.kind) {
                    case ConditionKind::NotId:
                    case ConditionKind::Dead: need(actors, c.name, "SCVR actor"); break;
                    case ConditionKind::NotRace: need(races, c.name, "SCVR race"); break;
                    case ConditionKind::NotClass: need(classes, c.name, "SCVR class"); break;
                    case ConditionKind::NotFaction: need(factions, c.name, "SCVR faction"); break;
                    case ConditionKind::NotCell: need(cells, c.name, "SCVR cell"); break;
                    case ConditionKind::Item: need(items, c.name, "SCVR item"); break;
                    case ConditionKind::Global: need(globals, c.name, "SCVR global"); break;
                    case ConditionKind::Journal: {
                        const Topic* j = db.find(c.name);
                        ++checked;
                        if (!j || j->type != TopicType::Journal) missing["SCVR journal"].insert(c.name);
                        break;
                    }
                    default: break;
                }
            }
        }
    size_t total = 0;
    for (auto& [what, ids] : missing) {
        total += ids.size();
        std::printf("    unresolved %s:", what.c_str());
        for (auto& id : ids) std::printf(" '%s'", id.c_str());
        std::printf("\n");
    }
    // ANAM values that are also the start of other cell names ("Balmora" / "Balmora, Council Club").
    size_t prefixes = 0;
    for (const std::string& a : anams) {
        auto it = cells.upper_bound(a);
        if (it != cells.end() && it->compare(0, a.size() + 1, a + ",") == 0) ++prefixes;
    }
    std::printf("    %zu distinct ANAM values, %zu of them also prefix other cell names\n", anams.size(), prefixes);
    std::printf("    %zu references checked; %zu responses for creature speakers; %zu FNAM \"FFFF\"\n", checked,
                creatureSpeakers, noFaction);
    CHECK_EQ(total, size_t(0));
}

TEST(dialogue_response_fields) {
    REQUIRE_DATA();
    REQUIRE_MASTERS();
    DialogueDatabase db;
    CHECK(merge(db, {0, 1, 2}));
    size_t npcRankNoFaction = 0, pcRankNoFaction = 0, pcRankWithDnam = 0, voiceFiles = 0, genderAgrees = 0,
           genderAny = 0, genderClash = 0, noText = 0, noTextVoice = 0, withSound = 0;
    std::map<std::string, size_t> soundsByType, rankCombos, dnamCombos;
    for (const Topic& t : db.topics())
        for (const Response& r : t.responses) {
            // Ranks without FNAM: editor leftovers, evaluated against the speaker's own faction (spec §3.1).
            if (r.npcRank >= 0 && r.faction.empty()) ++npcRankNoFaction;
            if (r.pcRank >= 0 && r.faction.empty() && r.pcFaction.empty()) ++pcRankNoFaction;
            if (r.pcRank >= 0 && !r.pcFaction.empty()) ++pcRankWithDnam;
            if (r.pcRank >= 0) rankCombos[std::string(r.faction.empty() ? "-" : "F") + (r.pcFaction.empty() ? "-" : "D") + (!r.faction.empty() && toLowerAscii(r.faction) == toLowerAscii(r.pcFaction) ? "=" : "")]++;
            if (!r.pcFaction.empty()) dnamCombos[std::string(r.faction.empty() ? "-" : "F") + (toLowerAscii(r.faction) == toLowerAscii(r.pcFaction) ? "=" : "") + (r.pcRank >= 0 ? "R" : "")]++;
            if (r.text.empty()) {
                ++noText;
                noTextVoice += t.type == TopicType::Voice;
            }
            if (r.sound.empty()) continue;
            ++withSound;
            soundsByType[topicTypeName(t.type)]++;
            // Voice files live in vo\<race>\<f|m>\ (spec §3.3); the gender byte must agree.
            const std::string s = toLowerAscii(r.sound);
            if (s.size() > 7 && s.compare(0, 3, "vo\\") == 0 && s[4] == '\\' && (s[5] == 'f' || s[5] == 'm') && s[6] == '\\') {
                ++voiceFiles;
                if (r.gender < 0) ++genderAny;
                else if ((r.gender == 1) == (s[5] == 'f')) ++genderAgrees;
                else {
                    ++genderClash;
                    std::printf("    gender %d but %s in %s\n", r.gender, r.sound.c_str(), t.id.c_str());
                }
            }
        }
    std::printf("    rank without faction: npc %zu pc %zu; pc rank with DNAM %zu; no text %zu (voice %zu); sound %zu",
                npcRankNoFaction, pcRankNoFaction, pcRankWithDnam, noText, noTextVoice, withSound);
    for (auto& [k, v] : soundsByType) std::printf(" %s:%zu", k.c_str(), v);
    std::printf("\n    pc rank by FNAM/DNAM:");
    for (auto& [k, v] : rankCombos) std::printf(" %s:%zu", k.c_str(), v);
    std::printf("; DNAM by FNAM/rank:");
    for (auto& [k, v] : dnamCombos) std::printf(" %s:%zu", k.c_str(), v);
    std::printf("\n    voice files %zu: gender agrees %zu, any %zu, clash %zu\n", voiceFiles, genderAgrees, genderAny, genderClash);
    CHECK_EQ(npcRankNoFaction, size_t(11));
    CHECK_EQ(pcRankNoFaction, size_t(6));
    CHECK_EQ(noText, size_t(106));
    CHECK_EQ(genderClash, size_t(1));  // a female "Hit" line using a male Argonian file (data error)
}

// ---- Runtime filter with a fake game ------------------------------------------------------------

namespace {

struct FakeGame : DialogueContext {
    std::string id = "fargoth", race = "Wood Elf", cls = "Commoner", faction, cell = "Seyda Neen";
    int rank = -1, dispo = 50;
    bool female = false;
    std::map<std::string, double> locals, globals, functions;
    std::map<std::string, int> playerRanks, items, journal, dead;

    std::string speakerId() const override { return id; }
    std::string speakerRace() const override { return race; }
    std::string speakerClass() const override { return cls; }
    std::string speakerFaction() const override { return faction; }
    int speakerRank() const override { return rank; }
    bool speakerFemale() const override { return female; }
    std::string speakerCell() const override { return cell; }
    int disposition() const override { return dispo; }
    bool speakerLocal(std::string_view n, double& v) const override { return get(locals, n, v); }
    bool playerInFaction(std::string_view f) const override { return playerRanks.count(toLowerAscii(f)) > 0; }
    int playerRank(std::string_view f) const override { auto it = playerRanks.find(toLowerAscii(f)); return it == playerRanks.end() ? -1 : it->second; }
    int itemCount(std::string_view i) const override { return count(items, i); }
    int journalIndex(std::string_view q) const override { return count(journal, q); }
    int deadCount(std::string_view a) const override { return count(dead, a); }
    bool global(std::string_view n, double& v) const override { return get(globals, n, v); }
    bool function(uint8_t code, double& v) const override { return get(functions, std::to_string(code), v); }

    static bool get(const std::map<std::string, double>& m, std::string_view k, double& v) {
        auto it = m.find(toLowerAscii(k));
        if (it == m.end()) return false;
        v = it->second;
        return true;
    }
    static int count(const std::map<std::string, int>& m, std::string_view k) {
        auto it = m.find(toLowerAscii(k));
        return it == m.end() ? 0 : it->second;
    }
};

Response makeResponse(const char* id, std::initializer_list<std::pair<const char*, int>> conds = {}) {
    Response r;
    r.id = id;
    r.text = id;
    for (auto& [s, v] : conds) {
        Condition c;
        CHECK(decodeCondition(s, c));
        c.intValue = v;
        r.conditions.push_back(c);
    }
    return r;
}

}  // namespace

TEST(dialogue_select_first_match) {
    Topic t;
    t.id = "background";
    t.responses.push_back(makeResponse("quest", {{"04JX3A1_1_FindSpymaster", 10}}));  // journal >= 10
    t.responses.push_back(makeResponse("female"));
    t.responses.back().gender = 1;
    t.responses.push_back(makeResponse("friendly"));
    t.responses.back().disposition = 70;
    t.responses.push_back(makeResponse("default"));
    FakeGame g;
    const Response* r = selectResponse(t, g);
    CHECK(r && r->id == "default");
    g.dispo = 70;
    r = selectResponse(t, g);
    CHECK(r && r->id == "friendly");
    g.female = true;
    r = selectResponse(t, g);
    CHECK(r && r->id == "female");
    g.journal["a1_1_findspymaster"] = 10;
    r = selectResponse(t, g);
    CHECK(r && r->id == "quest");
    // Journal topics are never selected this way.
    t.type = TopicType::Journal;
    CHECK(selectResponse(t, g) == nullptr);
}

TEST(dialogue_speaker_filters) {
    FakeGame g;
    Reject why = Reject::None;
    Response r = makeResponse("x");
    r.actor = "FARGOTH";  // IDs compare case-insensitively
    CHECK(matches(r, g));
    r.actor = "elone";
    CHECK(!matches(r, g, &why) && why == Reject::Actor);
    r = makeResponse("x");
    r.race = "Dark Elf";
    CHECK(!matches(r, g, &why) && why == Reject::Race);
    r = makeResponse("x");
    r.cls = "commoner";
    CHECK(matches(r, g));
    r = makeResponse("x");
    r.cell = "Seyda Neen";
    CHECK(matches(r, g));
    g.cell = "Seyda Neen, Arrille's Tradehouse";  // ANAM matches the start of the name (I)
    CHECK(matches(r, g));
    g.cell = "Balmora";
    CHECK(!matches(r, g, &why) && why == Reject::Cell);

    // Faction and NPC rank.
    r = makeResponse("x");
    r.faction = "Temple";
    r.npcRank = 3;
    CHECK(!matches(r, g, &why) && why == Reject::Faction);
    g.faction = "temple";
    g.rank = 2;
    CHECK(!matches(r, g, &why) && why == Reject::NpcRank);
    g.rank = 3;
    CHECK(matches(r, g));
    r.faction = "FFFF";  // speaker in no faction
    r.npcRank = -1;
    CHECK(!matches(r, g, &why) && why == Reject::Faction);
    g.faction.clear();
    CHECK(matches(r, g));

    // Player faction and rank (DNAM).
    r = makeResponse("x");
    r.pcFaction = "Mages Guild";
    r.pcRank = 2;
    CHECK(!matches(r, g, &why) && why == Reject::PcFaction);
    g.playerRanks["mages guild"] = 1;
    CHECK(!matches(r, g, &why) && why == Reject::PcRank);
    g.playerRanks["mages guild"] = 2;
    CHECK(matches(r, g));

    r = makeResponse("x");
    r.deleted = true;
    CHECK(!matches(r, g, &why) && why == Reject::Deleted);
}

TEST(dialogue_condition_kinds) {
    FakeGame g;
    size_t failed = 99;
    Reject why;
    // Function value supplied by the game; unsupported functions fail.
    Response r = makeResponse("x", {{"01380", 1}});  // PC Sex = 1
    CHECK(!matches(r, g, &why, &failed) && why == Reject::Condition && failed == 0);
    g.functions[std::to_string(fn::PcSex)] = 1;
    CHECK(matches(r, g));

    // Globals, including float values.
    r = makeResponse("x", {{"02sX3Random100", 50}});
    g.globals["random100"] = 49;
    CHECK(!matches(r, g));
    g.globals["random100"] = 50;
    CHECK(matches(r, g));
    Condition fc;
    CHECK(decodeCondition("12fX4GameHour", fc));
    fc.isFloat = true;
    fc.floatValue = 12.5f;
    r.conditions.push_back(fc);
    g.globals["gamehour"] = 12.25;
    CHECK(matches(r, g));
    g.globals["gamehour"] = 12.5;
    CHECK(!matches(r, g, &why, &failed) && failed == 1);

    // Locals: a speaker without the variable fails Local and passes Not Local, whatever the value.
    r = makeResponse("x", {{"03sX0doOnce", 0}});
    CHECK(!matches(r, g));
    g.locals["doonce"] = 0;
    CHECK(matches(r, g));
    r = makeResponse("x", {{"0CsX0NoLore", 0}});
    CHECK(matches(r, g));  // fargoth has no NoLore
    g.locals["nolore"] = 0;
    CHECK(!matches(r, g));
    r = makeResponse("x", {{"0CsX0NoLore", 1}});
    CHECK(!matches(r, g));

    // Journal, item, dead counts.
    r = makeResponse("x", {{"04JX4MS_Lookout", 30}, {"15IX2Gold_001", 0}, {"26DX0foryn gilnith", 0}});
    CHECK(!matches(r, g, &why, &failed) && failed == 1);  // no gold
    g.items["gold_001"] = 5;
    CHECK(matches(r, g));
    g.dead["foryn gilnith"] = 1;
    CHECK(!matches(r, g, &why, &failed) && failed == 2);
    g.dead.clear();
    g.journal["ms_lookout"] = 30;
    CHECK(!matches(r, g, &why, &failed) && failed == 0);

    // Negated speaker conditions ignore their value.
    for (int v : {0, 1}) {
        CHECK(!matches(makeResponse("x", {{"07XX0Fargoth", v}}), g));
        CHECK(matches(makeResponse("x", {{"07XX0Elone", v}}), g));
        CHECK(!matches(makeResponse("x", {{"0ARX0wood elf", v}}), g));
        CHECK(matches(makeResponse("x", {{"09CX0Guard", v}}), g));
        CHECK(!matches(makeResponse("x", {{"0BLX0Seyda Neen", v}}), g));
        CHECK(matches(makeResponse("x", {{"08FX0Redoran", v}}), g));
    }
}

TEST(dialogue_spot_checks) {
    REQUIRE_DATA();
    REQUIRE_MASTERS();
    DialogueDatabase db;
    CHECK(merge(db, {0, 1, 2}));
    // A Morrowind greeting with a speaker filter, a function condition and a result script.
    const Topic* g1 = db.find("Greeting 1");
    CHECK(g1 && g1->type == TopicType::Greeting);
    const Response* ienas = nullptr;
    if (g1)
        for (const Response& r : g1->responses)
            if (toLowerAscii(r.actor) == "ienas sarandas" && r.text.rfind("Go away! Leave me alone!", 0) == 0) ienas = &r;
    CHECK(ienas != nullptr);
    if (ienas) {
        CHECK_EQ(ienas->conditions.size(), size_t(1));
        const Condition& c = ienas->conditions[0];
        CHECK(c.kind == ConditionKind::Function && c.function == fn::Attacked && c.op == CompareOp::GreaterEqual);
        CHECK_EQ(c.intValue, 1);
        CHECK(ienas->result.find("Goodbye") != std::string::npos);
    }
    // A Bloodmoon voice line on a Morrowind topic: werewolves only growl.
    const Topic* hello = db.find("hello");
    CHECK(hello && hello->type == TopicType::Voice);
    size_t growls = 0;
    if (hello)
        for (const Response& r : hello->responses)
            if (r.text == "Growl!" && r.sourceFile == 2 && r.conditions.size() == 1 && r.conditions[0].function == fn::Werewolf) {
                ++growls;
                // It must come before every Morrowind response, or a werewolf would say those first.
                CHECK(&r - hello->responses.data() < 5);
            }
    CHECK_EQ(growls, size_t(1));
    // Selecting with a fake werewolf speaker picks the growl.
    if (hello) {
        FakeGame wolf;
        wolf.functions[std::to_string(fn::Werewolf)] = 1;
        const Response* r = selectResponse(*hello, wolf);
        CHECK(r && r->text == "Growl!");
    }
}
