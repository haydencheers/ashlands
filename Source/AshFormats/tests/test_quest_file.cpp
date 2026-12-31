#include "test.h"

#include "ash/quest/TargetFile.h"
#include "ash/quest/Targets.h"
#include "ash/quest/Wording.h"

#include <fstream>
#include <iterator>
#include <set>

using namespace ash;
using namespace ash::quest;

namespace {

// A stand-in for the game's state.
struct Fake {
    std::map<std::string, int> dead, carried, journal;
    std::set<std::string> kept;
    std::string cell, speaker, book;

    World world() const {
        const auto count = [](const std::map<std::string, int>& m) {
            return [&m](const std::string& id) { const auto i = m.find(id); return i == m.end() ? 0 : i->second; };
        };
        return {count(dead), count(carried), count(journal), [this](const std::string& k) { return kept.count(k) > 0; }, cell, speaker, book};
    }
    // One look, as the game takes it: new keys are kept.
    Progress look(const TargetFiles& f, const char* quest, int index) {
        Progress p = f.progress(quest, index, world());
        kept.insert(p.remember.begin(), p.remember.end());
        return p;
    }
};

std::string ids(const Progress& p) {
    std::string s;
    for (const Goal* g : p.targets) s += (s.empty() ? "" : ",") + g->id;
    return s;
}

std::string file(const std::string& quests) { return "{ \"format\": 1, \"quests\": {" + quests + "} }"; }

bool says(const TargetFiles::Report& r, const char* what) {
    for (const std::string& line : r) if (line.find(what) != std::string::npos) return true;
    return false;
}

// Our own file, found beside this source file.
std::string ourFile() {
    const std::filesystem::path here(__FILE__);
    std::ifstream in(here.parent_path() / "../../../Ashlands/Content/Ashlands/Data/quest-targets.json", std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

TargetFiles ours() {
    TargetFiles f;
    TargetFiles::Report r;
    CHECK(f.add(ourFile(), "ours", r));
    CHECK(r.empty());
    return f;
}

}  // namespace

TEST(target_file_blades_errand) {
    const TargetFiles f = ours();
    Fake g;
    g.speaker = "caius cosades";
    CHECK(ids(g.look(f, "blades_elone2", 1)) == "elone");
    g.speaker.clear();
    CHECK(!g.look(f, "Blades_Elone2", 1).finished);
    g.speaker = "Elone";
    CHECK(g.look(f, "blades_elone2", 1).finished);
    g.speaker.clear();  // once done, done
    const Progress p = g.look(f, "blades_elone2", 1);
    CHECK(p.finished && p.targets.empty() && p.remember.empty());
}

TEST(target_file_nine_toes_advice_finishes_at_once) {
    const TargetFiles f = ours();
    Fake g;
    CHECK(g.look(f, "blades_Nine_Toes", 1).finished);
    CHECK(ids(g.look(f, "blades_nine_toes2", 1)) == "nine_toes");
}

TEST(target_file_egg_poachers) {
    const TargetFiles f = ours();
    for (int index : {1, 10}) {
        Fake g;
        CHECK(ids(g.look(f, "FG_Egg_Poachers", index)) == "sevilo othan,daynila valas");
        g.dead["sevilo othan"] = 1;
        CHECK(ids(g.look(f, "FG_Egg_Poachers", index)) == "daynila valas");
        g.dead["daynila valas"] = 1;
        const Progress p = g.look(f, "FG_Egg_Poachers", index);
        CHECK(ids(p) == "eydis fire-eye" && !p.finished);
    }
}

TEST(target_file_telvanni_agents) {
    const TargetFiles f = ours();
    Fake g;
    CHECK(g.look(f, "FG_Telvanni_agents", 1).targets.size() == 4);
    for (const char* id : {"alynu aralen", "sathasa nerothren", "fothyna herothran"}) g.dead[id] = 1;
    CHECK(ids(g.look(f, "FG_Telvanni_agents", 1)) == "alveleg");
    g.dead["alveleg"] = 1;
    CHECK(ids(g.look(f, "FG_Telvanni_agents", 1)) == "eydis fire-eye");
}

TEST(target_file_items_deaths_and_branches) {
    const TargetFiles f = ours();
    Fake g;
    CHECK(ids(g.look(f, "FG_Sottilde", 10)) == "sottilde");
    g.dead["sottilde"] = 1;  // the book is still on her
    CHECK(ids(g.look(f, "FG_Sottilde", 10)) == "sottilde");
    g.carried["bk_sottildescodebook"] = 1;
    CHECK(ids(g.look(f, "FG_Sottilde", 10)) == "eydis fire-eye");
    g.carried.clear();  // laid down again: it is wanted again
    CHECK(ids(g.look(f, "FG_Sottilde", 10)) == "sottilde");
    // The dead are not pointed at even where that ends nothing.
    g.dead["dangor"] = 1;
    const Progress p = g.look(f, "FG_ElithPalSupply", 10);
    CHECK(p.step && p.targets.empty());
    // A quest whose bad branch has a higher number than its good one.
    g.journal["a1_6_addhiranirrinformant"] = 56;
    CHECK(ids(g.look(f, "A1_V_VivecInformants", 1)) == "vivec, st. olms,huleeya,mehra milo");
    g.journal["a1_6_addhiranirrinformant"] = 45;
    CHECK(ids(g.look(f, "A1_V_VivecInformants", 1)) == "huleeya,mehra milo");
}

TEST(target_file_given_entered_any) {
    TargetFiles f;
    TargetFiles::Report r;
    CHECK(f.add(file(R"("Q": {
        "1": { "steps": [ { "targets": [ { "actor": "A", "done": { "given": "Ring" } } ], "goal": "first" },
                          { "targets": [ { "place": "Some Cave", "done": "entered" } ] } ], "finishes": true },
        "2, 3": { "need": "any", "targets": [ { "actor": "a", "done": "spoken" }, { "actor": "b", "done": "spoken" } ], "finishes": true } })"), "f", r));
    CHECK(r.empty());
    Fake g;
    CHECK(ids(g.look(f, "q", 1)) == "a");  // not carried yet is not the same as given
    CHECK(g.look(f, "q", 1).step->line == "first");
    g.cell = "Some Cave, Deep";  // the first step is still open: does not count yet
    g.carried["ring"] = 1;
    CHECK(ids(g.look(f, "q", 1)) == "a");
    g.cell.clear();
    g.carried.clear();
    CHECK(ids(g.look(f, "q", 1)) == "some cave");
    g.carried["ring"] = 1;  // bought again: still done
    CHECK(ids(g.look(f, "q", 1)) == "some cave");
    g.cell = "some cave, deep";
    CHECK(g.look(f, "q", 1).finished);
    g.cell.clear();
    CHECK(g.look(f, "q", 1).finished);
    CHECK(ids(g.look(f, "q", 3)) == "a,b");
    g.speaker = "b";
    CHECK(g.look(f, "q", 3).finished);
    g.speaker.clear();
    CHECK(!g.look(f, "q", 2).finished);  // each entry keeps its own account
}

TEST(target_file_priority) {
    TargetFiles f;
    TargetFiles::Report r;
    CHECK(f.add(file(R"("q": { "1": { "targets": [ { "actor": "base" } ] }, "2": { "targets": [ { "actor": "base" } ] } })"), "base", r));
    CHECK(f.add(file(R"("Q": { "2": { "targets": [ { "actor": "mod" } ] } })"), "mod", r));
    CHECK(f.add(file(R"("Q": { "1": { "targets": [ { "actor": 5 } ] } })"), "bad mod", r));
    CHECK(f.find("q", 1)->steps[0].targets[0].id == "base");
    CHECK(f.find("q", 2)->source == "mod");
    CHECK(!f.find("q", 3) && !f.find("other", 1));
    CHECK(r.size() == 1 && says(r, "bad mod: Q 1: skipped"));
}

TEST(target_file_bad_input) {
    TargetFiles f;
    TargetFiles::Report r;
    CHECK(!f.add("{ \"format\": 1,\n \"quests\": {\n oops } }", "a", r) && says(r, "a: refused: not valid JSON (near line 3)"));
    CHECK(!f.add("", "b", r));
    CHECK(!f.add("[]", "c", r));
    CHECK(!f.add(R"({ "quests": {} })", "d", r));
    CHECK(!f.add(R"({ "format": 2, "quests": {} })", "e", r) && says(r, "newer"));
    CHECK(!f.add(R"({ "format": 1 })", "f", r));
    CHECK(f.all().empty());

    // Each of these is left out; the good one among them is kept.
    r.clear();
    const char* bad[] = {
        R"({})", R"(7)", R"({ "targets": {} })", R"({ "targets": [ {} ] })", R"({ "targets": [ { "monster": "x" } ] })",
        R"({ "targets": [ { "actor": "x", "place": "y" } ] })", R"({ "targets": [ { "actor": "" } ] })",
        R"({ "targets": [ { "actor": "x", "done": "carried" } ] })", R"({ "targets": [ { "actor": "x", "done": "slain" } ] })",
        R"({ "targets": [ { "actor": "x", "done": [] } ] })", R"({ "targets": [ { "actor": "x", "done": { "dead": "x", "count": 0 } } ] })",
        R"({ "targets": [ { "actor": "x", "done": { "dead": "x", "spoken": "x" } } ] })",
        R"({ "targets": [ { "actor": "x", "done": { "journal": "q" } } ] })",
        R"({ "targets": [ { "actor": "x", "done": { "journal": "q", "index": 9, "below": 9 } } ] })",
        R"({ "targets": [ { "circle": [1, 2] } ] })", R"({ "targets": [ { "circle": [1, 2, 0] } ] })",
        R"({ "targets": [], "need": "most" })", R"({ "steps": [] })", R"({ "steps": [ { "targets": [] } ] })",
        R"({ "steps": [ { "targets": [ { "actor": "x" } ] }, { "targets": [ { "actor": "y" } ] } ] })",
        R"({ "targets": [ { "actor": "x" } ], "finishes": true })", R"({ "targets": [], "steps": [] })"};
    std::string all;
    int n = 0;
    for (const char* b : bad) all += "\"" + std::to_string(++n) + "\": " + b + ", ";
    CHECK(f.add(file("\"q\": { " + all + "\"x\": { \"targets\": [] }, \"1000\": { \"targets\": [ { \"actor\": \"ok\", \"colour\": 1 } ] } }"), "g", r));
    CHECK(f.all().at("q").size() == 1 && f.find("q", 1000));
    CHECK_EQ(int(r.size()), n + 2);  // each of them, the key that is no number, and the unknown field
    CHECK(says(r, "\"colour\""));
}

TEST(target_file_example_in_the_document) {
    std::ifstream in(std::filesystem::path(__FILE__).parent_path() / "../../../docs/quest-targets.md", std::ios::binary);
    const std::string doc{std::istreambuf_iterator<char>(in), {}};
    const size_t from = doc.find("```json"), to = doc.find("```", from + 7);
    CHECK(from != std::string::npos && to != std::string::npos);
    if (to == std::string::npos) return;
    TargetFiles f;
    TargetFiles::Report r;
    CHECK(f.add(doc.substr(from + 7, to - from - 7), "doc", r));
    CHECK(r.empty() && f.find("mymod_lostring", 30));
}

TEST(target_file_ids_in_the_games_encoding) {
    TargetFiles f;
    TargetFiles::Report r;
    CHECK(f.add("\xEF\xBB\xBF" + file("\"q\": { \"1\": { \"targets\": [ { \"actor\": \"Ren\xC3\xA9\" } ] }, \"2\": { \"targets\": [ { \"actor\": \"\xE6\x97\xA5\" } ] } }"), "f", r));
    CHECK(f.find("q", 1) && f.find("q", 1)->steps[0].targets[0].id == "ren\xE9");
    CHECK(!f.find("q", 2));
    CHECK(partOfPlace("Arkngthand, Hall", "arkngthand") && partOfPlace("Vas", "vas") && !partOfPlace("Vassir", "vas"));
    CHECK(inPlace("Vivec, Arena", "vivec") && !inPlace("Vivec, Arena", ""));
}

TEST(target_file_on_the_game_data) {
    const std::string dir = ashtest::dataDir();
    if (dir.empty()) { ashtest::g_skipped = true; return; }
    esm::WorldDatabase db;
    std::string err;
    CHECK(db.addFile(dir + "/Morrowind.esm", err));  // without the expansions, whose quests must then pass in silence
    dialogue::DialogueDatabase dlg;
    CHECK(dlg.addFile(*db.files()[0], 0, err));
    TargetFiles f = ours();
    TargetFiles::Report r;
    CHECK(f.add(file(R"("FG_Egg_Poachers": { "1": { "targets": [ { "actor": "nobody at all" } ] } }, "No_Such_Quest": { "1": { "targets": [ { "actor": "x" } ] } })"), "mod", r));
    CHECK(f.dropUnknown(db, dlg, r) > 100);
    CHECK(r.size() == 1 && says(r, "nobody at all"));
    CHECK(f.find("FG_Egg_Poachers", 1) && f.find("FG_Egg_Poachers", 1)->source == "ours");  // the next file takes over
    CHECK(!f.find("No_Such_Quest", 1));

    Targets t;
    t.build(db, dlg);
    const auto spot = [&](Where where, const char* id) {
        Goal g;
        g.where = where;
        g.id = id;
        return t.spot(g);
    };
    CHECK(spot(Where::Place, "balmora").radius > 8192 && spot(Where::Place, "balmora").places.size() == 1);
    CHECK(spot(Where::Region, "sheogorad").radius > 0);
    const auto club = spot(Where::Place, "balmora, south wall cornerclub");
    CHECK(club.radius == 0 && !club.places.empty() && club.places[0].cell == "balmora, south wall cornerclub");
    CHECK(!spot(Where::Place, "arkngthand").places.empty());
    CHECK(spot(Where::Actor, "rat_cave_fgrh").places.size() == 3);
}

// The line on the screen (ash/quest/Wording.h).
TEST(quest_goals_in_words) {
    if (ashtest::dataDir().empty()) { ashtest::g_skipped = true; return; }
    esm::WorldDatabase db;
    dialogue::DialogueDatabase dlg;
    std::string err;
    CHECK(db.addFile(ashtest::dataDir() + "/Morrowind.esm", err));
    Targets places;
    places.build(db, dlg);
    TargetFiles files;
    TargetFiles::Report report;
    CHECK(files.add(R"({"format": 1, "quests": {"q": {
        "1": {"steps": [{"targets": [{"object": "misc_skull_llevule", "done": "carried"}]}, {"targets": [{"actor": "sharn gra-muzgob"}]}]},
        "2": {"targets": [{"actor": "caius cosades"}]},
        "3": {"targets": [{"actor": "rat", "done": {"dead": "rat", "count": 3}}]},
        "4": {"targets": [{"place": "Suran"}, {"actor": "vivec_god"}], "need": "any"},
        "5": {"targets": [{"place": "Suran"}], "goal": "Our own words"},
        "6": {"targets": [{"actor": "caius cosades"}, {"actor": "sharn gra-muzgob"}]},
        "7": {"targets": [{"actor": "caius cosades"}, {"actor": "sharn gra-muzgob"}, {"actor": "huleeya"}]}
    }}})", "test", report));
    const auto line = [&](int index, size_t step, const char* cell = "") {
        const Entry* e = files.find("q", index);
        if (!e || e->steps.size() <= step) return std::string("none");
        std::vector<const Goal*> open;
        for (const Goal& g : e->steps[step].targets) open.push_back(&g);
        return goalLine(*e, e->steps[step], open, db, places, cell);
    };
    const std::string get = line(1, 0), take = line(1, 1), speak = line(2, 0), kill = line(3, 0), either = line(4, 0);
    CHECK(get.rfind("Get the Skull", 0) == 0);
    CHECK(take.rfind("Take the Skull", 0) == 0 && take.find(" to Sharn gra-Muzgob in Balmora, Guild of Mages") != std::string::npos);
    CHECK(speak == "Speak to Caius Cosades in Balmora, Caius Cosades' House");
    CHECK(line(2, 0, "balmora, caius cosades' house") == "Speak to Caius Cosades");
    CHECK(kill == "Kill 3 Rat");
    CHECK(either.rfind("Look around in Suran, or speak to Vivec", 0) == 0);
    CHECK(line(5, 0) == "Our own words");
    CHECK(line(7, 0) == "Speak to Caius Cosades in Balmora, Caius Cosades' House; Sharn gra-Muzgob in Balmora, Guild of Mages; and Huleeya in Vivec, Black Shalk Cornerclub");
    // Each with their own place; who is in the room comes last.
    CHECK(line(6, 0) == "Speak to Caius Cosades in Balmora, Caius Cosades' House and Sharn gra-Muzgob in Balmora, Guild of Mages");
    CHECK(line(6, 0, "balmora, caius cosades' house") == "Speak to Sharn gra-Muzgob in Balmora, Guild of Mages and Caius Cosades");
}

TEST(a_book_read_ends_a_step) {
    TargetFiles f;
    std::vector<std::string> r;
    CHECK(f.add(file(R"("q": { "1": { "steps": [ { "targets": [ { "object": "log", "done": "read" } ] }, { "targets": [ { "place": "Town" } ] } ] } })"), "f", r));
    CHECK(r.empty());
    Fake g;
    CHECK(ids(g.look(f, "q", 1)) == "log");
    g.book = "Log";
    g.look(f, "q", 1);
    g.book.clear();
    CHECK(ids(g.look(f, "q", 1)) == "town");
}
