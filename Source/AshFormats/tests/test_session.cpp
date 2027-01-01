// Tests for spec/dialogue.md §9 (Session) and the records it needs (spec/esm.md §4.1, §4.10, §4.14, §4.15).
#include <algorithm>
#include <map>
#include <memory>
#include <set>

#include "ash/dialogue/Session.h"
#include "ash/esm/EsmFile.h"
#include "ash/esm/WorldDatabase.h"
#include "test.h"

using namespace ash::dialogue;
using ash::esm::toLowerAscii;

namespace {

const char* const kMasterNames[] = {"Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"};

struct Masters {
    ash::esm::WorldDatabase world;
    DialogueDatabase dialogue;
    bool ok = false;
};

// World and dialogue of the three masters, loaded once.
const Masters& masters() {
    static std::unique_ptr<Masters> m = [] {
        auto x = std::make_unique<Masters>();
        std::string err;
        x->ok = true;
        for (const char* n : kMasterNames) x->ok = x->ok && x->world.addFile(ashtest::dataDir() + "/" + n, err);
        if (!x->ok) return x;
        for (size_t i = 0; i < x->world.files().size(); ++i)
            x->ok = x->ok && x->dialogue.addFile(*x->world.files()[i], uint16_t(i), err);
        return x;
    }();
    return *m;
}

#define REQUIRE_SESSION_DATA()  \
    REQUIRE_DATA();             \
    do {                        \
        if (!masters().ok) {    \
            CHECK(masters().ok); \
            return;             \
        }                       \
    } while (0)

// A game state for the filters. Functions not listed answer 0 (a fresh game: not attacked, not talked
// to, no choice pending).
struct FakeGame : DialogueContext {
    std::string id, race, cls, faction, cell;
    int rank = -1, dispo = 50;
    FakeGame() {
        // A fresh, dressed, healthy level-1 player.
        functions[fn::PcClothingModifier] = 50;
        functions[fn::PcHealthPercent] = 100;
        functions[fn::HealthPercent] = 100;
        functions[fn::PcHealth] = 100;
        functions[fn::PcLevel] = 1;
        functions[fn::Level] = 1;
        functions[fn::Detected] = 1;
    }
    bool female = false;
    std::map<std::string, double> locals, globals;
    std::map<int, double> functions;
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
    bool global(std::string_view n, double& v) const override {
        if (get(globals, n, v)) return true;
        auto& g = masters().world.globals();
        auto it = g.find(toLowerAscii(n));
        if (it == g.end()) return false;
        v = it->second;
        return true;
    }
    bool function(uint8_t code, double& v) const override {
        auto it = functions.find(code);
        v = it == functions.end() ? 0.0 : it->second;
        return true;
    }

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

// A speaker filled from its NPC_ record, standing in `cell`. Script locals are declared with 0.
FakeGame speaker(std::string_view npcId, std::string_view cell) {
    FakeGame g;
    const ash::esm::BaseObject* b = masters().world.findBase(npcId);
    CHECK(b && b->actor);
    if (!b || !b->actor) return g;
    const ash::esm::ActorData& a = *b->actor;
    g.id = b->id;
    g.race = a.race;
    g.cls = a.cls;
    g.faction = a.faction;
    g.rank = a.faction.empty() ? -1 : a.stats.rank;
    g.female = (a.flags & ash::esm::kNpcFemale) != 0;
    g.dispo = a.stats.disposition;
    g.cell = std::string(cell);
    if (!b->script.empty())
        if (const auto* s = masters().world.findScript(b->script)) {
            for (const auto& v : s->varNames) g.locals[toLowerAscii(v)] = 0;
        }
    return g;
}

}  // namespace


// ---- Records: NPDT, ANAM, FACT, CLAS, GMST strings ------------------------------------------------

// Spec esm §4.1.1: NPDT is 12 bytes exactly when FLAG 0x10 (auto-calculate) is set, else 52 bytes.
TEST(session_npdt_forms) {
    REQUIRE_SESSION_DATA();
    const auto& files = masters().world.files();
    const size_t expectAuto[] = {1767, 88, 88}, expectFull[] = {908, 71, 127};
    for (size_t f = 0; f < files.size(); ++f) {
        size_t autoCalc = 0, full = 0, mismatch = 0;
        for (const auto& r : files[f]->records()) {
            if (r.tag != ash::esm::fourcc("NPC_")) continue;
            ash::esm::BaseObject b;
            CHECK(ash::esm::decodeBaseObject(r, b));
            const ash::esm::NpcStats& st = b.actor->stats;
            if (st.size == 12) ++autoCalc;
            else if (st.size == 52) ++full;
            if (st.autoCalc != ((b.actor->flags & ash::esm::kNpcAutoCalc) != 0)) ++mismatch;
        }
        CHECK_EQ(autoCalc, expectAuto[f]);
        CHECK_EQ(full, expectFull[f]);
        CHECK_EQ(mismatch, size_t(0));
    }

    const auto* fargoth = masters().world.findBase("fargoth");  // 12-byte form
    CHECK(fargoth && fargoth->actor);
    if (fargoth && fargoth->actor) {
        const auto& st = fargoth->actor->stats;
        CHECK(st.autoCalc && st.size == 12);
        CHECK_EQ(int(st.level), 2);
        CHECK_EQ(int(st.disposition), 50);
        CHECK_EQ(int(st.reputation), 0);
        CHECK_EQ(st.gold, 0);
        CHECK(fargoth->actor->faction.empty());
    }
    const auto* caius = masters().world.findBase("caius cosades");  // 52-byte form
    CHECK(caius && caius->actor);
    if (caius && caius->actor) {
        const auto& st = caius->actor->stats;
        CHECK(!st.autoCalc && st.size == 52);
        CHECK_EQ(int(st.level), 25);
        CHECK_EQ(int(st.attributes[0]), 90);  // Strength
        CHECK_EQ(int(st.health), 201);
        CHECK_EQ(int(st.magicka), 118);
        CHECK_EQ(int(st.fatigue), 310);
        CHECK_EQ(int(st.disposition), 50);
        CHECK_EQ(int(st.reputation), 20);
        CHECK_EQ(int(st.rank), 9);
        CHECK(caius->actor->faction == "Blades");
    }
    const auto* ajira = masters().world.findBase("ajira");
    CHECK(ajira && ajira->actor);
    if (ajira && ajira->actor) {
        CHECK(ajira->actor->faction == "Mages Guild");
        CHECK_EQ(int(ajira->actor->stats.rank), 0);
        CHECK_EQ(int(ajira->actor->stats.level), 7);
        CHECK_EQ(ajira->actor->stats.gold, 800);
    }
}

// Every NPC_ faction resolves to a FACT and every rank is one of its ranks.
TEST(session_npc_factions_resolve) {
    REQUIRE_SESSION_DATA();
    const auto& w = masters().world;
    size_t members = 0, unresolved = 0, badRank = 0, rankless = 0;
    for (const auto& [id, b] : w.baseObjects()) {
        if (b.type != ash::esm::BaseType::Npc || !b.actor || b.actor->faction.empty()) continue;
        ++members;
        const ash::esm::FactionData* f = w.findFaction(b.actor->faction);
        if (!f) ++unresolved;
        else if (f->ranks.empty()) ++rankless;
        else if (b.actor->stats.rank >= f->ranks.size()) ++badRank;
    }
    std::printf("    %zu faction members, %zu in factions without ranks\n", members, rankless);
    CHECK(members > 1000);
    CHECK_EQ(unresolved, size_t(0));
    CHECK_EQ(badRank, size_t(0));

    Session s(masters().dialogue, w);
    CHECK(s.rankName("Blades", 9) == "Grand Spymaster");
    CHECK(s.rankName("Fighters Guild", 7) == "Guardian");
    CHECK(s.rankName("Mages Guild", 0) == "Associate");
    CHECK(s.rankName("Mages Guild", 10).empty());
    const auto* eydis = w.findBase("eydis fire-eye");
    CHECK(eydis && eydis->actor && eydis->actor->faction == "Fighters Guild" && eydis->actor->stats.rank == 7);
}

TEST(session_faction_class_gmst) {
    REQUIRE_SESSION_DATA();
    const auto& w = masters().world;
    CHECK_EQ(w.factions().size(), size_t(27));  // 22 + 3 + 2, no overlap
    const ash::esm::FactionData* fg = w.findFaction("fighters guild");
    CHECK(fg != nullptr);
    if (fg) {
        CHECK(fg->name == "Fighters Guild");
        CHECK_EQ(fg->ranks.size(), size_t(10));
        CHECK(fg->rankName(0) == "Associate" && fg->rankName(9) == "Master");
        CHECK_EQ(fg->attributes[0], 0);  // Strength
        CHECK_EQ(fg->attributes[1], 5);  // Endurance
        CHECK_EQ(fg->ranks[0].attribute[0], 30);
        CHECK_EQ(fg->ranks[1].skill[0], 10);
        CHECK_EQ(fg->ranks[1].reputation, 5);
        CHECK_EQ(fg->reactions.size(), size_t(13));
        std::map<std::string, int> react;
        for (const auto& r : fg->reactions) react[r.faction] = r.reaction;
        CHECK_EQ(react["Fighters Guild"], 3);
        CHECK_EQ(react["Temple"], -1);
        CHECK_EQ(react["Sixth House"], -3);
        CHECK_EQ(react["Imperial Legion"], 2);
        CHECK_EQ(fg->flags, 0u);
    }
    size_t hidden = 0;
    int minReaction = 0, maxReaction = 0;
    for (const auto& [id, f] : w.factions()) {
        if (f.flags & 1) ++hidden;
        for (const auto& r : f.reactions) {
            minReaction = std::min(minReaction, r.reaction);
            maxReaction = std::max(maxReaction, r.reaction);
            CHECK(w.findFaction(r.faction) != nullptr);
        }
        for (int sk : f.skills) CHECK(sk >= -1 && sk < 27);
    }
    CHECK_EQ(hidden, size_t(3));  // Skaal, Nerevarine, Dark Brotherhood
    CHECK_EQ(minReaction, -8);  // Temple towards Nerevarine
    CHECK_EQ(maxReaction, 3);

    const ash::esm::ClassData* c = w.findClass("Commoner");
    CHECK(c && c->name == "Commoner" && c->description == "NPC Commoner");
    CHECK(w.findClass("Monk Service") != nullptr);
    CHECK_EQ(w.classes().size(), size_t(83));

    CHECK(w.gameString("sDefaultCellname", "?") == "Wilderness");
    CHECK(w.gameString("SDEFAULTCELLNAME", "?") == "Wilderness");
    CHECK(w.gameString("no such setting", "dflt") == "dflt");
    CHECK(w.gameString("iBootsWeight", "dflt") == "dflt");  // an int setting
    CHECK(w.gameString("sServiceTrainingTitle", "").size() > 0);
}

// ---- Session ------------------------------------------------------------------------------------

namespace {
MapTextVariables playerVars() {
    MapTextVariables v;
    v.set("pcname", "Nerevar");
    v.set("pcrace", "Dark Elf");
    v.set("pcclass", "Spellsword");
    v.set("pcrank", "Novice");
    v.set("pcnextrank", "Apprentice");
    v.set("nextpcrank", "Apprentice");
    v.set("pccrimelevel", "40");
    v.setGlobals(&masters().world);
    return v;
}
}  // namespace

// Greetings are checked Greeting 0 .. Greeting 9; the data says so: the last response of Greeting 9 has no
// filters and the comment ";last greeting 9, below this unreachable code".
TEST(session_greeting_order) {
    REQUIRE_SESSION_DATA();
    const auto& db = masters().dialogue;
    for (int i = 0; i <= 9; ++i) {
        const Topic* t = db.find("Greeting " + std::to_string(i));
        CHECK(t && t->type == TopicType::Greeting);
        if (!t) continue;
        size_t unfiltered = 0;
        for (const Response& r : t->responses)
            if (r.actor.empty() && r.race.empty() && r.cls.empty() && r.faction.empty() && r.cell.empty() &&
                r.pcFaction.empty() && r.conditions.empty() && r.disposition == 0 && r.gender < 0 && r.npcRank < 0 && r.pcRank < 0)
                ++unfiltered;
        // Only Greeting 9 has a catch-all, so only an ascending order reaches every greeting topic.
        CHECK_EQ(unfiltered, size_t(i == 9 ? 1 : 0));
        if (i == 9) {
            CHECK(t->responses.back().conditions.empty());
            CHECK(t->responses.back().result.find("last greeting 9") != std::string::npos);
        }
    }
}

// A Seyda Neen NPC greets a fresh player.
TEST(session_greeting_seyda_neen) {
    REQUIRE_SESSION_DATA();
    Session s(masters().dialogue, masters().world);
    MapTextVariables vars = playerVars();
    FakeGame g = speaker("fargoth", "Seyda Neen");
    Line l = s.greeting(g, &vars);
    CHECK(l.response != nullptr);
    CHECK(l.topic == "Greeting 5");
    CHECK(l.text.rfind("Are you the one", 0) == 0);
    CHECK_EQ(l.links.size(), size_t(1));
    if (l.links.size() == 1) {
        CHECK(l.links[0].topic == "ring");
        CHECK(l.text.substr(l.links[0].begin, l.links[0].end - l.links[0].begin) == "ring");
    }
    // Once he has talked to the player: still a Greeting 5 line (his first greeting has no TalkedToPC test).
    g.functions[fn::TalkedToPc] = 1;
    Line again = s.greeting(g, &vars);
    CHECK(again.response && again.topic == "Greeting 5");

    // Elone names her town list; every town is a link.
    FakeGame e = speaker("elone", "Seyda Neen, Arrille's Tradehouse");
    Line el = s.greeting(e, &vars);
    CHECK(el.text.find("I'm Elone, Scout.") != std::string::npos);
    std::set<std::string> topics;
    for (const auto& k : el.links) topics.insert(k.topic);
    for (const char* town : {"Pelagiad", "Balmora", "Caldera", "Ebonheart", "Vivec"}) CHECK(topics.count(town) == 1);

    // Naked player: Greeting 2 objects first.
    FakeGame naked = speaker("fargoth", "Seyda Neen");
    naked.functions[fn::PcClothingModifier] = 0;
    Line n = s.greeting(naked, &vars);
    CHECK(n.topic == "Greeting 2");
}

TEST(session_available_topics) {
    REQUIRE_SESSION_DATA();
    Session s(masters().dialogue, masters().world);
    std::vector<std::string> all;
    for (const Topic& t : masters().dialogue.topics())
        if (t.type == TopicType::Topic) all.push_back(t.id);
    FakeGame g = speaker("arrille", "Seyda Neen, Arrille's Tradehouse");
    auto av = s.availableTopics(all, g);
    const std::vector<std::string> expect = {"Cyrodiilic brandy", "latest rumors", "little advice", "popular potions", "popular scrolls",
                                             "practice your skills", "skooma", "Solstheim", "Telvanni bug musk"};
    CHECK(av == expect);
    // Only known topics are listed, each once, and other topic types never.
    av = s.availableTopics({"skooma", "LITTLE ADVICE", "skooma", "Greeting 5", "no such topic", "Seyda Neen"}, g);
    CHECK((av == std::vector<std::string>{"little advice", "skooma"}));
}

// The Choice flow on a real topic: Sellus Gravius ("chargen class") asks whether the tax collector had
// money on him; each answer is the same topic asked again with Choice = n.
TEST(session_choice_flow) {
    REQUIRE_SESSION_DATA();
    Session s(masters().dialogue, masters().world);
    MapTextVariables vars = playerVars();
    const char* topic = "murder of Processus Vitellius";
    FakeGame g = speaker("chargen class", "Seyda Neen, Census and Excise Office");
    g.journal["mv_deadtaxman"] = 10;
    g.items["bk_seydaneentaxrecord"] = 1;
    g.items["gold_001"] = 250;
    Line ask = s.respond(topic, g, &vars);
    CHECK(ask.response != nullptr);
    CHECK(ask.text.rfind("Murdered? What a waste.", 0) == 0);
    auto opts = parseChoices(ask.result);
    CHECK_EQ(opts.size(), size_t(2));
    if (opts.size() == 2) {
        CHECK(opts[0].text.rfind("Yes, I found", 0) == 0 && opts[0].value == 1);
        CHECK(opts[1].text.rfind("No, he", 0) == 0 && opts[1].value == 2);
    }
    // Without the money, the other question.
    g.items["gold_001"] = 0;
    Line ask2 = s.respond(topic, g, &vars);
    auto opts2 = parseChoices(ask2.result);
    CHECK(opts2.size() == 2 && opts2[0].value == 3 && opts2[1].value == 2);

    // The result script ran `Journal "MV_DeadTaxman" 20`; the player picks each option in turn.
    g.journal["mv_deadtaxman"] = 20;
    Line a1 = s.choose(topic, 1, g, &vars);
    CHECK(a1.text.rfind("You did? How odd", 0) == 0);
    CHECK(a1.text.find("Nerevar") != std::string::npos);  // %PCName
    CHECK(a1.result.find("Journal \"MV_DeadTaxman\" 30") != std::string::npos);
    Line a2 = s.choose(topic, 2, g, &vars);
    CHECK(a2.text.rfind("No? It figures, I suppose.", 0) == 0);
    Line a3 = s.choose(topic, 3, g, &vars);
    CHECK(a3.text.rfind("You've already spent it?", 0) == 0);
    for (const Line* l : {&a1, &a2, &a3}) {
        CHECK(l->response && l->response->conditions.size() == 1);
        if (l->response && !l->response->conditions.empty()) {
            const Condition& c = l->response->conditions[0];
            CHECK(c.kind == ConditionKind::Function && c.function == fn::Choice && c.function == 50);
        }
    }
    // Without a pending choice (the game answers 0), none of the answers is picked.
    Line none = s.respond(topic, g, &vars);
    CHECK(none.response != a1.response && none.response != a2.response && none.response != a3.response);
    // ChoiceContext forwards everything but code 50.
    ChoiceContext cc(g, 7);
    double v = -1;
    CHECK(cc.function(fn::Choice, v) && v == 7);
    CHECK(cc.function(fn::PcHealthPercent, v) && v == 100);
    CHECK(cc.speakerId() == g.speakerId() && cc.journalIndex("MV_DeadTaxman") == 20);
}

TEST(session_parse_choices) {
    auto o = parseChoices("Journal \"X\" 20\r\nChoice \"Yes\" 1 \"No, thanks\" 2\r\n");
    CHECK(o.size() == 2 && o[0].text == "Yes" && o[0].value == 1 && o[1].text == "No, thanks" && o[1].value == 2);
    o = parseChoices("choice, \"A\", 3, \"B\", 4 ; comment \"C\" 5");
    CHECK(o.size() == 2 && o[1].text == "B" && o[1].value == 4);
    o = parseChoices("; Choice \"A\" 1\r\nGoodbye");
    CHECK(o.empty());
    o = parseChoices("MessageBox \"Choice\"\r\nChoice: \"A\" 1");
    CHECK(o.size() == 1 && o[0].value == 1);
}

// Links: case-insensitive, whole words, longest topic first.
TEST(session_links) {
    REQUIRE_SESSION_DATA();
    Session s(masters().dialogue, masters().world);
    auto spans = s.findLinks("Ask about the LATEST RUMORS in seyda neen or Balmora's guilds; Balmoral no.");
    std::vector<std::string> got;
    for (const auto& k : spans) got.push_back(k.topic);
    CHECK((got == std::vector<std::string>{"latest rumors", "Seyda Neen", "Balmora"}));
    if (spans.size() == 3) {
        CHECK_EQ(spans[0].begin, size_t(14));
        CHECK_EQ(spans[0].end, size_t(27));
    }
    // "little advice" wins over a shorter topic starting at the same place, if any.
    spans = s.findLinks("You want a little advice?");
    CHECK(spans.size() == 1 && spans[0].topic == "little advice");
    // Not inside a word.
    CHECK(s.findLinks("Vivecs").empty());

    // Marks made by the writer: a link even inside a word, and the signs are not shown. An unknown name is plain text.
    std::string line = "Un@Vivec#ian @no such topic# a@b, 3, Balmora.";
    spans = s.takeMarks(line);
    CHECK(line == "UnVivecian no such topic a@b, 3, Balmora.");
    CHECK(spans.size() == 2 && spans[0].topic == "Vivec" && spans[0].begin == 2 && spans[0].end == 7 && spans[1].topic == "Balmora");

    // A real response: Elone on Seyda Neen.
    FakeGame e = speaker("elone", "Seyda Neen");
    MapTextVariables vars = playerVars();
    Line l = s.respond("Seyda Neen", e, &vars);
    CHECK(l.text.rfind("The Coastguard cutters", 0) == 0);
    got.clear();
    for (const auto& k : l.links) got.push_back(k.topic);
    CHECK((got == std::vector<std::string>{"Smuggling", "Inner Sea"}));
}

// Every substitution kind, synthetic.
TEST(session_substitute_kinds) {
    REQUIRE_SESSION_DATA();
    Session s(masters().dialogue, masters().world);
    MapTextVariables v = playerVars();
    v.set("name", "Fargoth");
    v.set("race", "Wood Elf");
    v.set("class", "Commoner");
    v.set("faction", "Fighters Guild");
    v.set("rank", "Guardian");
    v.set("nextrank", "Champion");
    v.set("cell", "Seyda Neen");
    v.set("actionactivate", "Space");
    CHECK(s.substitute("%PCName %PCRace %PCClass %PCRank %PCNextRank %NextPCRank %PCCrimeLevel", v) ==
          "Nerevar Dark Elf Spellsword Novice Apprentice Apprentice 40");
    CHECK(s.substitute("%Name the %Race, %Class of the %Faction, %Rank (next %NextRank) in %Cell.", v) ==
          "Fargoth the Wood Elf, Commoner of the Fighters Guild, Guardian (next Champion) in Seyda Neen.");
    CHECK(s.substitute("Press ^ActionActivate.", v) == "Press Space.");
    // Globals, by any case; whole numbers print without a fraction.
    CHECK(s.substitute("%CrimeGoldTurnIn gold, day %contractCalvusDay", v) == "0 gold, day 0");
    v.set("crimegoldturnin", "1250");  // the game's current value
    CHECK(s.substitute("Pay %CrimeGoldTurnIn gold.", v) == "Pay 1250 gold.");
    // Plurals in the data: the longest known prefix, rest kept.
    CHECK(s.substitute("more %PCRaces like you; promising %PCRanks.", v) == "more Dark Elfs like you; promising Novices.");
    // Not tokens: unknown names, a lone sign, printf-style text.
    CHECK(s.substitute("100% sure, %Unknown, 50%.", v) == "100% sure, %Unknown, 50%.");
    CHECK(MapTextVariables::formatGlobal(2.5f) == "2.5");
    CHECK(MapTextVariables::formatGlobal(-3.0f) == "-3");
}

// Every %token in the merged INFO texts is covered by the documented names plus GLOB names (spec §9.5).
TEST(session_substitute_covers_data) {
    REQUIRE_SESSION_DATA();
    Session s(masters().dialogue, masters().world);
    MapTextVariables v = playerVars();
    for (const char* n : {"name", "race", "class", "faction", "rank", "nextrank", "cell"}) v.set(n, "X");
    std::map<std::string, size_t> tokens;
    size_t left = 0;
    for (const Topic& t : masters().dialogue.topics())
        for (const Response& r : t.responses) {
            for (size_t i = r.text.find('%'); i != std::string::npos; i = r.text.find('%', i + 1)) {
                size_t j = i + 1;
                while (j < r.text.size() && (std::isalnum(uint8_t(r.text[j])) || r.text[j] == '_')) ++j;
                if (j > i + 1) tokens[toLowerAscii(r.text.substr(i + 1, j - i - 1))]++;
            }
            const std::string out = s.substitute(r.text, v);
            for (size_t i = out.find('%'); i != std::string::npos; i = out.find('%', i + 1))
                if (i + 1 < out.size() && std::isalpha(uint8_t(out[i + 1]))) {
                    ++left;
                    std::printf("    left: %s\n", out.substr(i, 30).c_str());
                }
        }
    for (const auto& [k, n] : tokens) std::printf("    %%%s x%zu\n", k.c_str(), n);
    CHECK_EQ(left, size_t(0));
    CHECK_EQ(tokens.size(), size_t(19));
}

TEST(session_journal) {
    REQUIRE_SESSION_DATA();
    Session s(masters().dialogue, masters().world);
    MapTextVariables v = playerVars();
    CHECK(s.questName("A1_1_FindSpymaster") == "Report to Caius Cosades");
    CHECK(s.journalText("a1_1_findspymaster", 1, v).rfind("My orders are to go", 0) == 0);
    CHECK(s.journalText("A1_1_FindSpymaster", 2).rfind("Elone at Arrille's", 0) == 0);
    CHECK(s.journalText("A1_1_FindSpymaster", 3).empty());
    CHECK(!s.questFinished("A1_1_FindSpymaster", 14));
    CHECK(s.questFinished("A1_1_FindSpymaster", 18));
    CHECK(s.questFinished("A1_1_FindSpymaster", 20));
    CHECK(s.questFinished("A1_1_FindSpymaster", 22));
    CHECK(s.questName("no such quest").empty());
    CHECK(s.journalText("Seyda Neen", 1).empty());  // not a journal topic
    // A journal entry with %Name is substituted.
    size_t named = 0;
    for (const Topic& t : masters().dialogue.topics()) {
        if (t.type != TopicType::Journal) continue;
        for (const Response& r : t.responses)
            if (r.text.find("%Name") != std::string::npos) {
                MapTextVariables w = v;
                w.set("name", "Someone");
                const std::string out = s.journalText(t.id, r.journalIndex(), w);
                if (out.find("Someone") != std::string::npos && out.find("%Name") == std::string::npos) ++named;
            }
    }
    CHECK(named > 0);
}

// Windows-1252 text comes out as UTF-8.
TEST(session_text_is_utf8) {
    REQUIRE_SESSION_DATA();
    Session s(masters().dialogue, masters().world);
    size_t high = 0, bad = 0;
    for (const Topic& t : masters().dialogue.topics())
        for (const Response& r : t.responses) {
            bool hasHigh = false;
            for (char c : r.text) hasHigh = hasHigh || (uint8_t(c) & 0x80);
            if (!hasHigh) continue;
            ++high;
            const std::string u = t.type == TopicType::Journal ? s.journalText(t.id, r.journalIndex()) : r.text;
            for (size_t i = 0; i < u.size();) {
                const uint8_t c = uint8_t(u[i++]);
                int more = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : -1;
                if (more < 0) { ++bad; break; }
                for (; more > 0 && i < u.size() && (uint8_t(u[i]) & 0xC0) == 0x80; --more) ++i;
                if (more) { ++bad; break; }
            }
        }
    std::printf("    %zu responses with non-ASCII bytes\n", high);
    CHECK_EQ(bad, size_t(0));
}

// Size of the link set: every Topic-type DIAL of the merged masters.
TEST(session_link_topic_count) {
    REQUIRE_SESSION_DATA();
    size_t n = 0;
    for (const Topic& t : masters().dialogue.topics()) n += t.type == TopicType::Topic;
    CHECK_EQ(n, size_t(2098));  // spec §9.3
}
