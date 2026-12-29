// Tests for character creation data: RACE, CLAS, BSGN and SKIL decoding (spec/esm.md §4.5, §4.15,
// §4.18, §4.19) and ash::character starting numbers. Data-driven tests skip when the masters are absent.
#include <algorithm>
#include <memory>
#include <string>

#include "ash/character/Character.h"
#include "ash/esm/WorldDatabase.h"
#include "test.h"

using namespace ash::esm;
using namespace ash::character;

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

bool hasSpell(const Character& c, const char* id) { return std::find(c.spells.begin(), c.spells.end(), id) != c.spells.end(); }

int32_t bonusFor(const RaceData& r, int32_t skill) {
    for (const auto& [s, b] : r.skillBonuses)
        if (s == skill) return b;
    return 0;
}

}  // namespace

TEST(character_names) {
    CHECK(std::string(attributeName(Strength)) == "Strength");
    CHECK(std::string(attributeName(Luck)) == "Luck");
    CHECK(std::string(attributeName(AttributeCount)) == "");
    CHECK(std::string(attributeName(-1)) == "");
    CHECK(std::string(skillName(0)) == "Block");
    CHECK(std::string(skillName(5)) == "Long Blade");
    CHECK(std::string(skillName(26)) == "Hand-to-hand");
    CHECK(std::string(skillName(27)) == "");
    CHECK(std::string(specializationName(1)) == "Magic");
    CHECK(std::string(specializationName(3)) == "");
}

// Unknown ids, even with no data loaded: empty parts, base skills, no crash.
TEST(character_unknown_ids) {
    WorldDatabase db;
    Character c = makeCharacter(db, "Nobody", "no race", true, "no class", "no sign");
    CHECK(c.name == "Nobody");
    CHECK(c.race.empty() && c.classId.empty() && c.birthsign.empty());
    CHECK(c.female);
    CHECK_EQ(c.attributes[Strength], 0);
    CHECK_EQ(c.skills[0], 5);
    CHECK_EQ(c.skills[26], 5);
    CHECK(c.majorSkills.empty() && c.minorSkills.empty() && c.spells.empty());
    CHECK_EQ(c.health, 0);
    CHECK_EQ(c.magicka, 0);
    CHECK_EQ(c.fatigue, 0);
    CHECK_EQ(c.level, 1);
    CHECK(playableRaces(db).empty() && playableClasses(db).empty() && birthsigns(db).empty());
    CHECK_EQ(db.skills().size(), size_t(27));
    CHECK_EQ(db.skills()[0].index, -1);
}

// spec §4.5: RADT attributes, skill bonuses and NPCS.
TEST(character_masters_races) {
    REQUIRE_DATA();
    const WorldDatabase* db = masters();
    CHECK(db != nullptr);
    if (!db) return;
    const auto races = playableRaces(*db);
    CHECK_EQ(races.size(), size_t(10));
    CHECK_EQ(db->races().size(), size_t(10));
    for (size_t i = 1; i < races.size(); ++i) CHECK(races[i - 1]->name < races[i]->name);
    CHECK(races.front()->name == "Argonian");
    CHECK(races.back()->name == "Wood Elf");

    const RaceData* d = db->findRace("dark elf");
    CHECK(d != nullptr);
    if (!d) return;
    CHECK(d->name == "Dark Elf");
    CHECK(!d->description.empty());
    // Strength Intelligence Willpower Agility Speed Endurance Personality Luck, male / female.
    const int32_t expect[8][2] = {{40, 40}, {40, 40}, {30, 30}, {40, 40}, {50, 50}, {40, 30}, {30, 40}, {40, 40}};
    for (int a = 0; a < 8; ++a) {
        CHECK_EQ(d->attributes[a][0], expect[a][0]);
        CHECK_EQ(d->attributes[a][1], expect[a][1]);
    }
    CHECK_EQ(d->skillBonuses.size(), size_t(7));
    CHECK_EQ(bonusFor(*d, 10), 10);  // Destruction
    CHECK_EQ(bonusFor(*d, 22), 10);  // Short Blade
    CHECK_EQ(bonusFor(*d, 5), 5);    // Long Blade
    CHECK_EQ(bonusFor(*d, 8), 5);    // Athletics
    CHECK_EQ(bonusFor(*d, 21), 5);   // Light Armor
    CHECK_EQ(bonusFor(*d, 23), 5);   // Marksman
    CHECK_EQ(bonusFor(*d, 14), 5);   // Mysticism
    CHECK_EQ(d->spells.size(), size_t(2));
    const SpellData* guardian = db->findSpell("ancestor guardian");
    CHECK(guardian != nullptr);
    if (guardian) CHECK_EQ(guardian->type, 5);  // power
    CHECK(std::find(d->spells.begin(), d->spells.end(), "ancestor guardian") != d->spells.end());

    // Orc has only five bonus skills (two RADT slots are -1 and dropped).
    const RaceData* orc = db->findRace("Orc");
    CHECK(orc && orc->skillBonuses.size() == 5);
    // Beast races keep their flag.
    const RaceData* arg = db->findRace("Argonian");
    CHECK(arg && (arg->flags & kRaceBeast) && (arg->flags & kRacePlayable));
    for (const RaceData* r : races)
        for (const auto& [s, b] : r->skillBonuses) CHECK(s >= 0 && s < kSkillCount && b > 0);
}

// spec §4.15: CLDT favoured attributes, specialization, (minor, major) skill pairs and playable flag.
TEST(character_masters_classes) {
    REQUIRE_DATA();
    const WorldDatabase* db = masters();
    if (!db) return;
    const auto classes = playableClasses(*db);
    CHECK_EQ(classes.size(), size_t(21));
    CHECK(classes.front()->name == "Acrobat");
    CHECK(classes.back()->name == "Witchhunter");
    for (const ClassData* k : classes) {
        CHECK_EQ(k->majorSkills().size(), size_t(5));
        CHECK_EQ(k->minorSkills().size(), size_t(5));
        // The ten skills are distinct and valid.
        std::vector<int32_t> all(k->skills, k->skills + 10);
        std::sort(all.begin(), all.end());
        CHECK(std::adjacent_find(all.begin(), all.end()) == all.end());
        CHECK(all.front() >= 0 && all.back() < kSkillCount);
        CHECK(k->attributes[0] != k->attributes[1]);
        CHECK(k->specialization >= 0 && k->specialization <= 2);
    }
    const ClassData* w = db->findClass("Warrior");
    CHECK(w != nullptr);
    if (!w) return;
    CHECK_EQ(w->attributes[0], int32_t(Strength));
    CHECK_EQ(w->attributes[1], int32_t(Endurance));
    CHECK_EQ(w->specialization, 0);
    CHECK(w->majorSkills() == (std::vector<int32_t>{5, 2, 3, 8, 0}));   // Long Blade, Medium/Heavy Armor, Athletics, Block
    CHECK(w->minorSkills() == (std::vector<int32_t>{1, 7, 23, 6, 4}));  // Armorer, Spear, Marksman, Axe, Blunt Weapon
    const ClassData* m = db->findClass("Mage");
    CHECK(m && m->specialization == 1 && m->attributes[0] == Intelligence && m->attributes[1] == Willpower);
    // Service variants share the name but are not playable.
    const ClassData* ms = db->findClass("Mage Service");
    CHECK(ms && ms->playable == 0 && ms->services != 0);
}

// spec §4.18: BSGN.
TEST(character_masters_birthsigns) {
    REQUIRE_DATA();
    const WorldDatabase* db = masters();
    if (!db) return;
    const auto signs = birthsigns(*db);
    CHECK_EQ(signs.size(), size_t(13));
    CHECK(signs.front()->name == "The Apprentice");
    CHECK(signs.back()->name == "The Warrior");
    for (const BirthsignData* b : signs) {
        CHECK(!b->spells.empty());
        CHECK(!b->texture.empty());
        CHECK(!b->description.empty());
        for (const std::string& s : b->spells) CHECK(db->findSpell(s) != nullptr);
    }
    const BirthsignData* atronach = db->findBirthsign("wombburned");
    CHECK(atronach && atronach->name == "The Atronach" && atronach->spells.size() == 1);
    const BirthsignData* lady = db->findBirthsign("Lady's Favor");
    CHECK(lady && lady->name == "The Lady" && lady->spells.size() == 2);
}

// spec §4.19: SKIL, and skillName against the GMST sSkill* display names.
TEST(character_masters_skills) {
    REQUIRE_DATA();
    const WorldDatabase* db = masters();
    if (!db) return;
    const auto& skills = db->skills();
    CHECK_EQ(skills.size(), size_t(27));
    for (int32_t i = 0; i < kSkillCount; ++i) {
        CHECK_EQ(skills[size_t(i)].index, i);
        CHECK(skills[size_t(i)].attribute >= 0 && skills[size_t(i)].attribute < AttributeCount);
        CHECK(!skills[size_t(i)].description.empty());
    }
    CHECK_EQ(skills[5].attribute, int32_t(Strength));        // Long Blade
    CHECK_EQ(skills[16].attribute, int32_t(Intelligence));   // Alchemy
    CHECK_EQ(skills[0].attribute, int32_t(Agility));         // Block
    CHECK_EQ(skills[12].attribute, int32_t(Personality));    // Illusion
    CHECK_EQ(skills[8].attribute, int32_t(Speed));           // Athletics
    CHECK_EQ(skills[5].specialization, 0);
    CHECK_EQ(skills[16].specialization, 1);
    CHECK_EQ(skills[23].specialization, 2);  // Marksman: stealth
    CHECK_EQ(skills[17].specialization, 1);  // Unarmored: magic
    // 9 skills per specialization.
    int per[3] = {};
    for (const SkillData& s : skills)
        if (s.specialization >= 0 && s.specialization < 3) ++per[s.specialization];
    CHECK(per[0] == 9 && per[1] == 9 && per[2] == 9);

    static const char* const gmst[kSkillCount] = {
        "sSkillBlock", "sSkillArmorer", "sSkillMediumarmor", "sSkillHeavyarmor", "sSkillBluntweapon", "sSkillLongblade",
        "sSkillAxe", "sSkillSpear", "sSkillAthletics", "sSkillEnchant", "sSkillDestruction", "sSkillAlteration",
        "sSkillIllusion", "sSkillConjuration", "sSkillMysticism", "sSkillRestoration", "sSkillAlchemy", "sSkillUnarmored",
        "sSkillSecurity", "sSkillSneak", "sSkillAcrobatics", "sSkillLightarmor", "sSkillShortblade", "sSkillMarksman",
        "sSkillMercantile", "sSkillSpeechcraft", "sSkillHandtohand"};
    for (int32_t i = 0; i < kSkillCount; ++i) {
        const std::string g = db->gameString(gmst[i], "?");
        if (g != skillName(i)) std::printf("    %s = \"%s\" vs \"%s\"\n", gmst[i], g.c_str(), skillName(i));
        CHECK(g == skillName(i));
    }
    static const char* const attr[AttributeCount] = {"sAttributeStrength", "sAttributeIntelligence", "sAttributeWillpower",
                                                     "sAttributeAgility", "sAttributeSpeed", "sAttributeEndurance",
                                                     "sAttributePersonality", "sAttributeLuck"};
    for (int32_t i = 0; i < AttributeCount; ++i) CHECK(db->gameString(attr[i], "?") == attributeName(i));
    CHECK(db->gameFloat("fPCbaseMagickaMult", -1) == 1.0f);
}

// Starting numbers worked out by hand from the dumped records (esmdump character).
TEST(character_masters_make_character) {
    REQUIRE_DATA();
    const WorldDatabase* db = masters();
    if (!db) return;

    // Dark Elf male Warrior, The Lady.
    // Attributes: race male + 10 Strength, + 10 Endurance.
    Character a = makeCharacter(*db, "Sera", "Dark Elf", false, "Warrior", "Lady's Favor");
    CHECK(a.race == "dark elf" && a.classId == "warrior" && a.birthsign == "lady's favor");
    const int32_t attrA[8] = {50, 40, 30, 40, 50, 50, 30, 40};
    for (int i = 0; i < 8; ++i) CHECK_EQ(a.attributes[i], attrA[i]);
    CHECK_EQ(a.skills[5], 40);   // Long Blade: major 30 + combat 5 + race 5
    CHECK_EQ(a.skills[0], 35);   // Block: major 30 + combat 5
    CHECK_EQ(a.skills[1], 20);   // Armorer: minor 15 + combat 5
    CHECK_EQ(a.skills[23], 20);  // Marksman: minor 15 (stealth) + race 5
    CHECK_EQ(a.skills[22], 15);  // Short Blade: misc 5 + race 10
    CHECK_EQ(a.skills[10], 15);  // Destruction: misc 5 + race 10
    CHECK_EQ(a.skills[26], 5);   // Hand-to-hand: misc
    CHECK_EQ(a.skills[7], 20);   // Spear: minor 15 + combat 5
    CHECK(a.majorSkills == (std::vector<int32_t>{5, 2, 3, 8, 0}));
    CHECK_EQ(a.health, 50);      // (50 + 50) / 2
    CHECK_EQ(a.fatigue, 170);    // 50 + 30 + 40 + 50
    CHECK_EQ(a.magicka, 40);     // 40 x 1
    CHECK_EQ(a.spells.size(), size_t(4));
    CHECK(hasSpell(a, "ancestor guardian") && hasSpell(a, "resist fire_75") && hasSpell(a, "lady's favor") &&
          hasSpell(a, "lady's grace"));

    // High Elf female Mage, The Atronach: magicka 60 x (1 + 1.5 + 2.0) = 270.
    Character b = makeCharacter(*db, "Ayla", "high elf", true, "mage", "Wombburned");
    const int32_t attrB[8] = {30, 60, 50, 40, 40, 30, 40, 40};
    for (int i = 0; i < 8; ++i) CHECK_EQ(b.attributes[i], attrB[i]);
    CHECK_EQ(b.skills[10], 45);  // Destruction: major 30 + magic 5 + race 10
    CHECK_EQ(b.skills[16], 30);  // Alchemy: minor 15 + magic 5 + race 10
    CHECK_EQ(b.skills[13], 25);  // Conjuration: minor 15 + magic 5 + race 5
    CHECK_EQ(b.skills[17], 20);  // Unarmored: minor 15 + magic 5
    CHECK_EQ(b.skills[22], 15);  // Short Blade: minor 15
    CHECK_EQ(b.skills[5], 5);    // Long Blade: misc
    CHECK_EQ(b.health, 30);      // (30 + 30) / 2
    CHECK_EQ(b.fatigue, 150);    // 30 + 50 + 40 + 30
    CHECK_EQ(b.magicka, 270);
    CHECK_EQ(b.spells.size(), size_t(7));
    CHECK(hasSpell(b, "wombburn") && hasSpell(b, "magicka mult bonus_15"));

    // Breton male Mage, The Mage: 60 x (1 + 0.5 + 0.5) = 120.
    Character c = makeCharacter(*db, "B", "Breton", false, "Mage", "Fay");
    CHECK_EQ(c.attributes[Intelligence], 60);
    CHECK_EQ(c.magicka, 120);
    CHECK_EQ(c.skills[14], 45);  // Mysticism: major 30 + magic 5 + race 10

    // recompute follows attribute changes.
    c.attributes[Intelligence] = 70;
    recompute(*db, c);
    CHECK_EQ(c.magicka, 140);
}

// The counts are the BODY records' own (type skin, part head or hair, not a vampire's, not kept from players).
TEST(character_looks) {
    const WorldDatabase* db = masters();
    if (!db) return;
    CHECK_EQ(int(looks(*db, "Dark Elf", false, 0).size()), 17);
    CHECK_EQ(int(looks(*db, "Argonian", true, 0).size()), 3);
    for (const RaceData* r : playableRaces(*db))
        for (int32_t part : {0, 1})
            for (bool female : {false, true}) {
                const auto v = looks(*db, r->id, female, part);
                CHECK(v.size() >= 3);
                for (const std::string& id : v) {
                    const BaseObject* b = db->findBase(id);
                    CHECK(b && b->body && !b->body->vampire && toLowerAscii(b->body->race) == toLowerAscii(r->id));
                }
            }
}

TEST(character_starting_spells) {
    const WorldDatabase* db = masters();
    if (!db) return;
    const auto has = [](const std::vector<std::string>& v, const char* id) { return std::find(v.begin(), v.end(), id) != v.end(); };
    const auto mage = startingSpells(*db, makeCharacter(*db, "a", "high elf", false, "mage", ""));
    CHECK(has(mage, "fire bite"));     // Destruction is a mage's major skill, the spell costs 6
    CHECK(!has(mage, "tap energy"));   // costs more than anybody starts with
    CHECK(mage.size() >= 4);
    CHECK(startingSpells(*db, makeCharacter(*db, "a", "nord", false, "warrior", "")).empty());
    for (const std::string& id : mage) CHECK((db->findSpell(id)->flags & 2u) != 0);
}

TEST(character_answers) {
    const WorldDatabase* db = masters();
    if (!db) return;
    CHECK(classForAnswers(*db, 10, 0, 0) == "warrior");
    CHECK(classForAnswers(*db, 1, 7, 2) == "mage");
    CHECK(classForAnswers(*db, 0, 3, 7) == "thief");
    // Every way to answer leads to a class one could have picked, and most of the classes can be reached.
    std::vector<std::string> seen;
    for (int c = 0; c <= 10; ++c)
        for (int m = 0; m + c <= 10; ++m) {
            const std::string id = classForAnswers(*db, c, m, 10 - c - m);
            const ClassData* k = db->findClass(id);
            CHECK(k && (k->playable & 1u));
            if (std::find(seen.begin(), seen.end(), id) == seen.end()) seen.push_back(id);
        }
    CHECK(seen.size() >= 10);
}
