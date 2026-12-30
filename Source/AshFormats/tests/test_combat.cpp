// Tests for the combat and crime rules (spec/rules.md) and the CREA NPDT / AIDT decoding (spec/esm.md
// §4.1.2, §4.2.1). Data-driven tests skip when the masters are absent.
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>

#include "ash/character/Character.h"
#include "ash/combat/Combat.h"
#include "ash/social/Social.h"
#include "ash/combat/Crime.h"
#include "ash/magic/Magic.h"
#include "ash/esm/WorldDatabase.h"
#include "test.h"

using namespace ash::esm;
using namespace ash::combat;
namespace ch = ash::character;

namespace {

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

bool near(float a, float b, float eps = 0.01f) { return std::fabs(a - b) <= eps; }

// Hits of `hit` (after armour) to bring `health` to 0.
int hitsToKill(float health, const Hit& hit, float rating) {
    Stats target;
    target.health = target.maxHealth = health;
    int n = 0;
    while (target.health > 0 && n < 1000) {
        applyHit(target, hit, rating);
        ++n;
    }
    return n;
}

constexpr int32_t kShortBlade = 22, kLongBlade = 5, kHandToHand = 26, kMarksman = 23, kBlunt = 4, kAxe = 6, kSpear = 7;

}  // namespace

// Rules with synthetic numbers, no data needed.
TEST(combat_rules_synthetic) {
    CHECK_EQ(weaponSkill(nullptr), kHandToHand);
    BaseObject w;
    w.weapon.emplace();
    w.item.emplace();
    w.item->weight = 10;
    const std::pair<WeaponType, int32_t> map[] = {
        {WeaponType::ShortBlade, kShortBlade}, {WeaponType::LongBlade, kLongBlade}, {WeaponType::LongBladeTwoHand, kLongBlade},
        {WeaponType::BluntOneHand, kBlunt},    {WeaponType::BluntTwoWide, kBlunt},  {WeaponType::SpearTwoWide, kSpear},
        {WeaponType::AxeTwoHand, kAxe},        {WeaponType::Bow, kMarksman},        {WeaponType::Thrown, kMarksman},
        {WeaponType::Bolt, kMarksman}};
    for (const auto& [t, s] : map) {
        w.weapon->type = int16_t(t);
        CHECK_EQ(weaponSkill(&w), s);
    }
    w.weapon->type = int16_t(WeaponType::LongBladeTwoHand);
    CHECK(isTwoHanded(&w) && !isRanged(&w));
    w.weapon->type = int16_t(WeaponType::Bow);
    CHECK(isTwoHanded(&w) && isRanged(&w));
    w.weapon->type = int16_t(WeaponType::Thrown);
    CHECK(!isTwoHanded(&w) && isRanged(&w));
    w.weapon->type = int16_t(WeaponType::ShortBlade);
    CHECK(!isTwoHanded(&w) && !isRanged(&w) && !isTwoHanded(nullptr) && !isRanged(nullptr));

    // Strength 50 and skill 50 scale by exactly 1 at full fatigue.
    Stats s;
    s.attributes[ch::Strength] = 50;
    s.skills[kShortBlade] = 50;
    s.fatigue = s.maxFatigue = 100;
    w.weapon->slash[0] = 2;
    w.weapon->slash[1] = 10;
    CHECK(near(meleeHit(s, &w, AttackType::Slash, 0).damage, 2));
    CHECK(near(meleeHit(s, &w, AttackType::Slash, 0.5f).damage, 6));
    CHECK(near(meleeHit(s, &w, AttackType::Slash, 1).damage, 10));
    CHECK(near(meleeHit(s, &w, AttackType::Slash, 2).damage, 10));  // swing clamps
    CHECK(near(meleeHit(s, &w, AttackType::Chop, 1).damage, 0));     // chop range is 0-0
    CHECK(near(meleeHit(s, &w, AttackType::Slash, 1).fatigueDamage, 2.5f));
    s.fatigue = 0;
    CHECK(near(meleeHit(s, &w, AttackType::Slash, 1).damage, 7.5f));  // exhausted: x0.75
    s.fatigue = 100;
    s.attributes[ch::Strength] = 100;
    s.skills[kShortBlade] = 100;
    CHECK(near(meleeHit(s, &w, AttackType::Slash, 1).damage, 22.5f));
    CHECK(meleeHit(s, &w, AttackType::Slash, 1).knockdown);
    CHECK(!meleeHit(s, &w, AttackType::Slash, 0.5f).knockdown);
    CHECK(meleeHit(s, &w, AttackType::Slash, 1, 0, 125).knockdown);   // 200 against 75 and Agility
    CHECK(!meleeHit(s, &w, AttackType::Slash, 1, 0, 126).knockdown);

    // Hand-to-hand: fatigue first; health only on creatures or exhausted targets.
    s.skills[kHandToHand] = 50;
    const Hit punch = meleeHit(s, nullptr, AttackType::Chop, 1);
    CHECK(punch.handToHand);
    CHECK(near(punch.fatigueDamage, 50 * 0.5f * 1.5f));
    CHECK(near(punch.damage, punch.fatigueDamage * 0.5f));
    Stats npc;
    npc.health = npc.maxHealth = 50;
    npc.fatigue = npc.maxFatigue = 100;
    CHECK(applyHit(npc, punch, 0));  // a strong full swing knocks down
    CHECK(near(npc.health, 50));
    CHECK(near(npc.fatigue, 100 - punch.fatigueDamage));
    applyHit(npc, punch, 0);
    CHECK(near(npc.health, 50));  // still has fatigue before this punch
    applyHit(npc, punch, 0);
    CHECK(npc.fatigue == 0);
    CHECK(near(npc.health, 50));  // fatigue was 25 when this punch landed
    applyHit(npc, punch, 0);
    CHECK(near(npc.health, 50 - punch.damage));
    Stats crab;
    crab.creature = true;
    crab.health = 15;
    applyHit(crab, punch, 0);
    CHECK(near(crab.health, std::max(0.0f, 15 - punch.damage)));

    // Creature attacks.
    Stats beast;
    beast.creature = true;
    beast.skills[kHandToHand] = 50;
    beast.creatureAttacks[1][0] = 4;
    beast.creatureAttacks[1][1] = 8;
    CHECK(near(meleeHit(beast, nullptr, AttackType::Chop, 0.5f, 1).damage, 6));
    CHECK(near(meleeHit(beast, nullptr, AttackType::Chop, 0.5f, 0).damage, 0));

    // Armour.
    CHECK(near(applyArmor(10, 0), 10));
    CHECK(near(applyArmor(10, 10), 5));
    CHECK(near(applyArmor(10, 1000), 2.5f));  // floor 0.25
    CHECK(near(applyArmor(0, 10), 0));
    CHECK(near(applyArmor(-3, 10), 0));

    // Costs.
    CHECK(near(swingFatigueCost(s, &w, 1), 2 + 0.25f * 10));
    CHECK(near(swingFatigueCost(s, nullptr, 0), 2));
    Stats e;
    e.attributes[ch::Endurance] = 50;
    e.attributes[ch::Willpower] = 30;
    CHECK(near(fatigueRegenPerSecond(e), 2.5f + 1));
    e.skills[20] = 100;
    CHECK(near(jumpFatigueCost(e), 4));

    // An average fighter swinging a heavy weapon steadily (a blow every second and a half) runs out of breath.
    Stats a;
    a.attributes[ch::Endurance] = 50;
    a.fatigue = a.maxFatigue = 180;
    BaseObject maul = w;
    maul.item->weight = 30;
    int blows = 0;
    for (; blows < 100 && a.fatigue > 0; ++blows)
        a.fatigue = std::min(a.maxFatigue, a.fatigue + fatigueRegenPerSecond(a) * 1.5f) - swingFatigueCost(a, &maul, 1);
    CHECK(blows < 60);

    // Falls: nothing for a few metres; about 20 m (1515 units) kills a beginner; practice softens it.
    WorldDatabase plain;
    CHECK(near(fallDamage(plain, 390, 30), 0));
    CHECK(fallDamage(plain, 1515, 30) > 60);
    CHECK(fallDamage(plain, 1515, 100) < fallDamage(plain, 1515, 30) * 0.5f);

    // Crime with no data: defaults.
    WorldDatabase none;
    CHECK_EQ(bounty(none, Crime::Theft, 0), 0);
    CHECK_EQ(jailDays(none, 0), 0);
    Stats guard;
    guard.ai.alarm = 100;
    CHECK(witnessReports(guard));
    guard.creature = true;
    CHECK(!witnessReports(guard));
    CHECK(!witnessReports(Stats{}));
}

// spec §4.2.1 and §4.1.2: CREA NPDT and AIDT.
TEST(combat_masters_decoding) {
    REQUIRE_DATA();
    const WorldDatabase* db = masters();
    CHECK(db != nullptr);
    if (!db) return;
    const BaseObject* crab = db->findBase("mudcrab");
    CHECK(crab && crab->actor && crab->actor->creature);
    if (crab && crab->actor && crab->actor->creature) {
        const CreatureStats& c = *crab->actor->creature;
        CHECK_EQ(c.type, 0);
        CHECK_EQ(c.level, 1);
        CHECK_EQ(c.health, 15);
        CHECK_EQ(c.magicka, 5);
        CHECK_EQ(c.fatigue, 400);
        CHECK_EQ(c.soul, 5);
        CHECK_EQ(c.attributes[ch::Strength], 15);
        CHECK_EQ(c.combat, 30);
        CHECK_EQ(c.attacks[0][0], 1);
        CHECK_EQ(c.attacks[0][1], 1);
        CHECK_EQ(int(crab->actor->ai.fight), 83);
        CHECK_EQ(int(crab->actor->ai.flee), 30);
        CHECK_EQ(int(crab->actor->ai.alarm), 0);
    }
    const BaseObject* saint = db->findBase("golden saint");
    CHECK(saint && saint->actor && saint->actor->creature);
    if (saint && saint->actor && saint->actor->creature) {
        const CreatureStats& c = *saint->actor->creature;
        CHECK_EQ(c.type, 1);  // daedra
        CHECK_EQ(c.level, 20);
        CHECK_EQ(c.soul, 400);
        CHECK_EQ(c.health, 250);
        CHECK_EQ(c.attacks[0][0], 20);
        CHECK_EQ(c.attacks[2][1], 60);
    }
    const BaseObject* ghost = db->findBase("ancestor_ghost");
    CHECK(ghost && ghost->actor && ghost->actor->creature && ghost->actor->creature->type == 2);  // undead

    // Survey: every CREA has a 96-byte NPDT, sane numbers; every NPC_ (one excepted) has AIDT.
    int creatures = 0, bad = 0, guards = 0, guardsAlarm = 0, npcs = 0, alarmed = 0;
    for (const auto& [id, o] : db->baseObjects()) {
        if (o.type == BaseType::Creature) {
            ++creatures;
            if (!o.actor || !o.actor->creature) { ++bad; continue; }
            const CreatureStats& c = *o.actor->creature;
            if (c.type < 0 || c.type > 3 || c.level < 0 || c.level > 100 || c.health < 0) ++bad;
            for (auto& a : c.attacks)
                if (a[0] < 0 || a[0] > a[1]) ++bad;
        } else if (o.type == BaseType::Npc && o.actor) {
            ++npcs;
            if (o.actor->ai.alarm >= kWitnessAlarm) ++alarmed;
            if (toLowerAscii(o.actor->cls) == "guard") {
                ++guards;
                if (o.actor->ai.alarm == 100) ++guardsAlarm;
            }
        }
    }
    std::printf("    creatures %d (bad %d), npcs %d (alarm>=50: %d), class Guard %d (alarm 100: %d)\n", creatures, bad, npcs, alarmed,
                guards, guardsAlarm);
    CHECK_EQ(creatures, 396);
    CHECK_EQ(bad, 0);
    CHECK_EQ(guards, 82);
    CHECK_EQ(guardsAlarm, 67);  // the rest are scripted or story guards (spec §4.1.2)

    // NPDT 52 (guard) and autocalc (Fargoth).
    const BaseObject* guard = db->findBase("imperial guard");
    CHECK(guard && guard->actor && guard->actor->stats.size == 52);
    if (guard && guard->actor) {
        CHECK_EQ(int(guard->actor->ai.alarm), 100);
        CHECK_EQ(int(guard->actor->ai.hello), 30);
        CHECK_EQ(int(guard->actor->stats.health), 285);
        CHECK_EQ(int(guard->actor->stats.attributes[ch::Strength]), 100);
        CHECK_EQ(int(guard->actor->stats.skills[kLongBlade]), 75);
    }
    const BaseObject* fargoth = db->findBase("fargoth");
    CHECK(fargoth && fargoth->actor && fargoth->actor->stats.autoCalc);
    const BaseObject* arrille = db->findBase("arrille");
    CHECK(arrille && arrille->actor && arrille->actor->ai.services == 0x3fff);
}

TEST(combat_masters_stats) {
    REQUIRE_DATA();
    const WorldDatabase* db = masters();
    if (!db) return;
    const Stats crab = statsFor(*db, *db->findBase("mudcrab"));
    CHECK(crab.creature);
    CHECK_EQ(crab.level, 1);
    CHECK(near(crab.health, 15) && near(crab.maxHealth, 15));
    CHECK(near(crab.fatigue, 400));
    CHECK_EQ(crab.skills[kLongBlade], 30);   // combat
    CHECK_EQ(crab.skills[10], 90);           // Destruction: magic
    CHECK_EQ(crab.skills[kShortBlade], 20);  // stealth
    CHECK_EQ(crab.ai.fight, 83);
    CHECK(near(armorRating(*db, crab, {}), 0));

    const Stats guard = statsFor(*db, *db->findBase("imperial guard"));
    CHECK(!guard.creature);
    CHECK_EQ(guard.level, 20);
    CHECK(near(guard.maxHealth, 285) && near(guard.maxMagicka, 110) && near(guard.maxFatigue, 309));
    CHECK(witnessReports(guard));

    // Autocalc: Fargoth (level 2) from his race and class.
    const BaseObject* fo = db->findBase("fargoth");
    const Stats fargoth = statsFor(*db, *fo);
    CHECK_EQ(fargoth.level, 2);
    const RaceData* race = db->findRace(fo->actor->race);
    CHECK(race != nullptr);
    if (race) CHECK(fargoth.attributes[ch::Agility] >= race->attributes[ch::Agility][0]);
    CHECK(fargoth.maxHealth > 20 && fargoth.maxHealth < 80);
    CHECK(near(fargoth.maxFatigue, float(fargoth.attributes[0] + fargoth.attributes[2] + fargoth.attributes[3] + fargoth.attributes[5])));
    CHECK(near(fargoth.maxMagicka, float(fargoth.attributes[ch::Intelligence]) * 2));
    CHECK(!witnessReports(fargoth));
    // A high-level autocalc NPC grows: the Guard Captain (level 24) is strong.
    const Stats captain = statsFor(*db, *db->findBase("imperial guard captain"));
    CHECK_EQ(captain.level, 24);
    CHECK(captain.maxHealth > 200);
    for (int32_t a = 0; a < ch::AttributeCount; ++a) CHECK(captain.attributes[a] <= 100);
    for (int32_t s = 0; s < ch::kSkillCount; ++s) CHECK(captain.skills[s] <= 100);

    // The player.
    const ch::Character pc = ch::makeCharacter(*db, "Pc", "Dark Elf", false, "Warrior", "The Lady");
    const Stats p = statsFor(*db, pc);
    CHECK(!p.creature);
    CHECK_EQ(p.attributes[ch::Strength], pc.attributes[ch::Strength]);
    CHECK_EQ(p.skills[kShortBlade], pc.skills[kShortBlade]);
    CHECK(near(p.health, float(pc.health)) && near(p.maxFatigue, float(pc.fatigue)));
}

// The balance targets of the task: a starting Dark Elf Warrior with an iron dagger kills a mudcrab in
// 4-8 hits; an Imperial Guard with a silver longsword kills a level-1 player in a handful.
TEST(combat_masters_balance) {
    REQUIRE_DATA();
    const WorldDatabase* db = masters();
    if (!db) return;
    const ch::Character pc = ch::makeCharacter(*db, "Pc", "Dark Elf", false, "Warrior", "The Lady");
    const Stats p = statsFor(*db, pc);
    const Stats crab = statsFor(*db, *db->findBase("mudcrab"));
    const BaseObject* dagger = db->findBase("iron dagger");
    CHECK(dagger && dagger->weapon);
    const float crabArmor = armorRating(*db, crab, {});
    for (AttackType t : {AttackType::Chop, AttackType::Slash, AttackType::Thrust})
        for (float swing : {0.0f, 0.5f, 1.0f}) {
            const int n = hitsToKill(crab.maxHealth, meleeHit(p, dagger, t, swing), crabArmor);
            CHECK(n >= 4 && n <= 8);
        }
    // Unarmed against the mudcrab is slow but possible.
    const int fists = hitsToKill(crab.maxHealth, meleeHit(p, nullptr, AttackType::Chop, 0.5f), crabArmor);
    CHECK(fists > 8 && fists < 40);

    const Stats guard = statsFor(*db, *db->findBase("imperial guard"));
    const BaseObject* sword = db->findBase("silver longsword");
    CHECK(sword && sword->weapon);
    const float bare = armorRating(*db, p, {});
    CHECK(bare > 0 && bare < 1);
    for (float swing : {0.5f, 1.0f}) {
        const int n = hitsToKill(p.maxHealth, meleeHit(guard, sword, AttackType::Slash, swing), bare);
        CHECK(n >= 2 && n <= 6);
    }
    // Armour helps: a chitin set, worn with the player's Light Armor skill, takes more hits.
    const std::vector<std::string> chitin = {"chitin cuirass", "chitin helm", "chitin boots", "chitin greaves",
                                             "chitin pauldron - left", "chitin pauldron - right", "chitin guantlet - left",
                                             "chitin guantlet - right"};
    int found = 0;
    for (const std::string& id : chitin)
        if (const BaseObject* o = db->findBase(id)) {
            ++found;
            CHECK_EQ(armorSkill(*db, *o), 21);  // light
        }
    CHECK(found >= 6);
    const float armored = armorRating(*db, p, chitin);
    CHECK(armored > bare);
    const int bareHits = hitsToKill(p.maxHealth, meleeHit(guard, sword, AttackType::Slash, 0.5f), bare);
    const int armoredHits = hitsToKill(p.maxHealth, meleeHit(guard, sword, AttackType::Slash, 0.5f), armored);
    CHECK(armoredHits >= bareHits);
    // Weight classes from the GMSTs: an iron cuirass is heavy, a netch leather cuirass light.
    // Classes as the game shows them (I): weight vs slot base x 0.6 (light) / 0.9 (medium).
    const std::pair<const char*, int32_t> classes[] = {
        {"iron_cuirass", 3},          {"steel_cuirass", 3},      {"iron_helmet", 3},  {"iron_bracer_left", 3},
        {"ebony_closed_helm", 3},     {"imperial_chain_cuirass", 2}, {"bonemold_cuirass", 2},
        {"netch_leather_cuirass", 21}, {"netch_leather_boots", 21}, {"glass_cuirass", 21}, {"chitin_shield", 21}};
    for (const auto& [id, skill] : classes) {
        const BaseObject* o = db->findBase(id);
        CHECK(o != nullptr);
        if (o) CHECK_EQ(armorSkill(*db, *o), skill);
    }
    CHECK_EQ(armorSkill(*db, *dagger), -1);

    // A full-strength guard swing knocks down; a starting player's does not.
    CHECK(meleeHit(guard, sword, AttackType::Slash, 1).knockdown);
    CHECK(!meleeHit(p, dagger, AttackType::Slash, 1).knockdown);
    // Swinging the heavier sword costs more.
    CHECK(swingFatigueCost(p, sword, 1) > swingFatigueCost(p, dagger, 1));
    CHECK(fatigueRegenPerSecond(p) > 0);
}

TEST(combat_masters_skill_use) {
    REQUIRE_DATA();
    const WorldDatabase* db = masters();
    if (!db) return;
    ch::Character pc = ch::makeCharacter(*db, "Pc", "Dark Elf", false, "Warrior", "The Lady");
    const int32_t before = pc.skills[kLongBlade];  // a major combat skill
    const float use = skillUseValue(*db, kLongBlade, 0);
    CHECK(use > 0);
    const float needed = skillProgressNeeded(*db, pc, kLongBlade);
    CHECK(near(needed, float(before + 1) * 0.75f * 0.8f));
    int uses = 0;
    while (!useSkill(pc, kLongBlade, use, *db) && uses < 10000) ++uses;
    CHECK_EQ(pc.skills[kLongBlade], before + 1);
    CHECK_EQ(pc.levelProgress, 6);  // quarters: a major skill counts one and a half
    CHECK(near(pc.skillProgress[kLongBlade], 0));
    // A misc skill counts too, at the standard rate.
    const int32_t misc = 16;  // Alchemy, not a Warrior skill
    while (!useSkill(pc, misc, 1000, *db)) {}
    CHECK_EQ(pc.levelProgress, 10);
    CHECK_EQ(ash::social::levelUpGain(0), 1);
    CHECK_EQ(ash::social::levelUpGain(4), 2);
    CHECK_EQ(ash::social::levelUpGain(10), 5);
    CHECK(!useSkill(pc, -1, 10, *db));
    CHECK(!useSkill(pc, kLongBlade, 0, *db));
    CHECK(near(skillUseValue(*db, 99, 0), 0));
}

TEST(combat_masters_crime) {
    REQUIRE_DATA();
    const WorldDatabase* db = masters();
    if (!db) return;
    CHECK_EQ(bounty(*db, Crime::Trespass), 5);
    CHECK_EQ(bounty(*db, Crime::Pickpocket), 25);
    CHECK_EQ(bounty(*db, Crime::Assault), 40);
    CHECK_EQ(bounty(*db, Crime::Murder), 1000);
    CHECK_EQ(bounty(*db, Crime::Theft, 160), 160);
    CHECK_EQ(bounty(*db, Crime::Theft, 0), 0);
    CHECK_EQ(fine(*db, 40), 40);
    CHECK_EQ(jailDays(*db, 0), 0);
    CHECK_EQ(jailDays(*db, 5), 1);
    CHECK_EQ(jailDays(*db, 100), 1);
    CHECK_EQ(jailDays(*db, 101), 2);
    CHECK_EQ(jailDays(*db, 1000), 10);
}

TEST(combat_shields_block_more_than_blades) {
    CHECK(ash::combat::blockedShare(5, true) > ash::combat::blockedShare(5, false));
    CHECK(ash::combat::blockedShare(100, true) < 1.0f);
    CHECK(ash::combat::blockedShare(100, false) > ash::combat::blockedShare(0, false));
}

TEST(combat_flee_by_temperament) {
    ash::esm::AiSettings ai;
    ai.fight = 30;
    ai.flee = 100;
    CHECK(ash::combat::shouldFlee(ai, 50, 50));
    ai.flee = 30;
    CHECK(!ash::combat::shouldFlee(ai, 50, 50));
    CHECK(ash::combat::shouldFlee(ai, 5, 50));
    ai.flee = 0;
    CHECK(!ash::combat::shouldFlee(ai, 1, 50));
}

TEST(combat_sneaking_and_pockets) {
    using namespace ash::combat;
    CHECK(noticeRange(80, 50, false, true) < noticeRange(10, 50, false, true));
    CHECK(noticeRange(30, 40, true, true) < noticeRange(30, 40, false, true));
    CHECK(noticeRange(30, 40, false, false) < noticeRange(30, 40, false, true));
    CHECK(noticeRange(100, 100, true, false) >= 50.f);
    CHECK(noticeRange(30, 40, false, true, 90) > noticeRange(30, 40, false, true, 10));
    CHECK(noticeRange(30, 40, false, true) == noticeRange(30, 40, false, true, 50));
    CHECK(canLift(30, 40, 250, 0.f));
    CHECK(!canLift(30, 40, 500, 0.f));
    CHECK(!canLift(5, 30, 0, 1.f));
}

TEST(combat_worked_out_spells) {
    if (ashtest::dataDir().empty()) { ashtest::g_skipped = true; return; }
    ash::esm::WorldDatabase db;
    std::string err;
    CHECK(db.addFile(ashtest::dataDir() + "/Morrowind.esm", err));
    int people = 0, more = 0, sellers = 0;
    for (const auto& [key, b] : db.baseObjects()) {
        if (b.type != ash::esm::BaseType::Npc || !b.actor || b.actor->stats.size != 12) continue;
        ++people;
        const auto all = spellsOf(db, b);
        const Stats s = statsFor(db, b);
        CHECK(all.size() >= b.actor->spells.size() && all.size() <= b.actor->spells.size() + 27);
        if (all.size() == b.actor->spells.size()) continue;
        ++more;
        sellers += (b.actor->ai.services & 0x800) != 0;
        for (size_t i = b.actor->spells.size(); i < all.size(); ++i) {
            const ash::esm::SpellData* sp = db.findSpell(all[i]);
            CHECK(sp && float(ash::magic::baseCost(db, *sp)) * 3.f <= s.maxMagicka);
        }
    }
    std::printf("    worked out: %d people, %d with more spells than written, %d of them sell spells\n", people, more, sellers);
    CHECK(more > 0 && more < people);
}

TEST(combat_running_speed) {
    ash::esm::WorldDatabase none;
    // Speed 50, Athletics 30: a walk of 150 units a second, run at 1.75 + 0.3 of it.
    CHECK(std::fabs(ash::combat::runSpeed(none, 50, 30) - 307.5f) < 0.01f);
    CHECK(std::fabs(ash::combat::flySpeed(none, 40) - 123.f) < 0.01f);
}
