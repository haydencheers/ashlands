// Plugins (spec/plugins.md), with small files of our own.
#include "test.h"

#include "ash/dialogue/Dialogue.h"
#include "ash/esm/Plugins.h"
#include "ash/script/Vm.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/world/LandEdges.h"
#include "ash/world/SeaFloor.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>

using namespace ash::esm;
namespace fs = std::filesystem;

namespace {

struct Mod {
    std::vector<uint8_t> out;
    size_t start = 0;
    void u32(uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back(uint8_t(v >> (8 * i))); }
    void tag(const char* t) { out.insert(out.end(), t, t + 4); }
    void begin(const char* t) { start = out.size(); tag(t); u32(0); u32(0); u32(0); }
    void end() { const uint32_t n = uint32_t(out.size() - start - 16); std::memcpy(&out[start + 4], &n, 4); }
    void raw(const char* t, const std::vector<uint8_t>& b) { tag(t); u32(uint32_t(b.size())); out.insert(out.end(), b.begin(), b.end()); }
    void str(const char* t, const std::string& s) { std::vector<uint8_t> b(s.begin(), s.end()); b.push_back(0); raw(t, b); }
    void num(const char* t, std::initializer_list<uint32_t> v) { std::vector<uint8_t> b; for (uint32_t x : v) for (int i = 0; i < 4; ++i) b.push_back(uint8_t(x >> (8 * i))); raw(t, b); }
    void at(float x) { uint32_t v; std::memcpy(&v, &x, 4); num("DATA", {v, 0, 0, 0, 0, 0}); }

    explicit Mod(const std::vector<std::string>& masters) {
        begin("TES3");
        std::vector<uint8_t> h(300, 0);
        const float ver = 1.3f;
        std::memcpy(&h[0], &ver, 4);
        std::memcpy(&h[8], "somebody", 8);
        raw("HEDR", h);
        for (const std::string& m : masters) { str("MAST", m); raw("DATA", std::vector<uint8_t>(8, 0)); }
        end();
    }
    void room(const char* name) { begin("CELL"); str("NAME", name); num("DATA", {1, 0, 0}); }
    void land(int x, int y) { begin("CELL"); str("NAME", ""); num("DATA", {0, uint32_t(x), uint32_t(y)}); }
    void level(int x, int y, float height) {  // flat ground, in steps of 8 units
        begin("LAND"); num("INTV", {uint32_t(x), uint32_t(y)}); num("DATA", {1});
        std::vector<uint8_t> h(4 + 65 * 65 + 3, 0);
        std::memcpy(&h[0], &height, 4);
        raw("VHGT", h);
        end();
    }
    void ref(uint32_t n, const char* id, float x) { num("FRMR", {n}); str("NAME", id); at(x); }
    void list(const char* id, std::initializer_list<const char*> what) {
        begin("LEVI"); str("NAME", id); num("DATA", {0}); raw("NNAM", {0}); num("INDX", {uint32_t(what.size())});
        for (const char* w : what) { str("INAM", w); raw("INTV", {1, 0}); }
        end();
    }
    std::unique_ptr<EsmFile> file(const char* name) {
        auto f = std::make_unique<EsmFile>();
        EsmError e;
        CHECK(f->loadFromMemory(out, name, e));
        return f;
    }
};

struct Folder {
    fs::path at = fs::temp_directory_path() / "ash_plugin_test";
    Folder() { fs::remove_all(at); fs::create_directories(at); }
    ~Folder() { std::error_code ec; fs::remove_all(at, ec); }
    std::string write(const std::string& name, const Mod& m) {
        fs::create_directories((at / name).parent_path());
        std::ofstream(at / name, std::ios::binary).write(reinterpret_cast<const char*>(m.out.data()), std::streamsize(m.out.size()));
        return (at / name).generic_string();
    }
};

Mod base() {
    Mod m({});
    m.room("Hall"); m.ref(1, "chair", 10); m.ref(2, "table", 20); m.ref(3, "lamp", 30); m.end();
    m.land(0, 0); m.ref(1, "rock", 1); m.end();
    m.list("loot", {"gold", "ruby"});
    return m;
}

const PlacedRef* find(const MergedCell* c, const char* id) {
    if (c) for (const PlacedRef& r : c->refs) if (r.ref.baseId == id) return &r;
    return nullptr;
}

}  // namespace

TEST(plugins_change_take_away_and_add) {
    Folder dir;
    WorldDatabase db;
    std::string err;
    CHECK(db.addFile(dir.write("Morrowind.esm", base()), err));
    Mod a({"Morrowind.esm"});
    a.room("Hall");
    a.ref(0x01000001, "chair", 99);                       // moved within the room
    a.num("FRMR", {0x01000002}); a.str("NAME", "table"); a.num("DELE", {0}); a.at(20);  // gone
    a.ref(1, "vase", 5);                                  // its own first thing, not the chair
    a.end();
    Mod b({"Morrowind.esm"});
    b.room("Hall"); b.ref(1, "rug", 6); b.end();          // another's first thing
    CHECK(db.addPlugin(a.file("A.esp"), 1, err));
    CHECK(db.addPlugin(b.file("B.esp"), 2, err));
    const MergedCell* hall = db.findInterior("hall");
    CHECK_EQ(hall->refs.size(), size_t(4));
    CHECK(find(hall, "chair") && find(hall, "chair")->ref.pos[0] == 99.f && find(hall, "chair")->ref.refNum == 1);  // as a save knows it
    CHECK(!find(hall, "table"));
    CHECK(find(hall, "lamp"));
    CHECK_EQ(find(hall, "vase")->ref.refNum, 0x01000001u);
    CHECK_EQ(find(hall, "rug")->ref.refNum, 0x02000001u);
}

TEST(plugins_number_things_the_same_in_any_order) {
    Folder dir;
    const std::string own = dir.write("Morrowind.esm", base());
    uint32_t seen[2] = {};
    for (int turn = 0; turn < 2; ++turn) {
        WorldDatabase db;
        std::string err;
        CHECK(db.addFile(own, err));
        Mod a({"Morrowind.esm"}), b({"Morrowind.esm"});
        a.room("Hall"); a.ref(7, "vase", 5); a.end();
        b.room("Hall"); b.ref(7, "rug", 6); b.end();
        if (turn) CHECK(db.addPlugin(b.file("B.esp"), 9, err));
        CHECK(db.addPlugin(a.file("A.esp"), 4, err));
        if (!turn) CHECK(db.addPlugin(b.file("B.esp"), 9, err));
        seen[turn] = find(db.findInterior("hall"), "vase")->ref.refNum;
        CHECK_EQ(find(db.findInterior("hall"), "rug")->ref.refNum, 0x09000007u);
    }
    CHECK_EQ(seen[0], seen[1]);
}

TEST(plugins_build_on_plugins_and_move_things_between_cells) {
    Folder dir;
    WorldDatabase db;
    std::string err;
    CHECK(db.addFile(dir.write("Morrowind.esm", base()), err));
    Mod a({"Morrowind.esm"});
    a.room("Cellar"); a.ref(1, "barrel", 1); a.end();
    a.land(0, 0); a.num("MVRF", {0x01000001}); a.num("CNDT", {3, 4}); a.ref(0x01000001, "rock", 500); a.end();
    CHECK(db.addPlugin(a.file("A.esm"), 5, err));
    CHECK(!find(db.findExterior(0, 0), "rock"));
    CHECK(find(db.findExterior(3, 4), "rock") && db.findExterior(3, 4)->header.gridX == 3);
    // A second one takes the barrel of the first away, and the rock from where the first has put it.
    Mod b({"Morrowind.esm", "A.esm"});
    b.room("Cellar"); b.num("FRMR", {0x02000001}); b.str("NAME", "barrel"); b.num("DELE", {0}); b.at(1); b.end();
    b.land(0, 0); b.num("FRMR", {0x01000001}); b.str("NAME", "rock"); b.num("DELE", {0}); b.at(1); b.end();
    CHECK(db.addPlugin(b.file("B.esp"), 6, err));
    CHECK(db.findInterior("cellar")->refs.empty());
    CHECK(!find(db.findExterior(3, 4), "rock"));
    Mod c({"Morrowind.esm", "Nobody.esm"});
    CHECK(!db.addPlugin(c.file("C.esp"), 7, err));
    CHECK(err.find("Nobody.esm") != std::string::npos);
}

TEST(plugins_lists_are_united) {
    Folder dir;
    WorldDatabase db;
    std::string err;
    CHECK(db.addFile(dir.write("Morrowind.esm", base()), err));
    Mod a({"Morrowind.esm"}), b({"Morrowind.esm"});
    a.list("loot", {"gold", "sword"});           // takes the ruby out, on purpose
    b.list("loot", {"gold", "gold", "ruby", "bow"});
    CHECK(db.addPlugin(a.file("A.esp"), 1, err));
    CHECK_EQ(db.findBase("loot")->leveled->entries.size(), size_t(2));
    CHECK(db.addPlugin(b.file("B.esp"), 2, err));
    CHECK_EQ(db.findBase("loot")->leveled->entries.size(), size_t(5));  // gold twice, ruby, bow, and the first one's sword
}

TEST(plugins_are_found_and_put_in_order) {
    Folder dir;
    dir.write("Big/00 Core/Big Data.esm", Mod({"Morrowind.esm"}));
    dir.write("Big/00 Core/Big Land.esm", Mod({"Morrowind.esm", "Big Data.esm"}));
    dir.write("Small.esp", Mod({"Big Land.esm"}));
    dir.write("Lost.esp", Mod({"Gone.esm"}));
    std::ofstream(dir.at / "Broken.esp", std::ios::binary) << "no plugin";
    std::vector<PluginFile> found = findPlugins((dir.at / "Big").generic_string());
    CHECK_EQ(found.size(), size_t(2));
    for (PluginFile& f : findPlugins(dir.at.generic_string())) found.push_back(f);
    CHECK_EQ(found.size(), size_t(5));
    CHECK(found[0].author == "somebody" && found[1].masters.size() == 2 && found[0].folder.find("00 Core") != std::string::npos);
    std::vector<PluginChoice> choices;
    addFound(choices, found);
    CHECK_EQ(choices.size(), size_t(4));  // not the broken one
    CHECK(!choices[0].on);
    // The player has them the wrong way round.
    std::reverse(choices.begin(), choices.end());
    for (PluginChoice& c : choices) c.on = true;
    const std::vector<PluginChoice> again = parseChoices(writeChoices(choices) + "nonsense\n1 on Twice.esp\n");
    CHECK_EQ(again.size(), size_t(4));
    CHECK(again[0].name == choices[0].name && again[0].slot == choices[0].slot && again[0].on);
    const PluginOrder o = orderPlugins(again, found, {"Morrowind.esm"});
    CHECK_EQ(o.load.size(), size_t(3));
    CHECK(found[o.load[0]].name == "Big Data.esm" && found[o.load[1]].name == "Big Land.esm" && found[o.load[2]].name == "Small.esp");
    CHECK_EQ(o.left.size(), size_t(1));
    CHECK(o.left[0].second.find("Gone.esm") != std::string::npos);
}

TEST(plugins_are_not_needed_for_a_mod_of_looks) {
    Folder dir;
    const auto file = [&](const char* name) { fs::create_directories((dir.at / name).parent_path()); std::ofstream(dir.at / name) << "x"; };
    file("Trees/Textures/tree.dds");
    file("Heads/00 Core/meshes/head.nif");
    file("Heads/01 Large/heads.BSA");
    file("Heads/readme.txt");
    file("Notes/readme.txt");
    file("Textures/loose.dds");  // in no folder of its own
    dir.write("House/House.esp", Mod({"Morrowind.esm"}));
    file("House/Textures/wall.dds");  // comes with the plugin
    const std::vector<PluginFile> found = findLooks(dir.at.generic_string());
    CHECK_EQ(found.size(), size_t(3));
    CHECK(found[0].name == "Heads/00 Core" && found[1].name == "Heads/01 Large" && found[2].name == "Trees" && found[2].isLook);
    std::vector<PluginChoice> choices;
    addFound(choices, findPlugins((dir.at / "House").generic_string()));
    addFound(choices, found);
    for (PluginChoice& c : choices) c.on = true;
    const std::vector<PluginChoice> again = parseChoices(writeChoices(choices));
    CHECK_EQ(again.size(), size_t(4));
    CHECK(again[0].slot == 1 && again[1].slot == 0 && again[3].slot == 0 && again[3].on);
    CHECK_EQ(orderPlugins(again, found, {"Morrowind.esm"}).load.size(), size_t(3));
}

TEST(plugins_keep_their_talk_but_for_what_makes_no_sense) {
    Mod m({});
    const auto topic = [&](const char* id, int kind) { m.begin("DIAL"); m.str("NAME", id); if (kind >= 0) m.raw("DATA", {uint8_t(kind)}); m.end(); };
    const auto line = [&](const char* id, const char* odd, const char* condition) {
        m.begin("INFO"); m.str("INAM", id); m.str("PNAM", ""); m.str("NNAM", ""); m.num("DATA", {0, 0, 0xffffff}); m.str("NAME", id);
        if (*odd) m.num(odd, {1});
        if (*condition) { m.str("SCVR", condition); m.num("INTV", {1}); }
        m.end();
    };
    topic("bread", 0); line("one", "", ""); line("two", "XXXX", ""); line("three", "", "nonsense");
    topic("water", -1); line("lost", "", "");   // new, and of no kind
    topic("bread", -1); line("four", "", "");   // known already
    topic("wine", 0); line("five", "", "");
    ash::dialogue::DialogueDatabase db;
    std::string err;
    CHECK(!db.addFile(*m.file("Odd.esp"), 0, err));
    CHECK(err.find("2 left out") != std::string::npos);
    CHECK(db.find("bread") && db.find("bread")->responses.size() == 3);
    CHECK(!db.find("water"));
    CHECK(db.find("wine") && db.find("wine")->responses.size() == 1);
}

TEST(plugins_scripts_keep_their_variables_when_they_change) {
    using namespace ash::script;
    ScriptLibrary lib;
    lib.addSource("old", "begin old\nshort a\nshort b\nlong c\nfloat d\nend\n");
    lib.addSource("new", "begin new\nshort x\nshort B\nshort a\nfloat d\nfloat c\nend\n");
    Locals was(*lib.find("old"));
    was.shorts = {1, 2}; was.longs = {3}; was.floats = {4.5f};
    CHECK(layoutOf(*lib.find("old")) == "a,b;c;d");
    Locals now(*lib.find("new"));
    carryOver(now, was.shorts, was.longs, was.floats, layoutOf(*lib.find("old")));
    CHECK(now.shorts[0] == 0 && now.shorts[1] == 2 && now.shorts[2] == 1);
    CHECK(now.floats[0] == 4.5f && now.floats[1] == 3.0f);  // it has become a broken number
    Locals same(*lib.find("old"));
    carryOver(same, was.shorts, was.longs, was.floats, "");  // a save from before names were kept
    CHECK(same.shorts[1] == 2 && same.longs[0] == 3);
    std::string told;
    lib.onError = [&](const std::string& e) { told = e; };
    lib.addSource("broken", "begin broken\nif (\nend\n");
    CHECK(!lib.find("broken") && told.find("broken:") == 0);
}

// What is read is UTF-8 from then on, ids too, wherever it lies in a record.
TEST(plugins_have_letters_beyond_english) {
    Mod m({});
    m.begin("MISC"); m.str("NAME", "\xe9p\xe9" "e_d'or"); m.str("FNAM", "\xc9p\xe9" "e \x97 vieille"); m.num("MCDT", {0, 7, 0}); m.end();
    m.begin("CONT"); m.str("NAME", "chest"); m.num("CNDT", {0}); m.num("FLAG", {8});
    std::vector<uint8_t> holds{2, 0, 0, 0};
    const std::string what = "\xe9p\xe9" "e_d'or";
    holds.insert(holds.end(), what.begin(), what.end());
    holds.resize(36);
    m.raw("NPCO", holds);
    m.end();
    m.room("Ma\xeetre's"); m.ref(1, "\xe9p\xe9" "e_d'or", 5); m.end();
    WorldDatabase db;
    std::string err;
    CHECK(db.addPlugin(m.file("a.esp"), 1, err));
    const BaseObject* b = db.findBase("\xc3\xa9p\xc3\xa9" "e_d'or");
    CHECK(b && b->name == "\xc3\x89p\xc3\xa9" "e \xe2\x80\x94 vieille");
    const BaseObject* chest = db.findBase("chest");
    CHECK(chest && chest->container && chest->container->contents.size() == 1 && db.findBase(chest->container->contents[0].second) == b);
    CHECK(db.findInterior("Ma\xc3\xaetre's") != nullptr);
}

TEST(plugins_take_away_and_change_in_part) {
    Mod first({});
    first.begin("FACT"); first.str("NAME", "guild"); first.str("FNAM", "Guild"); first.end();
    first.begin("RACE"); first.str("NAME", "folk"); first.str("FNAM", "Folk"); std::vector<uint8_t> radt(140, 0); radt[136] = 1; first.raw("RADT", radt); first.end();
    first.begin("GLOB"); first.str("NAME", "count"); first.str("FNAM", "s"); first.num("FLTV", {0x40200000}); first.end();
    first.level(3, 4, 11.f);
    first.level(5, 4, 12.f);
    first.room("Old Room"); first.ref(1, "x", 1); first.end();
    Mod second({"first.esm"});
    for (const char* t : {"FACT", "RACE"}) { second.begin(t); second.str("NAME", t[0] == 'F' ? "guild" : "folk"); second.num("DELE", {0}); second.end(); }
    second.begin("GLOB"); second.str("NAME", "count"); second.str("FNAM", "f"); second.num("FLTV", {0x40200000}); second.end();
    second.begin("LAND"); second.num("INTV", {3, 4}); second.num("DATA", {2}); second.raw("VCLR", std::vector<uint8_t>(65 * 65 * 3, 9)); second.end();
    second.begin("LAND"); second.num("INTV", {5, 4}); second.raw("VHGT", {1, 2, 3}); second.end();  // damaged: left out alone
    second.begin("CELL"); second.str("NAME", "Old Room"); second.num("DATA", {1, 0, 0}); second.num("DELE", {0}); second.end();
    second.room("New Room"); second.end();
    WorldDatabase db;
    std::string err;
    CHECK(db.addPlugin(first.file("first.esm"), 1, err) && db.globals().at("count") == 2.f);
    CHECK(db.addPlugin(second.file("second.esp"), 2, err));
    CHECK(!db.findFaction("guild") && db.findRace("folk") && !(db.findRace("folk")->flags & 1));
    CHECK(db.globals().at("count") == 2.5f);
    const MergedLand* l = db.findLand(3, 4);
    CHECK(l && l->land.hasHeights && l->land.heightBase == 11.f && l->land.hasColors && l->land.colors[0] == 9);
    CHECK(db.findLand(5, 4) && db.findLand(5, 4)->land.heightBase == 12.f && db.leftOut().size() == 1);
    CHECK(!db.findInterior("old room") && db.findInterior("new room"));
}

TEST(plugins_lie_in_folders_with_any_letters) {
    Folder dir;
    const std::string name = "M\xC3\xB6" "bel \xC5\x81\xC3\xB3" "d\xC5\xBA";  // in UTF-8
    const fs::path at = dir.at / fs::path(std::u8string(name.begin(), name.end()));
    fs::create_directories(at);
    Mod m({});
    { std::ofstream out(at / "Plain.esp", std::ios::binary); out.write(reinterpret_cast<const char*>(m.out.data()), std::streamsize(m.out.size())); }
    const std::vector<PluginFile> found = findPlugins(dir.at.generic_string());
    CHECK_EQ(found.size(), size_t(1));
    EsmFile f;
    EsmError e;
    CHECK(f.load(found.at(0).path, e));
}

TEST(plugins_cut_land_goes_on_beyond_its_edge) {
    Folder dir;
    WorldDatabase db;
    std::string err;
    Mod m({});
    for (int x = 0; x < 2; ++x) { m.land(x, 0); m.end(); m.level(x, 0, 100); }  // two squares of dry land, 800 units high
    m.land(20, 0); m.end(); m.level(20, 0, -20);                                  // and one of sea
    CHECK(db.addFile(dir.write("Morrowind.esm", m), err));
    const ash::world::LandEdges edges(db);
    CHECK_EQ(edges.cuts().size(), size_t(6 * 8));  // six sides, each in eight parts; none between the two, none at the sea
    CHECK(edges.beyond(2, 0) && edges.beyond(2, 0)->x == 1);
    CHECK(edges.beyond(3, 0));
    CHECK(edges.ground(2, 0, 0, 5).x == 1 && edges.ground(2, 0, 0, 5).tx == 15 && edges.ground(2, 0, 0, 5).ty == 5);  // beside the cut: what is on its other side
    CHECK(edges.ground(3, 0, 8, 8).x == 1);
    CHECK(!edges.beyond(1, 0) && !edges.beyond(5, 0) && !edges.beyond(21, 0));
    const ash::world::LandEdges::Cut* cut = nullptr;
    const float size = ash::esm::kCellSize;
    CHECK(std::abs(edges.distance(2 * size - 500, 0.5f * size, 4000, &cut) - 500) < 1 && cut && cut->out == 0);
    CHECK_EQ(edges.distance(20.5f * size, 0.5f * size, 4000, &cut), 4000.f);
    CHECK(!cut);
    const auto at = [&](int x, int gx, int gy) { return ash::esm::accumulateHeights(ash::world::seaFloor(db, x, 0, &edges))[size_t(gy * 65 + gx)] * ash::esm::kLandHeightScale; };
    CHECK(std::abs(at(2, 0, 30) - 800) < 9);                       // meets the land
    CHECK(at(2, 60, 30) > 0 && at(3, 30, 30) > 0);                 // and is land
    CHECK(std::abs(at(2, 64, 30) - at(3, 0, 30)) < 9);             // of one piece
    CHECK(at(6, 30, 30) < -1500);                                  // in the end the sea
    CHECK(ash::esm::accumulateHeights(ash::world::seaFloor(db, 2, 0))[size_t(30 * 65 + 60)] < 0);  // without: a floor, as before
}

// A line of talk goes where its author put it, but not because of a neighbour its author could not know.
TEST(plugins_move_lines_of_talk) {
    const auto talk = [](Mod& m) { m.begin("DIAL"); m.str("NAME", "the weather"); m.raw("DATA", {0}); m.end(); };
    const auto line = [](Mod& m, const char* id, const char* prev, const char* next, const char* text) {
        m.begin("INFO"); m.str("INAM", id); m.str("PNAM", prev); m.str("NNAM", next); m.num("DATA", {0, 0, 0xffffffffu}); m.raw("NAME", std::vector<uint8_t>(text, text + std::strlen(text))); m.end();
    };
    Mod game({});
    talk(game);
    line(game, "a", "", "b", "A"); line(game, "b", "a", "c", "B"); line(game, "c", "b", "d", "C"); line(game, "d", "c", "", "D");
    Mod adds({"game.esm"});  // X between A and B
    talk(adds);
    line(adds, "a", "", "x", "A"); line(adds, "x", "a", "b", "X"); line(adds, "b", "x", "c", "B");
    Mod rewords({"game.esm"});  // only other words for B; its place as in the game
    talk(rewords);
    line(rewords, "b", "a", "c", "B2");
    Mod moves({"game.esm"});  // D to the front
    talk(moves);
    line(moves, "a", "d", "b", "A"); line(moves, "d", "", "a", "D"); line(moves, "c", "b", "", "C");
    Mod later({"game.esm"});  // D behind a line that comes after it in the file
    talk(later);
    line(later, "d", "y", "b", "D"); line(later, "y", "a", "d", "Y");
    const auto order = [&](std::vector<std::pair<const Mod*, const char*>> with) {
        ash::dialogue::DialogueDatabase db;
        std::string err, all;
        uint16_t i = 0;
        CHECK(db.addFile(*Mod(game).file("game.esm"), i++, err));
        for (const auto& [m, name] : with) CHECK(db.addFile(*Mod(*m).file(name), i++, err));
        for (const auto& r : db.find("the weather")->responses) all += r.text + " ";
        return all;
    };
    CHECK(order({}) == std::string("A B C D "));
    CHECK(order({{&adds, "adds.esp"}}) == std::string("A X B C D "));
    CHECK(order({{&adds, "adds.esp"}, {&rewords, "rewords.esp"}}) == std::string("A X B2 C D "));
    CHECK(order({{&moves, "moves.esp"}}) == std::string("D A B C "));
    CHECK(order({{&adds, "adds.esp"}, {&moves, "moves.esp"}}) == std::string("D A X B C "));
    CHECK(order({{&later, "later.esp"}}) == std::string("A Y D B C "));
}

// Ground is known by its name, whoever made the land that has it.
TEST(plugins_give_a_ground_another_picture) {
    const auto ground = [](Mod& m, const char* id, uint32_t n, const char* picture) { m.begin("LTEX"); m.str("NAME", id); m.num("INTV", {n}); m.str("DATA", picture); m.end(); };
    Mod game({});
    ground(game, "Sand", 0, "sand.tga"); ground(game, "Mud", 1, "mud.tga");
    Mod mod({"game.esm"});
    ground(mod, "sand", 5, "fine_sand.tga");
    Folder dir;
    WorldDatabase db;
    std::string err;
    CHECK(db.addFile(dir.write("game.esm", game), err));
    CHECK(db.addPlugin(mod.file("mod.esp"), 1, err));
    CHECK(db.findLandTexture(0, 1)->texture == std::string("fine_sand.tga"));
    CHECK(db.findLandTexture(0, 2)->texture == std::string("mud.tga"));
    CHECK(db.findLandTexture(1, 6)->texture == std::string("fine_sand.tga"));
}

// Which letters a file has is told by its text.
TEST(plugins_have_polish_and_russian_letters) {
    const auto named = [](const char* text, const char* book) {
        Mod m({});
        m.begin("MISC"); m.str("NAME", "thing"); m.str("FNAM", text); m.end();
        m.begin("BOOK"); m.str("NAME", "book"); m.str("FNAM", "b"); m.str("TEXT", book); m.end();
        return m;
    };
    const auto read = [&](Mod m, int page) {
        const auto f = m.file("x.esm");
        CHECK_EQ(f->page(), page);
        WorldDatabase db;
        std::string err;
        Folder dir;
        CHECK(db.addFile(dir.write("x.esm", m), err));
        return db.findBase("thing")->name;
    };
    // "Miecz ze złota", with a book of Polish words; "Меч", with one of Russian ones; "Épée", with French
    CHECK(read(named("Miecz ze z\xb3ota", "Je\xb9li za\xbf\xf3\xb3\xe6 g\xea\x9cl\xb9 ja\x9f\xf1, by\xb3o by\xb3o"), 1250) == std::string("Miecz ze z\xc5\x82ota"));
    CHECK(read(named("\xcc\xe5\xf7", "\xcf\xf0\xe8\xe2\xe5\xf2, \xf7\xf3\xe6\xe5\xe7\xe5\xec\xe5\xf6"), 1251) == std::string("\xd0\x9c\xd0\xb5\xd1\x87"));
    CHECK(read(named("\xc9p\xe9" "e", "\xbfQu\xe9? \xe0 c\xf4t\xe9, \xe7" "a, \x93o\xf9\x94, c\x9cur, na\xefve"), 1252) == std::string("\xc3\x89p\xc3\xa9" "e"));
    // Too little to tell by: as in the game it is played with.
    Mod small({"x.esm"});
    small.begin("MISC"); small.str("NAME", "other"); small.str("FNAM", "\xcb\xf3\xea"); small.end();
    WorldDatabase db;
    std::string err;
    Folder dir;
    CHECK(db.addFile(dir.write("x.esm", named("\xcc\xe5\xf7", "\xcf\xf0\xe8\xe2\xe5\xf2, \xf7\xf3\xe6\xe5\xe7\xe5\xec\xe5\xf6")), err));
    CHECK(db.addPlugin(small.file("small.esp"), 1, err));
    CHECK(db.findBase("other")->name == std::string("\xd0\x9b\xd1\x83\xd0\xba"));
}

// When all numbers are given, one whose plugin is off and gone is given again.
TEST(plugins_give_a_number_again) {
    std::vector<PluginChoice> choices;
    std::vector<PluginFile> found;
    for (int i = 1; i <= 126; ++i) {
        choices.push_back({"p" + std::to_string(i) + ".esp", i, i == 3});
        if (i != 3 && i != 50 && i != 60) { PluginFile f; f.name = choices.back().name; found.push_back(f); }
    }
    PluginFile a; a.name = "new.esp"; found.push_back(a);
    addFound(choices, found);
    CHECK_EQ(choices.size(), size_t(126));
    CHECK(choices.back().name == std::string("new.esp"));
    CHECK_EQ(choices.back().slot, 50);  // not 3: that one is switched on still
    PluginFile b; b.name = "newer.esp"; found.push_back(b);
    PluginFile c; c.name = "newest.esp"; found.push_back(c);
    addFound(choices, found);
    CHECK_EQ(choices.back().slot, 60);
    CHECK_EQ(choices.size(), size_t(126));  // and no room for the last
}
