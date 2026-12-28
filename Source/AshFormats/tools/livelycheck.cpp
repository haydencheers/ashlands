// livelycheck: checks a plugin.json (docs/plugin-lively-world.md) against the player's game, and says how many beings
// it would add and what they bring, beside what the game itself has in the same cells.
//   livelycheck <Data Files> <plugin.json> [quest-targets.json] [level]
#include "ash/dialogue/Dialogue.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/lively/Lively.h"
#include "ash/quest/TargetFile.h"
#include "ash/quest/Targets.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>

using namespace ash;

namespace {
bool readAll(const char* path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), {});
    return true;
}

// What beings are worth to a player who kills them all: health to be struck off, and what they carry.
struct Worth {
    double beings = 0, enemies = 0, health = 0, gold = 0, value = 0;
    void add(const esm::WorldDatabase& db, const std::string& id, int level, items::Rng& rng, double times) {
        const esm::BaseObject* b = db.findBase(id);
        if (!b || !b->actor || !b->actor->creature) return;
        beings += times;
        enemies += b->actor->ai.fight >= 80 ? times : 0;
        health += b->actor->creature->health * times;
        const items::Inventory inv = items::buildInventory(db, *b, level, rng);
        for (const items::ItemStack& s : inv.stacks()) {
            if (s.id == items::kGoldId) { gold += s.count * times; continue; }
            if (const esm::BaseObject* i = db.findItem(s.id); i && i->item) value += double(i->item->value) * s.count * times;
        }
    }
    void print(const char* what, double cells) const {
        std::printf("  %-10s %6.1f beings (%5.1f that attack), health %7.0f, gold %5.1f, goods worth %6.0f; per cell %.2f beings\n", what, beings, enemies, health,
                    gold, value, beings / cells);
    }
};
}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: livelycheck <Data Files> <plugin.json> [quest-targets.json] [level]\n"); return 2; }
    std::string err, text;
    if (!readAll(argv[2], text)) { std::fprintf(stderr, "cannot read %s\n", argv[2]); return 1; }
    lively::Plugin plugin;
    if (!lively::readPlugin(text, plugin, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    esm::WorldDatabase db;
    for (const char* m : {"Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"})
        if (!db.addFile(std::string(argv[1]) + "/" + m, err)) { std::fprintf(stderr, "%s: %s\n", m, err.c_str()); return 1; }
    lively::dropUnknown(db, plugin);
    for (const std::string& n : plugin.notes) std::printf("note: %s\n", n.c_str());

    std::vector<lively::Circle> quests;
    if (argc > 3) {
        if (!readAll(argv[3], text)) { std::fprintf(stderr, "cannot read %s\n", argv[3]); return 1; }
        dialogue::DialogueDatabase talk;
        for (size_t i = 0; i < db.files().size(); ++i) talk.addFile(*db.files()[i], uint16_t(i), err);
        quest::TargetFiles files;
        quest::TargetFiles::Report report;
        files.add(text, argv[3], report);
        quest::Targets places;
        places.build(db, talk);
        quests = lively::questPlaces(files, places);
        std::printf("%zu quest places outdoors\n", quests.size());
    }
    const int only = argc > 4 ? std::atoi(argv[4]) : 0;
    constexpr int kTimes = 200;  // rolls, for an average
    for (const lively::Enemies& e : plugin.enemies) {
        std::printf("%s\n", e.id.c_str());
        for (const int level : {1, 5, 10, 20}) {
            if (only && level != only) continue;
            items::Rng rng(uint64_t(level) * 7919);
            Worth had, some, many;
            int cells = 0, empty = 0;
            std::map<std::string, double> who;
            for (const auto& [grid, cell] : db.exteriors()) {
                const lively::Ground ground(db, grid.first, grid.second, e, quests);
                if (std::find(e.regions.begin(), e.regions.end(), esm::toLowerAscii(cell.header.region)) == e.regions.end() || !cell.header.name.empty() || cell.refs.empty()) continue;
                ++cells;
                empty += ground.points().empty();
                for (const esm::PlacedRef& p : cell.refs) {
                    const esm::BaseObject* b = db.findBase(p.ref.baseId);
                    if (!b || (b->type != esm::BaseType::Creature && b->type != esm::BaseType::LeveledCreature)) continue;
                    for (int i = 0; i < kTimes; ++i) had.add(db, b->type == esm::BaseType::Creature ? b->id : items::pickLeveled(db, *b, level, rng), level, rng, 1.0 / kTimes);
                }
                for (int i = 0; i < kTimes / 4; ++i) {
                    lively::Rolled r;
                    for (int share = 0; share < 2; ++share) lively::rollShare(db, e, ground, share, level, rng, {}, r);
                    for (const lively::Group& g : r.groups)
                        for (const lively::Being& b : g.beings) {
                            if (g.share == 0) some.add(db, b.creature, level, rng, 4.0 / kTimes), who[b.creature] += 4.0 / kTimes;
                            many.add(db, b.creature, level, rng, 4.0 / kTimes);
                        }
                }
            }
            std::printf(" level %d, all %d wild cells (%d without room), everything killed once:\n", level, cells, empty);
            had.print("the game", cells);
            some.print("+ some", cells);
            many.print("+ many", cells);
            std::printf("  some:");
            for (const auto& [id, n] : who) std::printf(" %s %.1f", id.c_str(), n);
            std::printf("\n");
        }
    }
    return 0;
}
