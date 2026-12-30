// Remastered combat rules (PLAN.md §5): actor numbers, melee hits, armour, fatigue and skill use.
// Formulas: spec/rules.md. Record layouts: spec/esm.md §4.1 (NPC_), §4.2 (CREA), §4.16 (WEAP/ARMO).
#pragma once

#include "ash/Export.h"

#include <cstdint>
#include <string>
#include <vector>

#include "ash/character/Character.h"
#include "ash/esm/WorldRecords.h"

namespace ash::esm {
class WorldDatabase;
}

namespace ash::combat {

// One actor's numbers in play.
struct Stats {
    int32_t level = 1;
    int32_t attributes[character::AttributeCount] = {};
    int32_t skills[character::kSkillCount] = {};   // creatures: filled from combat/magic/stealth by specialization (I)
    float health = 0, magicka = 0, fatigue = 0;     // current
    float maxHealth = 0, maxMagicka = 0, maxFatigue = 0;
    esm::AiSettings ai;
    bool creature = false;
    int32_t creatureAttacks[3][2] = {};              // creatures: min/max of attack 1..3
};

// NPC_ (52-byte NPDT, or autocalc from race + class + level for the 12-byte form, spec/rules.md §1) or
// CREA. Any other base object gives default Stats.
ASH_API Stats statsFor(const esm::WorldDatabase& db, const esm::BaseObject& actor);
// The spells somebody knows: those of their record, and for people whose numbers the game works out those their skills earn (spec/rules.md 1).
ASH_API std::vector<std::string> spellsOf(const esm::WorldDatabase& db, const esm::BaseObject& actor);
// The player: attributes, skills, level and maxima of the character; current = maximum.
ASH_API Stats statsFor(const esm::WorldDatabase& db, const character::Character& pc);

enum class AttackType : uint8_t { Chop, Slash, Thrust };

struct Hit {
    float damage = 0;         // health damage (before armour; see applyArmor)
    float fatigueDamage = 0;  // fatigue damage
    bool knockdown = false;   // a full, strong swing staggers the target to the ground
    bool handToHand = false;  // health damage applies only to a creature or a target with no fatigue left
};

// Remastered melee (spec/rules.md §2): always connects. Base = lerp(weapon min, max of that attack, swing 0..1);
// scaled by Strength and the weapon's skill, and by the attacker's fatigue ratio. Hand-to-hand (weapon null) does
// fatigue damage, and health damage once the target's fatigue is 0 or the target is a creature. Creatures with
// no weapon use creatureAttacks[creatureAttack] (0..2). Ranged weapons use their chop damage. The nimbler the
// victim, the more it takes to knock them down.
ASH_API Hit meleeHit(const Stats& attacker, const esm::BaseObject* weapon, AttackType type, float swing, int32_t creatureAttack = 0,
                     int32_t victimAgility = 50);
// A bow or crossbow shot (spec/rules.md §2): launcher chop + ammunition chop (thrown weapons: ammo null),
// scaled like meleeHit with Marksman. draw 0..1.
ASH_API Hit rangedHit(const Stats& attacker, const esm::BaseObject* launcher, const esm::BaseObject* ammo, float draw);
// Applies a hit to a target (spec/rules.md §2): armour reduces health damage, fatigue drops, hand-to-hand
// health damage only lands on creatures or exhausted targets. Returns true if the target is knocked down
// (hit.knockdown, or its fatigue reached 0). Health and fatigue are clamped at 0.
ASH_API bool applyHit(Stats& target, const Hit& hit, float armorRating);

// Armour mitigation (spec/rules.md §3): the coverage-weighted sum of the worn pieces' ratings (each piece's
// rating x its armour skill / iBaseArmorSkill), with Unarmored for empty slots. Ids that are not ARMO are ignored.
ASH_API float armorRating(const esm::WorldDatabase& db, const Stats& wearer, const std::vector<std::string>& wornArmorIds);
// damage * max(damage / (damage + rating), 0.25).
ASH_API float applyArmor(float damage, float rating);
// Light Armor, Medium Armor or Heavy Armor skill index for an ARMO by its weight class (GMST i*Weight x
// fLightMaxMod / fMedMaxMod, I); -1 for anything else.
ASH_API int32_t armorSkill(const esm::WorldDatabase& db, const esm::BaseObject& armor);

// Blocking (spec/rules.md §2): the share of a blow's damage a raised shield or weapon takes away.
ASH_API float blockedShare(int32_t blockSkill, bool shield);

// Whether a fighter breaks off (spec/rules.md §9): the timid at once, others when badly hurt, by AIDT Flee.
ASH_API bool shouldFlee(const esm::AiSettings& ai, float health, float maxHealth);

// Costs (spec/rules.md §4): fatigue per swing (scaled by weapon weight and draw, I) and per jump; regen per second
// (from Endurance). Running costs nothing.
ASH_API float swingFatigueCost(const Stats& attacker, const esm::BaseObject* weapon, float swing);
ASH_API float jumpFatigueCost(const Stats& s);
ASH_API float dodgeFatigueCost(const Stats& s);  // ours (docs/plan-new-play.md)
ASH_API float fatigueRegenPerSecond(const Stats& s);

// How fast a person runs, and a flyer flies, in original units a second (GMST fMinWalkSpeed, fMaxWalkSpeed,
// fBaseRunMultiplier, fAthleticsRunBonus, fMinFlySpeed, fMaxFlySpeed; no allowance for load, I).
ASH_API float runSpeed(const esm::WorldDatabase& db, int32_t speed, int32_t athletics);
ASH_API float flySpeed(const esm::WorldDatabase& db, int32_t speed);

// Health a fall costs (spec/rules.md §4): distance in original units, less for the practised (GMST fFall*, I).
ASH_API float fallDamage(const esm::WorldDatabase& db, float distance, int32_t acrobatics);

// Which skill a weapon uses (character skill index; hand-to-hand for null) and its weapon type.
ASH_API int32_t weaponSkill(const esm::BaseObject* weapon);
ASH_API bool isTwoHanded(const esm::BaseObject* weapon);  // two-handed melee, bows and crossbows
ASH_API bool isRanged(const esm::BaseObject* weapon);     // bows, crossbows, thrown, arrows, bolts

// Skill use (spec/rules.md §5): adds experience to a skill; returns true if the skill rose (then
// pc.levelProgress counts major/minor rises). amount is usually skillUseValue(db, skill, use).
ASH_API bool useSkill(character::Character& pc, int32_t skill, float amount, const esm::WorldDatabase& db);
// SKIL use value (spec/esm.md §4.19): experience for one use of kind 0..3; 0 when unknown.
ASH_API float skillUseValue(const esm::WorldDatabase& db, int32_t skill, int32_t use);
// Experience needed for the skill's next point.
ASH_API float skillProgressNeeded(const esm::WorldDatabase& db, const character::Character& pc, int32_t skill);

}  // namespace ash::combat
