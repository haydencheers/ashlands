// Magic: what the effects do, what casting costs, and the set of effects working on one actor.
// Effect indices are the engine's fixed list (MGEF); the rules are our own (I): spec/rules.md §8.
#pragma once

#include "ash/Export.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "ash/character/Character.h"
#include "ash/esm/WorldDatabase.h"

namespace ash::magic {

constexpr int kEffectCount = 143;
constexpr int32_t kRangeSelf = 0, kRangeTouch = 1, kRangeTarget = 2;
constexpr int32_t kSpell = 0, kAbility = 1, kBlight = 2, kDisease = 3, kCurse = 4, kPower = 5;

namespace fx {
enum : int {
    WaterBreathing = 0, SwiftSwim = 1, WaterWalking = 2, Shield = 3, FireShield = 4, LightningShield = 5, FrostShield = 6,
    Burden = 7, Feather = 8, Jump = 9, Levitate = 10, SlowFall = 11, Lock = 12, Open = 13,
    FireDamage = 14, ShockDamage = 15, FrostDamage = 16, DrainAttribute = 17, DrainHealth = 18, DrainMagicka = 19,
    DrainFatigue = 20, DrainSkill = 21, DamageAttribute = 22, DamageHealth = 23, DamageMagicka = 24,
    DamageFatigue = 25, DamageSkill = 26, Poison = 27, WeaknessFire = 28, WeaknessFrost = 29, WeaknessShock = 30,
    WeaknessMagicka = 31, WeaknessPoison = 35, Invisibility = 39, Chameleon = 40, Light = 41, Sanctuary = 42, NightEye = 43,
    Charm = 44, Paralyze = 45, Silence = 46, CalmHumanoid = 49, CalmCreature = 50, FrenzyHumanoid = 51,
    FrenzyCreature = 52, Dispel = 57, Telekinesis = 59, Mark = 60, Recall = 61, DivineIntervention = 62,
    AlmsiviIntervention = 63, CureCommon = 69, CureBlight = 70, CureCorprus = 71, CurePoison = 72, CureParalyze = 73,
    RestoreAttribute = 74, RestoreHealth = 75, RestoreMagicka = 76, RestoreFatigue = 77, RestoreSkill = 78,
    FortifyAttribute = 79, FortifyHealth = 80, FortifyMagicka = 81, FortifyFatigue = 82, FortifySkill = 83,
    FortifyMaximumMagicka = 84, AbsorbAttribute = 85, AbsorbHealth = 86, AbsorbMagicka = 87, AbsorbFatigue = 88,
    AbsorbSkill = 89, ResistFire = 90, ResistFrost = 91, ResistShock = 92, ResistMagicka = 93, ResistPoison = 97,
    ResistCorprus = 96, WeaknessCorprus = 34, ResistParalysis = 99, Corprus = 132, SunDamage = 135,
};
}  // namespace fx

ASH_API const char* effectName(int effect);              // "Fire Damage"; "" if out of range
ASH_API bool harmful(int effect);                        // resisted, and a hostile act on someone else
ASH_API bool instant(int effect);                        // does its work once, whatever the duration
// Whether Reflect can send it back. The masters mark no effect as proof against it, so the rule is ours (I): what their records leave
// to no spellmaker and no enchanter (the sun on a vampire, corprus, stunted magicka) is no spell to be thrown back.
ASH_API bool reflectable(const esm::MagicEffectData& effect);
ASH_API bool isCorprus(const esm::SpellData& spell);
// How many times its first strength corprus has after so many days, for somebody with this much resistance to it (percent; weakness below 0).
ASH_API float corprusGrowth(int days, float resistance);
ASH_API std::string describe(const esm::MagicEffect& e);  // "Restore Health 5-10 pts for 3 s on self"
ASH_API int32_t schoolSkill(int32_t school);             // the skill that governs a school
// The school of a spell: that of its first effect.
ASH_API int32_t schoolOf(const esm::WorldDatabase& db, const std::vector<esm::MagicEffect>& effects);

// Magicka for a spell: the record's cost, or one worked out from its effects, scaled by the school skill (no failure
// roll: PLAN.md §5). 1.25 times at skill 0, 0.75 at 100.
ASH_API int32_t baseCost(const esm::WorldDatabase& db, const esm::SpellData& spell);
ASH_API int32_t castCost(const esm::WorldDatabase& db, const esm::SpellData& spell, int32_t skill);

struct Active {
    int32_t effect = -1;
    int32_t arg = -1;          // attribute or skill index, else -1
    float magnitude = 0;
    float remaining = 0;       // seconds; unused when constant
    bool constant = false;     // abilities, diseases, worn enchantments
    std::string source;        // spell, item or enchantment id (lower case)
};

// What the effects change while they last.
struct Modifiers {
    float attributes[character::AttributeCount] = {};
    float skills[character::kSkillCount] = {};
    float health = 0, magicka = 0, fatigue = 0;  // to the maxima and the current values alike
};

// Changes to the current values over a step of time (positive restores).
struct Pulse {
    float health = 0, magicka = 0, fatigue = 0;
    float healthToCaster = 0, magickaToCaster = 0, fatigueToCaster = 0;  // absorbed
};

using Roll = std::function<float()>;  // uniform in [0, 1)

class ASH_API Effects {
public:
    std::vector<Active> list;
    float damagedAttribute[character::AttributeCount] = {};  // Damage Attribute: stays until restored
    float damagedSkill[character::kSkillCount] = {};

    // Adds one source's effects of one range, replacing what that source already had there. Harmful effects are cut
    // by the target's resistances unless the caster is the target.
    void add(std::string_view source, const std::vector<esm::MagicEffect>& effects, int32_t range, const Roll& roll,
             bool constant = false, bool resisted = true);
    Pulse tick(float seconds);
    // How long someone with this health, healing by so much a second, can let time run before they fall to `least`; `seconds` if never.
    float secondsUntil(float health, float maxHealth, float heals, float least, float seconds) const;
    Modifiers modifiers() const;
    float total(int effect, int arg = -1) const;
    bool has(int effect) const { return total(effect) > 0.f; }
    bool hasSource(std::string_view source) const;
    void removeSource(std::string_view source);
    void removeEffect(int effect);
};

}  // namespace ash::magic
