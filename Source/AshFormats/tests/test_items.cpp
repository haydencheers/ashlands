// Tests for item stat decoding (spec/esm.md §4.16-4.17), leveled lists (§4.6) and ash::items.
// Synthetic tests always run; data-driven tests use the original masters and skip when absent.
#include <cmath>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <set>

#include "ash/esm/EsmFile.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/esm/WorldRecords.h"
#include "ash/items/Items.h"
#include "test.h"

using namespace ash::esm;
using namespace ash::items;

namespace {

// ---- Synthetic plugin ---------------------------------------------------------------------------

struct Plugin {
    std::vector<uint8_t> out;
    size_t start = 0;
    uint32_t records = 0;

    void raw(const void* p, size_t n) { out.insert(out.end(), (const uint8_t*)p, (const uint8_t*)p + n); }
    template <typename T> void put(T v) { raw(&v, sizeof v); }
    void begin(const char* tag) {
        start = out.size();
        raw(tag, 4);
        put<uint32_t>(0);
        put<uint32_t>(0);
        put<uint32_t>(0);
        ++records;
    }
    void end() {
        uint32_t size = uint32_t(out.size() - start - 16);
        std::memcpy(&out[start + 4], &size, 4);
    }
    void sub(const char* tag, const std::vector<uint8_t>& b) {
        raw(tag, 4);
        put<uint32_t>(uint32_t(b.size()));
        raw(b.data(), b.size());
    }
    void str(const char* tag, const std::string& s) { sub(tag, std::vector<uint8_t>(s.c_str(), s.c_str() + s.size() + 1)); }
    template <typename... T> static std::vector<uint8_t> pack(T... v) {
        std::vector<uint8_t> b;
        (([&] { const uint8_t* p = (const uint8_t*)&v; b.insert(b.end(), p, p + sizeof v); })(), ...);
        return b;
    }
    void misc(const std::string& id, float weight, int32_t value) {
        begin("MISC");
        str("NAME", id);
        sub("MCDT", pack(weight, value, uint32_t(0)));
        end();
    }
    void levi(const std::string& id, uint32_t flags, uint8_t none, const std::vector<std::pair<std::string, uint16_t>>& e) {
        begin("LEVI");
        str("NAME", id);
        sub("DATA", pack(flags));
        sub("NNAM", {none});
        sub("INDX", pack(uint32_t(e.size())));
        for (auto& [item, lvl] : e) {
            str("INAM", item);
            sub("INTV", pack(lvl));
        }
        end();
    }
    void npco(int32_t count, const std::string& id) {
        std::vector<uint8_t> b = pack(count);
        b.resize(36, 0);
        std::memcpy(b.data() + 4, id.data(), std::min<size_t>(id.size(), 32));
        sub("NPCO", b);
    }
    std::vector<uint8_t> finish() {
        std::vector<uint8_t> file;
        Plugin h;
        h.begin("TES3");
        std::vector<uint8_t> hedr(300, 0);
        float ver = 1.3f;
        std::memcpy(&hedr[0], &ver, 4);
        std::memcpy(&hedr[296], &records, 4);
        h.sub("HEDR", hedr);
        h.end();
        file = std::move(h.out);
        file.insert(file.end(), out.begin(), out.end());
        return file;
    }
};

std::vector<uint8_t> syntheticItems() {
    Plugin p;
    p.misc("gem", 1.0f, 10);
    p.misc("gem2", 2.0f, 20);
    p.misc("Gold_001", 0, 1);
    p.misc("Gold_005", 0, 5);
    p.begin("WEAP");
    p.str("NAME", "Sword");
    // weight, value, type, health, speed, reach, enchant, chop, slash, thrust, flags
    p.sub("WPDT", Plugin::pack(12.5f, int32_t(100), int16_t(1), uint16_t(900), 1.25f, 1.5f, uint16_t(70),
                               uint8_t(2), uint8_t(10), uint8_t(3), uint8_t(11), uint8_t(4), uint8_t(12), uint32_t(3)));
    p.str("ENAM", "sword_en");
    p.end();
    p.levi("lev_a", 0, 0, {{"gem", 1}, {"Sword", 5}});
    p.levi("lev_all", kLeviAllLevels, 0, {{"gem", 1}, {"gem2", 3}});
    p.levi("lev_each", kLeviEachItem, 0, {{"lev_all", 1}});
    p.levi("lev_none", 0, 100, {{"gem", 1}});
    p.levi("lev_cycle", 0, 0, {{"lev_cycle", 1}});
    p.levi("lev_gold", 0, 0, {{"Gold_005", 1}});
    p.begin("CONT");
    p.str("NAME", "box");
    p.sub("CNDT", Plugin::pack(50.0f));
    p.sub("FLAG", Plugin::pack(uint32_t(0xb)));
    p.npco(2, "lev_a");
    p.npco(-3, "gem");
    p.npco(4, "lev_gold");
    p.end();
    return p.finish();
}

// WorldDatabase loads from a path, so the synthetic plugin goes through a temporary file.
struct SyntheticDb {
    WorldDatabase db;
    bool ok = false;
    SyntheticDb() {
        auto path = std::filesystem::temp_directory_path() / "ash_items_test.esp";
        std::vector<uint8_t> bytes = syntheticItems();
        if (FILE* f = std::fopen(path.string().c_str(), "wb")) {
            std::fwrite(bytes.data(), 1, bytes.size(), f);
            std::fclose(f);
        }
        std::string err;
        ok = db.addFile(path.string(), err);
        if (!ok) std::printf("    %s\n", err.c_str());
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
};
const SyntheticDb& synthetic() {
    static SyntheticDb s;
    return s;
}

// The three masters merged, loaded once.
const WorldDatabase* masters() {
    static std::unique_ptr<WorldDatabase> db = [] {
        auto d = std::make_unique<WorldDatabase>();
        std::string err;
        for (const char* n : {"Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"})
            if (!d->addFile(ashtest::dataDir() + "/" + n, err)) return std::unique_ptr<WorldDatabase>();
        return d;
    }();
    return db.get();
}

bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

}  // namespace

// ---- Synthetic ----------------------------------------------------------------------------------

TEST(items_synthetic_weapon_and_container_decode) {
    const auto& s = synthetic();
    CHECK(s.ok);
    const BaseObject* w = s.db.findItem("sword");
    CHECK(w && w->weapon && w->item);
    if (!w || !w->weapon || !w->item) return;
    CHECK(near(w->item->weight, 12.5f));
    CHECK_EQ(w->item->value, 100);
    CHECK_EQ(w->item->health, 900);
    CHECK_EQ(w->item->enchantPoints, 70);
    CHECK(w->item->enchantment == "sword_en");
    CHECK_EQ(int(w->weapon->type), 1);
    CHECK(near(w->weapon->speed, 1.25f) && near(w->weapon->reach, 1.5f));
    CHECK(w->weapon->chop[0] == 2 && w->weapon->chop[1] == 10 && w->weapon->slash[1] == 11 && w->weapon->thrust[1] == 12);
    CHECK_EQ(w->weapon->flags, 3u);
    const BaseObject* box = s.db.findBase("BOX");
    CHECK(box && box->container && !box->item);
    if (!box || !box->container) return;
    CHECK(near(box->container->capacity, 50.f));
    CHECK_EQ(box->container->flags, 0xbu);
    CHECK_EQ(box->container->contents.size(), size_t(3));
    CHECK(box->container->contents[1] == std::make_pair(int32_t(-3), std::string("gem")));
}

TEST(items_inventory_stacks_and_gold) {
    CHECK_EQ(goldDenomination("GOLD_025"), 25);
    CHECK_EQ(goldDenomination("gold_002"), 0);
    Inventory inv;
    CHECK_EQ(inv.add("Gem", 2), 2);
    CHECK_EQ(inv.add("gem", 3), 3);
    CHECK_EQ(inv.stacks().size(), size_t(1));
    StackState worn;
    worn.condition = 10;
    inv.add("gem", 1, worn);
    CHECK_EQ(inv.stacks().size(), size_t(2));
    CHECK_EQ(inv.count("GEM"), 6);
    // Stateless units go first.
    CHECK_EQ(inv.remove("gem", 5), 5);
    CHECK_EQ(inv.stacks().size(), size_t(1));
    CHECK(inv.stacks()[0].state.condition == 10);
    CHECK_EQ(inv.remove("gem", 9), 1);
    CHECK(inv.empty());
    CHECK_EQ(inv.add("Gold_100", 2), 200);
    inv.add("gold_005", 1);
    CHECK_EQ(inv.gold(), 205);
    CHECK_EQ(inv.count("Gold_005"), 41);
    CHECK_EQ(inv.stacks().size(), size_t(1));
    CHECK_EQ(inv.remove("gold_001", 5), 5);
    CHECK_EQ(inv.gold(), 200);
    CHECK_EQ(inv.add("x", 0), 0);
    CHECK_EQ(inv.add("", 3), 0);

    const auto& s = synthetic();
    Inventory b;
    b.add("gem", 2);
    b.add("sword", 1);
    b.add("gold_005", 3);
    b.add("unknown_thing", 7);
    CHECK(near(b.totalWeight(s.db), 2 * 1.0f + 12.5f));
    CHECK_EQ(b.totalValue(s.db), int64_t(2 * 10 + 100 + 15));
}

TEST(items_rng_is_deterministic) {
    Rng a(42), b(42), c(43);
    bool differs = false;
    for (int i = 0; i < 100; ++i) {
        uint32_t x = a.next();
        CHECK_EQ(x, b.next());
        differs = differs || x != c.next();
    }
    CHECK(differs);
    Rng r(7);
    for (int i = 0; i < 1000; ++i) {
        int32_t v = r.below(6);
        CHECK(v >= 0 && v < 6);
    }
    CHECK_EQ(r.below(0), 0);
}

TEST(items_leveled_selection_rules) {
    const auto& s = synthetic();
    CHECK(s.ok);
    Rng rng(1);
    // Without "all levels": only entries at the highest level <= the player's.
    for (int i = 0; i < 50; ++i) {
        CHECK(pickLeveled(s.db, "lev_a", 4, rng) == "gem");
        CHECK(pickLeveled(s.db, "lev_a", 5, rng) == "Sword");
        CHECK(pickLeveled(s.db, "lev_a", 0, rng).empty());
    }
    // With "all levels": any entry <= the player's level.
    std::set<std::string> seen;
    for (int i = 0; i < 200; ++i) seen.insert(pickLeveled(s.db, "lev_all", 5, rng));
    CHECK(seen == (std::set<std::string>{"gem", "gem2"}));
    for (int i = 0; i < 50; ++i) CHECK(pickLeveled(s.db, "lev_all", 2, rng) == "gem");
    for (int i = 0; i < 50; ++i) CHECK(pickLeveled(s.db, "lev_none", 10, rng).empty());
    CHECK(pickLeveled(s.db, "lev_cycle", 10, rng).empty());
    CHECK(pickLeveled(s.db, "no_such_list", 10, rng).empty());

    std::vector<std::pair<std::string, int32_t>> out;
    resolveEntry(s.db, "lev_each", 5, 10, rng, out);  // each item: five separate rolls through a nested list
    CHECK_EQ(out.size(), size_t(5));
    for (auto& [id, n] : out) CHECK(n == 1 && (id == "gem" || id == "gem2"));
    out.clear();
    resolveEntry(s.db, "lev_a", 3, 10, rng, out);  // one roll for the whole count
    CHECK(out.size() == 1 && out[0].first == "Sword" && out[0].second == 3);
    out.clear();
    resolveEntry(s.db, "gem", 4, 1, rng, out);
    CHECK(out.size() == 1 && out[0].second == 4);

    const BaseObject* box = s.db.findBase("box");
    CHECK(box != nullptr);
    if (!box) return;
    Inventory inv = buildInventory(s.db, *box, 5, rng);
    CHECK_EQ(inv.count("sword"), 2);
    CHECK_EQ(inv.count("gem"), 3);
    CHECK_EQ(inv.gold(), 20);  // 4 x Gold_005 through a leveled list
    for (const ItemStack& st : inv.stacks()) CHECK(st.restocks == (st.id == "gem"));

    // Same seed, same result.
    auto roll = [&](uint64_t seed) {
        Rng r(seed);
        std::string all;
        for (int i = 0; i < 20; ++i) all += pickLeveled(s.db, "lev_all", 5, r) + ",";
        return all;
    };
    CHECK(roll(99) == roll(99));
}

// ---- Masters ----------------------------------------------------------------------------------

// spec §4.16: every item record in the masters carries its stat subrecord, and the counts per type
// after the load-order merge are stable.
TEST(items_masters_every_item_decodes) {
    REQUIRE_DATA();
    const WorldDatabase* db = masters();
    CHECK(db != nullptr);
    if (!db) return;
    std::map<BaseType, int> items, typed;
    int missingEnch = 0;
    for (const auto& [id, b] : db->baseObjects()) {
        if (!isItemType(b.type)) continue;
        CHECK(b.item.has_value());
        ++items[b.type];
        bool ok = b.item && b.item->weight >= 0 && b.item->value >= 0;
        switch (b.type) {
            case BaseType::Weapon:
                // VFX_* are spell-bolt visuals stored as all-zero arrows (O): no condition.
                ok = ok && b.weapon && b.weapon->type >= 0 && b.weapon->type <= 13 &&
                     (b.item->health > 0 || (toLowerAscii(b.id).rfind("vfx_", 0) == 0 && b.item->value == 0));
                break;
            case BaseType::Armor: ok = ok && b.wearable && b.item->health > 0 && b.wearable->armorRating >= 0; break;
            case BaseType::Clothing: ok = ok && b.wearable && b.wearable->type >= 0 && b.wearable->type <= 9; break;
            case BaseType::Book: ok = ok && b.book && b.book->skill >= -1 && b.book->skill < 27; break;
            case BaseType::Potion: ok = ok && b.potion && !b.potion->effects.empty(); break;
            case BaseType::Ingredient: ok = ok && b.ingredient && b.ingredient->effects[0] >= -1; break;
            case BaseType::Apparatus: ok = ok && b.apparatusType && *b.apparatusType >= 0 && *b.apparatusType <= 3 && b.item->quality > 0; break;
            case BaseType::Lockpick: case BaseType::Probe: case BaseType::RepairItem: ok = ok && b.item->uses > 0 && b.item->quality > 0; break;
            case BaseType::Misc: ok = ok && b.misc; break;
            case BaseType::Light: ok = ok && b.light; break;
            default: break;
        }
        if (ok) ++typed[b.type];
        else std::printf("    bad item %s\n", b.id.c_str());
        // An enchanted item names an ENCH that exists.
        if (b.item && !b.item->enchantment.empty() && !db->findEnchantment(b.item->enchantment))
            ++missingEnch;
    }
    CHECK(items == typed);
    CHECK_EQ(missingEnch, 0);
    for (auto& [t, n] : items) std::printf("    %s %d\n", baseTypeName(t), n);
    // Merged counts (record counts per file in spec §4.16, overrides removed).
    CHECK_EQ(items[BaseType::Weapon], 616);
    CHECK_EQ(items[BaseType::Armor], 408);
    CHECK_EQ(items[BaseType::Clothing], 581);
    CHECK_EQ(items[BaseType::Book], 635);
    CHECK_EQ(items[BaseType::Potion], 264);
    CHECK_EQ(items[BaseType::Ingredient], 126);
    CHECK_EQ(items[BaseType::Apparatus], 22);
    CHECK_EQ(items[BaseType::Lockpick], 6);
    CHECK_EQ(items[BaseType::Probe], 6);
    CHECK_EQ(items[BaseType::RepairItem], 6);
    CHECK_EQ(items[BaseType::Misc], 585);
    CHECK_EQ(items[BaseType::Light], 676);
    CHECK_EQ(db->enchantments().size(), size_t(795));
    CHECK_EQ(db->spells().size(), size_t(1065));
    // Effects are well formed except two anomalies in the data (O): an enchantment with no effects and one
    // with magnitude min > max.
    std::set<std::string> odd;
    auto checkEffects = [&](const std::string& id, const std::vector<MagicEffect>& effects) {
        for (const MagicEffect& m : effects)
            if (m.effect < 0 || m.effect > 142 || m.range < 0 || m.range > 2 || m.magnitudeMin > m.magnitudeMax) odd.insert(id);
    };
    for (const auto& [id, e] : db->enchantments()) {
        if (e.effects.empty() || e.type < 0 || e.type > 3) odd.insert(id);
        checkEffects(id, e.effects);
    }
    for (const auto& [id, sp] : db->spells()) {
        if (sp.type < 0 || sp.type > 5 || sp.effects.empty()) odd.insert(id);
        checkEffects(id, sp.effects);
    }
    for (const auto& [id, b] : db->baseObjects())
        if (b.potion) checkEffects(id, b.potion->effects);
    for (const std::string& id : odd) std::printf("    odd magic: %s\n", id.c_str());
    CHECK(odd == (std::set<std::string>{"orc strength enchantment", "shadowstrike_en"}));
}

// spec §4.16: stats of known items, values as dumped by `esmdump items`.
TEST(items_masters_known_stats) {
    REQUIRE_DATA();
    const WorldDatabase* db = masters();
    if (!db) return;
    const BaseObject* b = db->findItem("iron longsword");
    CHECK(b && b->weapon);
    if (b && b->weapon) {
        CHECK(near(b->item->weight, 20) && b->item->value == 40 && b->item->health == 800 && b->item->enchantPoints == 60);
        CHECK(b->weapon->type == int16_t(WeaponType::LongBlade) && near(b->weapon->speed, 1.35f) && near(b->weapon->reach, 1));
        CHECK(b->weapon->chop[0] == 2 && b->weapon->chop[1] == 13 && b->weapon->slash[0] == 1 && b->weapon->slash[1] == 18);
        CHECK(b->weapon->thrust[0] == 4 && b->weapon->thrust[1] == 16 && b->weapon->flags == 0);
    }
    // Bloodmoon re-flags the silver weapons as silver (0x2) on top of 0x1.
    b = db->findItem("silver longsword");
    CHECK(b && b->weapon && b->weapon->flags == (kWeaponSilver | kWeaponIgnoreResist));
    b = db->findItem("daedric longsword");
    CHECK(b && b->weapon && b->weapon->flags == kWeaponIgnoreResist);
    b = db->findItem("glass_cuirass");
    CHECK(b && b->wearable && b->wearable->armor);
    if (b && b->wearable) {
        CHECK(near(b->item->weight, 18) && b->item->value == 28000 && b->item->health == 1500);
        CHECK(b->item->enchantPoints == 120 && b->wearable->armorRating == 50 && b->wearable->type == 1);
    }
    b = db->findItem("exquisite_shirt_01");
    CHECK(b && b->wearable && !b->wearable->armor && b->wearable->type == 2 && b->item->value == 120 && b->item->enchantPoints == 600);
    b = db->findItem("sc_hellfire");
    CHECK(b && b->book && b->book->scroll && b->book->skill == -1 && b->item->enchantment == "sc_hellfire_en");
    const EnchantmentData* e = db->findEnchantment("SC_HELLFIRE_EN");
    CHECK(e && e->type == 0 && e->cost == 47 && e->effects.size() == 3);
    if (e && e->effects.size() == 3) CHECK(e->effects[0].effect == 28 && e->effects[0].area == 10 && e->effects[0].magnitudeMax == 12);
    b = db->findItem("BookSkill_Enchant1");
    CHECK(b && b->book && !b->book->scroll && b->book->skill == 9 && b->book->text.size() > 1000);
    b = db->findItem("p_restore_health_c");
    CHECK(b && b->potion && b->potion->effects.size() == 1 && !b->icon.empty());
    if (b && b->potion && b->potion->effects.size() == 1) {
        const MagicEffect& m = b->potion->effects[0];
        CHECK(m.effect == 75 && m.range == 0 && m.duration == 5 && m.magnitudeMin == 2 && b->item->value == 15);
    }
    b = db->findItem("ingred_moon_sugar_01");
    CHECK(b && b->ingredient);
    if (b && b->ingredient) {
        const IngredientData& g = *b->ingredient;
        CHECK(g.effects[0] == 79 && g.effects[1] == 57 && g.effects[2] == 17 && g.effects[3] == 17);
        CHECK(g.attributes[0] == 4 && g.attributes[2] == 5 && g.attributes[3] == 7 && b->item->value == 50);
    }
    b = db->findItem("apparatus_a_mortar_01");
    CHECK(b && b->apparatusType == int32_t(ApparatusType::MortarPestle) && near(b->item->quality, 0.5f) && b->item->value == 100);
    b = db->findItem("pick_apprentice_01");
    CHECK(b && b->item->uses == 25 && near(b->item->quality, 1.0f));
    b = db->findItem("hammer_repair");
    CHECK(b && b->item->uses == 20 && near(b->item->quality, 0.8f));
    b = db->findItem("light_com_torch_01");
    CHECK(b && b->light && near(b->item->weight, 2) && b->item->value == 5 && b->light->time == 150 && (b->light->flags & 0x2));
    b = db->findItem("key_standard_01_pel_guard_tower");
    CHECK(b && b->misc && (b->misc->flags & kMiscKey));
    const SpellData* sp = db->findSpell("eye of fear");
    CHECK(sp && sp->type == 5 && sp->effects.size() == 1);
    // Gold piles: the denomination equals the MCDT value (V).
    for (const char* g : {"Gold_001", "Gold_005", "Gold_010", "Gold_025", "Gold_100"}) {
        b = db->findItem(g);
        CHECK(b && b->misc && b->item->value == goldDenomination(g) && b->item->weight == 0);
    }
    // Containers: harvestable flora are organic and respawn.
    b = db->findBase("flora_comberry_01");
    CHECK(b && b->container && (b->container->flags & kContainerOrganic) && (b->container->flags & kContainerRespawns));
    b = db->findBase("chest_small_02_gold_25");
    CHECK(b && b->container && near(b->container->capacity, 25) && b->container->contents.size() == 1);
}

// spec §4.6: leveled lists in the masters resolve deterministically and follow the level rules.
TEST(items_masters_leveled_resolution) {
    REQUIRE_DATA();
    const WorldDatabase* db = masters();
    if (!db) return;
    // Everything reachable from a list, through nested lists.
    std::function<void(const std::string&, std::set<std::string>&)> reach = [&](const std::string& id, std::set<std::string>& out) {
        const BaseObject* b = db->findBase(id);
        if (!b) return;
        if (!b->leveled) { out.insert(toLowerAscii(b->id)); return; }
        for (const auto& e : b->leveled->entries)
            if (!out.count("list:" + toLowerAscii(e.id))) { out.insert("list:" + toLowerAscii(e.id)); reach(e.id, out); }
    };
    std::set<std::string> high;
    reach("random_smuggler_11+", high);
    Rng rng(2024);
    int got = 0;
    for (int i = 0; i < 300; ++i) {
        // l_n_smuggled_goods (no "all levels") at level 20 only takes the level-11 entry.
        std::string pick = pickLeveled(*db, "l_n_smuggled_goods", 20, rng);
        if (pick.empty()) continue;
        ++got;
        CHECK(high.count(toLowerAscii(pick)) == 1);
        const BaseObject* b = db->findBase(pick);
        CHECK(b && !b->leveled);
    }
    CHECK(got > 150);  // chance none 20% plus nested chance none
    // random_silver_weapon at level 9 (no "all levels"): only the level-9 entries.
    for (int i = 0; i < 100; ++i) {
        std::string p = toLowerAscii(pickLeveled(*db, "random_silver_weapon", 9, rng));
        CHECK(p == "silver war axe" || p == "silver shortsword");
    }
    CHECK(pickLeveled(*db, "random_silver_weapon", 1, rng).empty());
    // Determinism: a seeded container fill is reproducible.
    const BaseObject* closet = db->findBase("de_r_closet_01_tuveso1");
    CHECK(closet && closet->container);
    if (!closet) return;
    auto fill = [&](uint64_t seed) {
        Rng r(seed);
        Inventory inv = buildInventory(*db, *closet, 10, r);
        std::string s;
        for (const ItemStack& st : inv.stacks()) s += st.id + "x" + std::to_string(st.count) + (st.restocks ? "r," : ",");
        return s;
    };
    CHECK(fill(5) == fill(5));
    Rng r(5);
    Inventory inv = buildInventory(*db, *closet, 10, r);
    CHECK_EQ(inv.count("iron arrow"), 100);
    CHECK_EQ(inv.count("flame arrow"), 100);
    for (const ItemStack& st : inv.stacks()) {
        CHECK(db->findItem(st.id) != nullptr);
        if (st.id == "flame arrow") CHECK(!st.restocks);
        if (st.id == "iron arrow") CHECK(st.restocks);
    }
    // Every leveled item list in the masters resolves to real items (or nothing) at every level.
    size_t bad = 0;
    for (const auto& [id, b] : db->baseObjects()) {
        if (b.type != BaseType::LeveledItem) continue;
        for (int lvl : {1, 5, 10, 20, 50}) {
            std::string p = pickLeveled(*db, b, lvl, rng);
            if (!p.empty() && !db->findItem(p)) { ++bad; std::printf("    %s@%d -> %s\n", id.c_str(), lvl, p.c_str()); }
        }
    }
    CHECK_EQ(bad, size_t(0));
}

TEST(items_inventory_souls) {
    ash::items::Inventory inv;
    ash::items::StackState full;
    full.soul = "Golden Saint";
    inv.add("misc_soulgem_grand", 1);
    CHECK(!inv.hasSoul("golden saint"));
    inv.add("misc_soulgem_grand", 2, full);
    CHECK(inv.hasSoul("golden saint"));
    CHECK(inv.removeSoul("GOLDEN SAINT"));
    CHECK(inv.removeSoul("golden saint"));
    CHECK(!inv.removeSoul("golden saint"));
    CHECK_EQ(inv.count("misc_soulgem_grand"), 1);
}

TEST(items_inventory_remove_exact) {
    ash::items::Inventory inv;
    ash::items::StackState worn;
    worn.condition = 5;
    inv.add("helm", 3);
    inv.add("helm", 2, worn);
    CHECK_EQ(inv.removeExact("Helm", 5, worn), 2);
    CHECK_EQ(inv.count("helm"), 3);
    CHECK_EQ(inv.removeExact("helm", 1, worn), 0);
    CHECK_EQ(inv.removeExact("helm", 1, {}), 1);
    CHECK_EQ(inv.count("helm"), 2);
}

TEST(items_single_things) {
    CHECK(kindOf("iron longsword#17") == "iron longsword");
    CHECK(kindOf("iron longsword") == "iron longsword");
    CHECK(kindOf("odd#name") == "odd#name");
    CHECK(kindOf("#5") == "#5");
    CHECK(singleId("iron longsword#17", 3) == "iron longsword#3");
    Inventory inv;
    StackState stolen;
    stolen.owner = "arrille";
    inv.add("iron longsword", 2);
    inv.add("iron longsword", 1, stolen);
    CHECK(inv.split("Iron Longsword", "iron longsword#1"));
    CHECK(inv.count("iron longsword") == 3);
    CHECK(inv.count("iron longsword#1") == 1);
    CHECK(inv.count("iron longsword#2") == 0);
    CHECK(!inv.split("iron longsword#2", "iron longsword#3"));
    CHECK(!inv.split("iron dagger", "iron dagger#3"));
    // A kind gives its plain ones first; the one with a history goes last.
    CHECK(inv.remove("iron longsword", 1) == 1);
    CHECK(inv.count("iron longsword#1") == 1);
    CHECK(inv.count("iron longsword") == 2);
    CHECK(inv.remove("iron longsword#1", 5) == 1);
    CHECK(inv.count("iron longsword") == 1);
    CHECK(inv.have("iron longsword") == 1);
    inv.add("iron longsword#9", 1);
    CHECK(inv.have("iron longsword") == 1 && inv.count("iron longsword") == 2);
    CHECK(inv.next("iron longsword")->id == "iron longsword#9");  // the plain one has an owner, so the newest goes first
    inv.rename("iron longsword#9", "iron longsword");
    CHECK(inv.have("iron longsword") == 2);
    CHECK(inv.next("iron longsword")->state.owner.empty());
    inv.remove("iron longsword", 1);
    // Whose it was stays with it.
    CHECK(inv.split("iron longsword", "iron longsword#4"));
    CHECK(inv.stacks().size() == 1);
    CHECK(inv.stacks()[0].state.owner == "arrille");
    CHECK(inv.removeStolen() == 1);
}

TEST(items_inventory_stolen) {
    ash::items::Inventory inv;
    ash::items::StackState theirs;
    theirs.owner = "arrille";
    inv.add("cup", 1);
    inv.add("cup", 2, theirs);
    ash::items::Inventory copy = inv;
    const auto taken = copy.takeStolen();
    int all = 0;
    for (const auto& s : taken) { all += s.count; CHECK(!s.state.owner.empty()); }
    CHECK_EQ(all, 2);
    CHECK_EQ(copy.removeStolen(), 0);
    CHECK_EQ(inv.removeStolen(), 2);
    CHECK_EQ(inv.count("cup"), 1);
}
