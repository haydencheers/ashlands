// Plugins that add living things (ash/lively, docs/plugin-lively-world.md).
#include "test.h"

#include "ash/dialogue/Dialogue.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/lively/Lively.h"
#include "ash/quest/TargetFile.h"
#include "ash/quest/Targets.h"

#include <cmath>
#include <fstream>
#include <iterator>

using namespace ash;
using namespace ash::lively;

namespace {
// A plugin with one entry: the given fields after an id and a region.
std::string with(const std::string& fields) {
    return R"({"format":1,"id":"Test-One","name":"Test","version":"1","enemies":[{"id":"wilds","regions":["Bitter Coast Region"],)" + fields + "}]}";
}
const char* const kPlain = R"("list":"ex_bittercoast_lev+0","perCell":[1,2],"group":[1,3])";
bool noted(const Plugin& p, const std::string& what) {
    for (const std::string& n : p.notes)
        if (n.find(what) != n.npos) return true;
    return false;
}
// Left out with a note that says why, and the plugin still loads.
bool refused(const std::string& fields, const std::string& why) {
    Plugin p;
    std::string err;
    return readPlugin(with(fields), p, err) && p.enemies.empty() && noted(p, why);
}
const esm::WorldDatabase& world() {
    static esm::WorldDatabase* db = [] {
        auto* d = new esm::WorldDatabase;
        std::string err;
        for (const char* m : {"/Morrowind.esm", "/Tribunal.esm", "/Bloodmoon.esm"}) CHECK(d->addFile(ashtest::dataDir() + m, err));
        return d;
    }();
    return *db;
}
Enemies wilds() {
    Plugin p;
    std::string err;
    CHECK(readPlugin(with(std::string(kPlain) + R"(,"clear":{"towns":30,"people":15})"), p, err));
    return p.enemies.at(0);
}
float metres(float ax, float ay, float bx, float by) { return std::hypot(ax - bx, ay - by) / kMetre; }
}  // namespace

TEST(lively_reads_a_plugin) {
    Plugin p;
    std::string err;
    CHECK(readPlugin(with(std::string(kPlain) + R"(,"hours":[20,6],"weather":["rain","Clear"],"clear":{"player":70},"returnsAfterDays":5)"), p, err));
    CHECK(p.id == "test-one");
    CHECK(p.notes.empty());
    CHECK_EQ(p.enemies.size(), size_t(1));
    const Enemies& e = p.enemies.at(0);
    CHECK(e.regions.at(0) == "bitter coast region");
    CHECK(e.perCell.least == 1 && e.perCell.most == 2 && e.group.most == 3);
    CHECK(e.clear.player == 70 && e.clear.doors == 40);
    CHECK(e.returnsAfterDays == 5);
    CHECK(isTime(e, 23, 0) && isTime(e, 3, 4) && !isTime(e, 12, 0));  // over midnight
    CHECK(!isTime(e, 23, 1));                                         // cloudy is not asked for
    Enemies day;
    day.from = 7, day.to = 20;
    CHECK(isTime(day, 7, 3) && isTime(day, 19.9f, 9) && !isTime(day, 20, 0) && !isTime(day, 3, 0));
}

TEST(lively_leaves_out_what_it_does_not_know) {
    CHECK(refused(std::string(kPlain) + R"(,"colour":"red")", "colour"));
    CHECK(refused(std::string(kPlain) + R"(,"clear":{"moons":3})", "moons"));
    CHECK(refused(std::string(kPlain) + R"(,"weather":["hail"])", "hail"));
    CHECK(refused(R"("perCell":[1,2],"group":[1,3])", "either list or creatures"));
    CHECK(refused(R"("list":"a","creatures":["b"],"perCell":[1,2],"group":[1,3])", "either list or creatures"));
    CHECK(refused(R"("list":"a","perCell":[2,1],"group":[1,3])", "perCell"));
    CHECK(refused(R"("list":"a","perCell":[1,200],"group":[1,3])", "perCell"));
    CHECK(refused(R"("list":"a","perCell":[1,2],"group":[0,3])", "group"));
    CHECK(refused(R"("creatures":[["rat",-1]],"perCell":[1,2],"group":[1,1])", "share"));
    // One bad entry does not take the good one with it.
    Plugin p;
    std::string err;
    std::string two = with(kPlain);
    two.insert(two.size() - 2, R"(,{"id":"bad"},{"id":"wilds","regions":["x"],"list":"y","perCell":[1,1],"group":[1,1]})");
    CHECK(readPlugin(two, p, err));
    CHECK_EQ(p.enemies.size(), size_t(1));
    CHECK_EQ(p.notes.size(), size_t(2));
    CHECK(noted(p, "a second entry"));
}

TEST(lively_refuses_files_it_cannot_use) {
    Plugin p;
    std::string err;
    CHECK(!readPlugin("{", p, err));
    CHECK(!readPlugin(R"({"format":2,"id":"a"})", p, err));
    CHECK(err.find("another version") != err.npos);
    CHECK(!readPlugin(R"({"format":1})", p, err));
    CHECK(!readPlugin(R"({"format":1,"id":"a:b"})", p, err));  // the id is part of the keys in a save
    CHECK(readPlugin(R"({"format":1,"id":"a","townspeople":[{}]})", p, err));
    CHECK(noted(p, "townspeople"));
}

TEST(lively_save_text_goes_round) {
    Rolled r;
    r.shares = 2;
    r.next = 7;
    r.groups = {{"wilds", 0, 3, {{"kwama forager", {-20000.5f, -70000, 120.25f}, 1.5f}, {"rat", {1, 2, 3}, 0}}}, {"night", 1, 6, {{"nix-hound", {4, 5, 6}, 2}}}};
    Rolled back;
    CHECK(fromText(toText(r), back));
    CHECK(toText(back) == toText(r));
    CHECK(back.shares == 2 && back.next == 7 && back.groups.size() == 2);
    CHECK(back.groups[0].beings.at(0).creature == "kwama forager" && back.groups[0].beings[0].at[0] == -20000.5f);
    CHECK(back.groups[1].share == 1 && back.groups[1].number == 6);
    // Cut off anywhere it is refused or shorter, never a crash.
    const std::string whole = toText(r);
    for (size_t n = 0; n < whole.size(); ++n) fromText(std::string_view(whole).substr(0, n), back);
    CHECK(!fromText("", back));
    CHECK(!fromText("2\t1\t1\n", back));
    CHECK(!fromText("1\t1\t1\nb\trat\t1\t2\t3\t4\n", back));  // a being of no group
    CHECK(!fromText("1\t1\t1\ng\twilds\t0\tx\n", back));
}

TEST(lively_drops_ids_the_game_does_not_have) {
    REQUIRE_DATA();
    const auto left = [](const std::string& fields, const std::string& why) {
        Plugin p;
        std::string err;
        CHECK(readPlugin(with(fields), p, err));
        CHECK_EQ(p.enemies.size(), size_t(1));
        dropUnknown(world(), p);
        return p.enemies.empty() && noted(p, why);
    };
    CHECK(!left(kPlain, ""));
    CHECK(!left(R"("creatures":["mudcrab",["Rat",3]],"perCell":[1,2],"group":[1,3])", ""));
    CHECK(left(R"("list":"no such list","perCell":[1,2],"group":[1,3])", "no such list"));
    CHECK(left(R"("list":"rat","perCell":[1,2],"group":[1,3])", "rat"));                       // a creature, not a list
    CHECK(left(R"("creatures":["fargoth"],"perCell":[1,2],"group":[1,3])", "fargoth"));        // a person
    CHECK(left(R"("creatures":["rat_diseased"],"perCell":[1,2],"group":[1,3])", "script"));    // has a script (CREA SCRI)
    CHECK(left(R"("creatures":["slaughterfish"],"perCell":[1,2],"group":[1,3])", "water"));    // swims only (CREA FLAG)
}

TEST(lively_picks_for_the_level) {
    REQUIRE_DATA();
    const Enemies e = wilds();
    items::Rng rng(5);
    bool late = false;
    for (int i = 0; i < 400; ++i) {
        const std::string one = pick(world(), e, 1, rng), ten = pick(world(), e, 12, rng);
        // LEVC ex_bittercoast_lev+0: at level 1 only foragers, rats and scribs; netch from level 4.
        CHECK(one == "kwama forager" || one == "rat" || one == "scrib");
        const esm::BaseObject* b = world().findBase(ten);
        CHECK(b && mayBeAdded(*b));
        late |= ten == "netch_bull";
    }
    CHECK(late);
    Enemies shares;
    shares.creatures = {{"rat", 3}, {"mudcrab", 1}};
    int rats = 0;
    for (int i = 0; i < 4000; ++i) rats += pick(world(), shares, 1, rng) == "rat";
    CHECK(rats > 2800 && rats < 3200);
}

TEST(lively_ground_keeps_its_distance) {
    REQUIRE_DATA();
    const Enemies e = wilds();
    const auto& db = world();
    int cells = 0, withRoom = 0;
    for (int y = -11; y <= -6; ++y)
        for (int x = -6; x <= 0; ++x) {
            const esm::MergedCell* c = db.findExterior(x, y);
            const Ground g(db, x, y, e, {});
            if (!c->header.name.empty() || c->header.region != "Bitter Coast Region") { CHECK(g.points().empty()); continue; }
            ++cells;
            withRoom += !g.points().empty();
            for (const nav::Point& p : g.points()) {
                CHECK(p[2] > 0);  // dry
                for (int cy = y - 1; cy <= y + 1; ++cy)
                    for (int cx = x - 1; cx <= x + 1; ++cx)
                        for (const esm::PlacedRef& r : db.findExterior(cx, cy)->refs) {
                            const esm::BaseObject* b = db.findBase(r.ref.baseId);
                            if (!b) continue;
                            const float far = metres(p[0], p[1], r.ref.pos[0], r.ref.pos[1]);
                            if (b->type == esm::BaseType::Door) CHECK(far >= e.clear.doors - 0.01f);
                            if (b->type == esm::BaseType::Npc || b->type == esm::BaseType::LeveledCreature) CHECK(far >= e.clear.people - 0.01f);
                        }
            }
        }
    CHECK(cells > 15);
    CHECK(withRoom > cells / 2);
    // Another region's cell, and the town, have no room at all.
    CHECK(Ground(db, 1, -7, e, {}).points().empty());
    CHECK(Ground(db, -2, -9, e, {}).points().empty());
    // A quest place takes its surroundings away.
    const Ground free(db, -4, -8, e, {});
    CHECK(!free.points().empty());
    const nav::Point at = free.points()[0];
    CHECK(free.at(at[0], at[1]).has_value());
    const Ground held(db, -4, -8, e, {{at[0], at[1], 0}});
    CHECK(!held.at(at[0], at[1]));
    for (const nav::Point& p : held.points()) CHECK(metres(p[0], p[1], at[0], at[1]) >= e.clear.quests - 0.01f);
}

TEST(lively_groups_stand_apart_and_together) {
    REQUIRE_DATA();
    Enemies e = wilds();
    e.perCell = {2, 2};
    e.group = {3, 3};
    const auto& db = world();
    const Ground g(db, -4, -8, e, {});
    int groups = 0;
    for (uint64_t seed = 1; seed <= 50; ++seed) {
        items::Rng rng(seed), again(seed);
        Rolled r, same;
        rollShare(db, e, g, 0, 3, rng, {}, r);
        rollShare(db, e, g, 0, 3, again, {}, same);
        CHECK(toText(r) == toText(same));
        CHECK_EQ(r.next, int(r.groups.size()));
        groups += int(r.groups.size());
        for (const Group& a : r.groups) {
            CHECK(!a.beings.empty() && a.beings.size() <= 3);
            for (const Being& b : a.beings) {
                CHECK(g.at(b.at[0], b.at[1]).has_value());
                CHECK(metres(b.at[0], b.at[1], a.beings[0].at[0], a.beings[0].at[1]) < 8);
                for (const Group& o : r.groups)
                    if (o.number != a.number) CHECK(metres(b.at[0], b.at[1], o.beings[0].at[0], o.beings[0].at[1]) > 20);
            }
        }
    }
    CHECK(groups > 60);
    // The game's own look has the last word.
    items::Rng rng(1);
    Rolled none;
    rollShare(db, e, g, 0, 3, rng, [](nav::Point&) { return false; }, none);
    CHECK(none.groups.empty());
}

TEST(lively_our_own_plugin_is_sound) {
    REQUIRE_DATA();
    // Beside the sources, wherever the test is started from.
    const std::filesystem::path content = std::filesystem::path(__FILE__).parent_path() / "../../../Ashlands/Content/Ashlands";
    const auto read = [&](const char* name) {
        std::ifstream f(content / name, std::ios::binary);
        CHECK(bool(f));
        return std::string(std::istreambuf_iterator<char>(f), {});
    };
    Plugin p;
    std::string err;
    CHECK(readPlugin(read("Plugins/ashlands-lively-world/plugin.json"), p, err));
    dropUnknown(world(), p);
    CHECK(p.notes.empty());
    CHECK(!p.enemies.empty());
    dialogue::DialogueDatabase talk;
    for (size_t i = 0; i < world().files().size(); ++i) CHECK(talk.addFile(*world().files()[i], uint16_t(i), err));
    quest::TargetFiles files;
    quest::TargetFiles::Report report;
    CHECK(files.add(read("Data/quest-targets.json"), "quest-targets.json", report));
    quest::Targets places;
    places.build(world(), talk);
    const std::vector<Circle> quests = questPlaces(files, places);
    CHECK(quests.size() > 50);
    // Near none of them, wherever it adds.
    for (const Enemies& e : p.enemies)
        for (int y = -11; y <= -6; ++y)
            for (int x = -6; x <= 0; ++x) {
                const Ground ground(world(), x, y, e, quests);  // named: a temporary would be gone before the loop runs
                for (const nav::Point& at : ground.points())
                    for (const Circle& q : quests) CHECK(metres(at[0], at[1], q.x, q.y) >= (q.radius > 0 ? q.radius / kMetre : e.clear.quests) - 0.01f);
            }
}
