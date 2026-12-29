// Magic (ash/magic), against the masters' effects and spells.
#include "ash/esm/WorldDatabase.h"
#include "ash/magic/Magic.h"
#include "test.h"

using namespace ash::magic;
using ash::esm::MagicEffect;

namespace {
MagicEffect make(int effect, int magnitude, int duration, int range = 0) {
    MagicEffect e;
    e.effect = int16_t(effect);
    e.magnitudeMin = e.magnitudeMax = magnitude;
    e.duration = duration;
    e.range = range;
    return e;
}
const Roll kHalf = [] { return 0.5f; };
}  // namespace

TEST(magic_damage_and_restore_work_over_their_duration) {
    Effects fx_;
    fx_.add("a", {make(fx::RestoreHealth, 2, 5)}, 0, kHalf);
    float healed = 0;
    for (int i = 0; i < 20; ++i) healed += fx_.tick(0.5f).health;
    CHECK(healed > 9.9f && healed < 10.1f);
    CHECK(fx_.list.empty());
}

TEST(magic_fortify_lasts_and_damage_stays) {
    Effects f;
    MagicEffect fort = make(fx::FortifyAttribute, 10, 2);
    fort.attribute = 0;
    MagicEffect hurt = make(fx::DamageAttribute, 4, 1);
    hurt.attribute = 1;
    f.add("a", {fort, hurt}, 0, kHalf);
    CHECK_EQ(f.modifiers().attributes[0], 10.f);
    f.tick(3.f);
    CHECK_EQ(f.modifiers().attributes[0], 0.f);
    CHECK_EQ(f.modifiers().attributes[1], -4.f);
}

TEST(magic_resistance_and_recast) {
    Effects f;
    f.add("ward", {make(fx::ResistFire, 50, 30)}, 0, kHalf);
    f.add("bolt", {make(fx::FireDamage, 10, 1, 2)}, 2, kHalf);
    CHECK_EQ(f.total(fx::FireDamage), 5.f);
    f.add("bolt", {make(fx::FireDamage, 10, 1, 2)}, 2, kHalf);
    CHECK_EQ(f.total(fx::FireDamage), 5.f);  // a recast replaces
    f.add("ability", {make(fx::WaterWalking, 0, 0)}, 0, kHalf, true);
    f.tick(100.f);
    CHECK(f.has(fx::WaterWalking));
    f.removeSource("ability");
    CHECK(!f.has(fx::WaterWalking));
}

TEST(magic_masters_effects_and_costs) {
    REQUIRE_DATA();
    ash::esm::WorldDatabase db;
    std::string err;
    CHECK(db.addFile(ashtest::dataDir() + "/Morrowind.esm", err));
    int defined = 0;
    for (const auto& m : db.magicEffects()) defined += m.index >= 0;
    CHECK(defined >= 137);
    CHECK_EQ(schoolSkill(db.magicEffects()[fx::FireDamage].school), 10);
    CHECK_EQ(schoolSkill(db.magicEffects()[fx::RestoreHealth].school), 15);
    const ash::esm::SpellData* s = db.findSpell("fireball");
    if (s) {
        CHECK(castCost(db, *s, 0) > castCost(db, *s, 100));
        CHECK(!describe(s->effects.at(0)).empty());
    }
}

// Calculated spells carry their cost in the data, so it is the reference for the rule.
TEST(magic_calculated_costs_match_every_record) {
    REQUIRE_DATA();
    ash::esm::WorldDatabase db;
    std::string err;
    for (const char* f : {"/Morrowind.esm", "/Tribunal.esm", "/Bloodmoon.esm"}) CHECK(db.addFile(ashtest::dataDir() + f, err));
    int seen = 0, off = 0;
    for (const auto& [id, s] : db.spells()) {
        if (!(s.flags & 0x1) || s.type != kSpell || s.cost <= 0) continue;
        ++seen;
        if (baseCost(db, s) != s.cost && ++off <= 8)
            std::printf("  %s: record %d, ours %d\n", s.id.c_str(), int(s.cost), int(baseCost(db, s)));
    }
    std::printf("  %d calculated spells, %d off\n", seen, off);
    CHECK(seen > 500);
    CHECK_EQ(off, 0);
}

TEST(rest_stops_before_poison_kills) {
    Effects e;
    ash::esm::MagicEffect poison;
    poison.effect = fx::Poison;
    poison.magnitudeMin = poison.magnitudeMax = 2;
    poison.duration = 30;
    poison.range = 0;
    e.add("p", {poison}, 0, [] { return 0.5f; });
    // 60 in all. From 100 nobody need be woken; from 50 it is 5 health after 22 s; healing by 2 a second keeps pace.
    CHECK_EQ(e.secondsUntil(100, 100, 0, 5, 3600), 3600.f);
    const float t = e.secondsUntil(50, 100, 0, 5, 3600);
    CHECK(t >= 21 && t <= 23);
    CHECK_EQ(e.secondsUntil(50, 100, 2, 5, 3600), 3600.f);
    CHECK(e.has(fx::Poison));  // asking changes nothing
}

TEST(corprus_grows_less_for_the_resistant) {
    CHECK_EQ(corprusGrowth(0, 0), 1.f);
    CHECK_EQ(corprusGrowth(4, 0), 5.f);
    CHECK_EQ(corprusGrowth(4, 50), 3.f);
    CHECK_EQ(corprusGrowth(4, 100), 1.f);
    CHECK_EQ(corprusGrowth(4, 150), 1.f);
    CHECK_EQ(corprusGrowth(4, -50), 7.f);
}

TEST(magic_masters_looks) {
    if (ashtest::dataDir().empty()) { ashtest::g_skipped = true; return; }
    ash::esm::WorldDatabase db;
    std::string err;
    for (const char* f : {"/Morrowind.esm", "/Tribunal.esm", "/Bloodmoon.esm"}) CHECK(db.addFile(ashtest::dataDir() + f, err));
    const auto& all = db.magicEffects();
    CHECK(all.size() >= 141);
    CHECK(all[14].boltLook == "VFX_DestructBolt");
    CHECK(all[14].particles == "vfx_firealpha00A.tga");
    CHECK(all[3].hitLook == "VFX_ShieldHit");
    CHECK(reflectable(all[14]) && reflectable(all[45]) && reflectable(all[7]));
    CHECK(!reflectable(all[135]) && !reflectable(all[133]) && !reflectable(all[136]));
    // Every look named is a thing with a model.
    for (const auto& e : all)
        for (const std::string& id : {e.castLook, e.boltLook, e.hitLook, e.areaLook})
            if (!id.empty()) { const auto* b = db.findBase(id); CHECK(b && !b->model.empty()); }
}
