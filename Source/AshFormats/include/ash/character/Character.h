// Character creation data: the player's race, class and birthsign, and the starting attributes,
// skills and derived maxima they give. Spec: spec/esm.md §4.5 (RACE), §4.15 (CLAS), §4.18 (BSGN),
// §4.19 (SKIL); formulas in docs/importer.md §10.9.
#pragma once

#include "ash/Export.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ash::esm {
class WorldDatabase;
struct RaceData;
struct ClassData;
struct BirthsignData;
}

namespace ash::character {

enum Attribute : int32_t { Strength, Intelligence, Willpower, Agility, Speed, Endurance, Personality, Luck, AttributeCount };
constexpr int32_t kSkillCount = 27;
constexpr int32_t kEffectFortifyMaximumMagicka = 84;  // MGEF index (I)

// English display names. "" when out of range.
ASH_API const char* attributeName(int32_t a);       // "Strength" ... "Luck"
ASH_API const char* skillName(int32_t s);           // "Block" ... "Hand-to-hand", in SKIL INDX order
ASH_API const char* specializationName(int32_t s);  // "Combat", "Magic", "Stealth"

struct Character {
    std::string name, race, classId, birthsign;  // ids lower-cased
    bool female = false;
    int32_t attributes[AttributeCount] = {};
    int32_t skills[kSkillCount] = {};
    std::vector<int32_t> majorSkills, minorSkills;  // 5 each
    std::vector<std::string> spells;               // race + birthsign spells/abilities/powers (lower-cased ids), no duplicates
    int32_t level = 1;
    float levelHealth = -1;  // health the levels have given, each with the Endurance of its day; below 0: not known, worked out
    int32_t health = 0, magicka = 0, fatigue = 0;  // maxima
    // Progress (combat::useSkill, spec/rules.md §5): experience toward each skill's next point, and
    // major/minor skill increases since the last level-up.
    float skillProgress[kSkillCount] = {};
    int32_t levelProgress = 0;
    int32_t attributeIncreases[AttributeCount] = {};  // skill points gained since the last level, by governing attribute
};

// Starting character, with the original's starting numbers (quests and dialogue test them):
//  attributes = race base (by sex) + 10 for each of the class's two favoured attributes;
//  skills = 5 (misc), 15 (minor), 30 (major), +5 for skills of the class specialization, + race bonuses (I);
//  health = (Strength + Endurance) / 2; fatigue = Strength + Willpower + Agility + Endurance;
//  magicka = Intelligence * (fPCbaseMagickaMult + sum of Fortify Maximum Magicka ability magnitudes / 10) (I).
// Unknown race/class/birthsign ids leave those parts empty (attributes and skills then miss those
// contributions) but never crash.
// The class written into an id by the class builder; false for an ordinary class id.
ASH_API bool parseCustomClass(std::string_view id, esm::ClassData& out);

ASH_API Character makeCharacter(const esm::WorldDatabase& db, std::string_view name, std::string_view race, bool female,
                                std::string_view classId, std::string_view birthsign);
// Derived maxima from the current attributes, level and spells. Health above level 1 adds
// what its levels gave (levelHealth); where that is not known, fLevelUpHealthEndMult x present Endurance per level (I).
ASH_API void recompute(const esm::WorldDatabase& db, Character& c);
// The magicka multiplier of a character (fPCbaseMagickaMult plus Fortify Maximum Magicka abilities / 10).
ASH_API float magickaMultiplier(const esm::WorldDatabase& db, const Character& c);

// The faces (part 0) or heads of hair (part 1) a player of this race and sex can have, by id, sorted: a vampire's and those the data keeps
// from players are left out.
ASH_API std::vector<std::string> looks(const esm::WorldDatabase& db, std::string_view race, bool female, int32_t part);

// The spells a new character knows from their skills (ids, lower-cased, sorted): of those the data marks for it (SPDT flag 0x2), the ones they
// could pay for and, by the original's way of casting, would bring off with a chance of fAutoPCSpellChance (I; spec/rules.md).
ASH_API std::vector<std::string> startingSpells(const esm::WorldDatabase& db, const Character& c);

// The class that ten answers lead to, by how many were a fighter's, a mage's and a thief's: seven of a kind give the plain one of it, else the
// playable class whose skills are mixed most like the answers (I). "" without classes.
ASH_API std::string classForAnswers(const esm::WorldDatabase& db, int32_t combat, int32_t magic, int32_t stealth);

// Choices for the menus, sorted by display name: playable races, playable classes, all birthsigns.
ASH_API std::vector<const esm::RaceData*> playableRaces(const esm::WorldDatabase& db);
ASH_API std::vector<const esm::ClassData*> playableClasses(const esm::WorldDatabase& db);
ASH_API std::vector<const esm::BirthsignData*> birthsigns(const esm::WorldDatabase& db);

}  // namespace ash::character
