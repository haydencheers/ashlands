#include "test.h"

#include <cmath>

#include "ash/dialogue/Dialogue.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/quest/QuestItems.h"
#include "ash/audio/Reach.h"
#include "ash/bsa/BsaArchive.h"
#include "ash/nif/NifScene.h"
#include "ash/world/Bodies.h"
#include "ash/world/Moons.h"
#include "ash/world/SeaFloor.h"
#include "ash/world/LandEdges.h"

using namespace ash;

// spec/world.md §1: who comes back, whose body goes, whose stays.
TEST(world_fate_of_the_dead) {
    const std::set<std::string> named{"told of"};
    esm::BaseObject who;
    who.type = esm::BaseType::Creature;
    who.id = "Rat";
    who.actor.emplace();
    CHECK(world::fateOf(who, false, named) == world::Fate::Goes);
    CHECK(world::fateOf(who, true, named) == world::Fate::Returns);
    who.actor->flags = 0x2;
    CHECK(world::fateOf(who, false, named) == world::Fate::Returns);
    who.type = esm::BaseType::Npc;  // 0x2 makes a person essential, not one who comes back
    CHECK(world::fateOf(who, false, named) == world::Fate::Goes);
    who.recordFlags = world::kCorpsePersists;
    CHECK(world::fateOf(who, false, named) == world::Fate::Stays);
    who.recordFlags = 0;
    who.script = "aScript";
    CHECK(world::fateOf(who, false, named) == world::Fate::Stays);
    who.script.clear();
    who.id = "Told Of";
    CHECK(world::fateOf(who, false, named) == world::Fate::Stays);
}

TEST(world_bodies_from_the_game_data) {
    const std::string dir = ashtest::dataDir();
    if (dir.empty()) { ashtest::g_skipped = true; return; }
    esm::WorldDatabase db;
    dialogue::DialogueDatabase dlg;
    std::string err;
    CHECK(db.addFile(dir + "/Morrowind.esm", err));
    CHECK(dlg.addFile(*db.files()[0], 0, err));
    const auto named = world::namedActors(db, &dlg);
    CHECK(named.count("fargoth") == 1);
    CHECK(named.count("cliff racer") == 0);
    // Laid out dead by the data: the mark says so.
    const esm::BaseObject* laid = db.findBase("dead rat");
    CHECK(laid && world::fateOf(*laid, false, named) == world::Fate::Stays);

    // What the records can give is not foreign, whatever the roll; one thing more is.
    const auto wanted = quest::questItems(db, dlg);
    for (const char* id : {"hlaalu guard", "fargoth", "cliff racer", "skeleton"}) {
        const esm::BaseObject* b = db.findBase(id);
        CHECK(b != nullptr);
        if (!b) continue;
        for (uint64_t seed = 0; seed < 50; ++seed) {
            items::Rng rng(seed);
            items::Inventory held = items::buildInventory(db, *b, 1 + int32_t(seed), rng);
            CHECK(!world::holdsForeign(db, *b, held));
            // Worn in the fight, and so under a name of its own: still theirs.
            if (!held.empty()) {
                const std::string first = held.stacks()[0].id;
                CHECK(held.split(first, items::singleId(first, 7)));
                CHECK(!world::holdsForeign(db, *b, held));
            }
            held.add("misc_soulgem_grand", 1);
            CHECK(world::holdsForeign(db, *b, held));
        }
    }
    items::Inventory held;
    held.add("iron dagger", 1);
    CHECK(!world::holdsWanted(db, held, wanted));
    held.add("bk_a1_1_caiuspackage", 1);
    CHECK(world::holdsWanted(db, held, wanted));
}

// spec/world.md §2: the bytes of SOUN DATA and the settings fAudio... of the data.
TEST(world_sounds_carry_as_far_as_recorded) {
    const std::string dir = ashtest::dataDir();
    if (dir.empty()) { ashtest::g_skipped = true; return; }
    esm::WorldDatabase db;
    std::string err;
    CHECK(db.addFile(dir + "/Morrowind.esm", err));
    const audio::Reach usual = audio::reach(db, 0, 0), voice = audio::reach(db, 0, 0, true), far = audio::reach(db, 30, 100);
    CHECK(usual.full == 100 && usual.silent == 2000);
    CHECK(voice.full == 200 && voice.silent == 3000);
    CHECK(far.full == 600 && far.silent == 5000);
    CHECK(audio::reach(db, 60, 1).silent > audio::reach(db, 60, 1).full);
    // One fire as it is; twenty-five no louder than 1.3 of them, and three heard at most.
    float many = 0;
    for (int i = 0; i < 25; ++i) many += audio::shareOfMany(i) * audio::shareOfMany(i);
    CHECK(audio::shareOfMany(0) == 1.f && many > 1 && many < 1.3f * 1.3f);
    CHECK(audio::shareOfMany(2) > 0 && audio::shareOfMany(3) == 0);
    CHECK(audio::reachOfFile(db, "Vo\\a\\m\\Hlo_AM001.mp3").silent == 3000);
    CHECK(audio::reachOfFile(db, "fx/ENVRN/lava_flow2.wav").silent == 2500);  // Bubbles: 10, 50
    CHECK(audio::reachOfFile(db, "no such file.wav").silent == 2000);
}

TEST(world_water_near_by) {
    const auto all = [](float, float) { return true; };
    const auto east = [](float x, float) { return x > 1; };
    CHECK(audio::nearWater(0, 0, 0, 1024, all) == 1);
    CHECK(audio::nearWater(0, 0, 512, 1024, all) == 0.5f);
    CHECK(audio::nearWater(0, 0, 1024, 1024, all) == 0);
    CHECK(audio::nearWater(0, 0, -300, 1024, all) == 1);  // under it
    CHECK(audio::nearWater(0, 0, 0, 1024, east) == 0.375f);
}

// spec/world.md §3: a torch burns at its head, a candelabrum in the middle of its flames, and a street lamp has no mark for it.
TEST(world_light_comes_from_the_flame) {
    const std::string dir = ashtest::dataDir();
    if (dir.empty()) { ashtest::g_skipped = true; return; }
    bsa::ArchiveSet set;
    std::string err;
    CHECK(set.add(dir + "/Morrowind.bsa", err));
    nif::ExtractOptions placed;
    placed.ignoreRootNodeTransform = true;
    const auto at = [&](const char* path, nif::Vec3& out) {
        std::vector<uint8_t> bytes;
        nif::NifFile n;
        nif::NifError e;
        CHECK(set.read(path, bytes, err) && n.parse(bytes.data(), bytes.size(), e));
        return nif::lightPoint(n, placed, out);
    };
    nif::Vec3 p{};
    CHECK(at("meshes\\l\\light_torch_01.nif", p) && std::abs(p[2] - 67.38f) < 0.1f);
    CHECK(at("meshes\\l\\light_de_candle_01.nif", p) && p[2] != 0);
    CHECK(!at("meshes\\l\\light_de_streetlight_01.nif", p));
}

// spec/world.md §4, with Morrowind.ini's numbers: an hour later each day for the great moon, some three days to a phase.
TEST(world_moons) {
    using namespace ash::world;
    std::array<int, 8> days{};
    int shown = 0;
    for (int day = 0; day < 201; ++day) {
        const MoonNow n = moonAt(masser(), day, 23.9f);
        if (day >= 1) ++days[size_t(n.phase)];
        for (float h = 0; h < 24; h += 0.25f)
            for (const MoonData* m : {&masser(), &secunda()}) {
                const MoonNow x = moonAt(*m, day, h);
                CHECK(std::abs(x.to[0] * x.to[0] + x.to[1] * x.to[1] + x.to[2] * x.to[2] - 1) < 1e-4f);
                CHECK(x.shown >= 0 && x.shown <= 1 && (x.shown == 0 || x.to[2] > 0.25f));
                if (h >= 10 && h <= 14) CHECK(x.shown == 0);  // not at noon
                shown += x.shown > 0.5f && (h > 20 || h < 4);
            }
    }
    for (int p = 0; p < 8; ++p) CHECK(days[size_t(p)] >= 24 && days[size_t(p)] <= 32);  // eight rounds of 24 risings; one phase has a fourth night, as he rises only 24 times in 25 days
    CHECK(shown > 2000);
    CHECK(moonAt(masser(), 0, 23).shown == 1);  // the first night has both
    CHECK(moonAt(secunda(), 0, 21).shown == 1);
    CHECK(std::string(phaseName(4)) == "full");
    CHECK(starsAt(12) == 0 && starsAt(18.5f) == 0 && starsAt(21) == 1 && starsAt(0) == 1 && starsAt(4) == 1 && starsAt(6) == 0);
}

// Where the data has no land the floor goes on from the land's edge without a step, and lies 2048 units deep farther out.
TEST(world_sea_floor_beyond_the_land) {
    const std::string dir = ashtest::dataDir();
    if (dir.empty()) { ashtest::g_skipped = true; return; }
    esm::WorldDatabase db;
    std::string err;
    CHECK(db.addFile(dir + "/Morrowind.esm", err));
    constexpr int V = esm::kLandVerts;
    int edges = 0, met = 0;
    for (const auto& [at, l] : db.lands()) {
        const auto [x, y] = at;
        const auto land = [&](int cx) { const auto* o = db.findLand(cx, y); return o && o->land.hasHeights; };
        if (!l.land.hasHeights || land(x + 1)) continue;
        ++edges;
        const auto here = esm::accumulateHeights(l.land), there = esm::accumulateHeights(world::seaFloor(db, x + 1, y));
        int off = 0;
        for (int i = 0; i < V; ++i) off += std::abs(here[size_t(i * V + V - 1)] - there[size_t(i * V)]) > 1.5f;
        met += off == 0;
        CHECK(off <= 4);  // a cliff steeper than a byte can say may take a few vertices to catch up with
        // and the next square goes on from this one
        if (land(x + 2)) continue;
        const auto next = esm::accumulateHeights(world::seaFloor(db, x + 2, y));
        for (int i = 0; i < V; ++i) CHECK(std::abs(there[size_t(i * V + V - 1)] - next[size_t(i * V)]) <= 1.5f);
    }
    CHECK(edges > 15 && met > edges * 3 / 4);
    const auto far = esm::accumulateHeights(world::seaFloor(db, 300, 300));
    for (float h : far) CHECK(std::abs(h * esm::kLandHeightScale - world::kSeaFloor) < 60);
}

TEST(world_cut_land_goes_on) {
    // The original's land ends in the sea.
    const std::string dir = ashtest::dataDir();
    if (!dir.empty()) {
        esm::WorldDatabase db;
        std::string err;
        CHECK(db.addFile(dir + "/Morrowind.esm", err));
        const world::LandEdges edges(db);
        std::printf("    Morrowind.esm: %d cuts, %d cells beyond\n", int(edges.cuts().size()), int(edges.beyond().size()));
        for (const auto& c : edges.cuts()) std::printf("      at %.1f %.1f towards %d\n", c.x0 / esm::kCellSize, c.y0 / esm::kCellSize, c.out);
        CHECK(edges.none());
        CHECK(edges.distance(0, 0, 5000) == 5000);
    }
}
