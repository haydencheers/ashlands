#include "ash/combat/Combat.h"
#include "ash/magic/Magic.h"
#include "ash/social/Social.h"

#include <algorithm>
#include <cmath>

#include "ash/esm/WorldDatabase.h"

namespace ash::combat {

using character::Attribute;

namespace {

// Skill indices (SKIL INDX order, Character.cpp).
constexpr int32_t kBlunt = 4, kLongBlade = 5, kAxe = 6, kSpear = 7, kAthletics = 8, kUnarmored = 17,
                  kAcrobatics = 20, kShortBlade = 22, kMarksman = 23, kHandToHand = 26;
constexpr int32_t kMediumArmor = 2, kHeavyArmor = 3, kLightArmor = 21;

// Rule constants (spec/rules.md). Where a GMST of the original exists its value is noted (I); these are
// our rules, so they are constants, not read from the data.
constexpr float kStrengthBase = 0.5f;       // fDamageStrengthBase
constexpr float kStrengthPerPoint = 0.01f;  // fDamageStrengthMult 0.1 per 10 points
constexpr float kSkillBase = 0.5f;
constexpr float kSkillPerPoint = 0.01f;
constexpr float kFatigueFloor = 0.75f;      // damage multiplier at 0 fatigue
constexpr float kWeaponStagger = 0.25f;     // fatigue damage per point of weapon damage
constexpr float kHandToHandMin = 0.1f;      // fMinHandToHandMult
constexpr float kHandToHandMax = 0.5f;      // fMaxHandToHandMult
constexpr float kHandToHandHealth = 0.5f;   // health damage per point of fatigue damage (ours; fHandtoHandHealthPer is 0.1)
constexpr float kKnockdownSwing = 0.9f;
constexpr int32_t kKnockdownPower = 75;     // Strength + weapon skill must reach this and the victim's Agility
constexpr float kArmorMinMult = 0.25f;      // fCombatArmorMinMult
constexpr float kSwingBase = 2.0f;          // fFatigueAttackBase
constexpr float kSwingPerWeight = 0.25f;    // fWeaponFatigueMult
constexpr float kRegenBase = 2.5f;          // fFatigueReturnBase
constexpr float kRegenPerEndurance = 0.02f; // fFatigueReturnMult
constexpr float kJumpBase = 8.0f, kJumpPerAcrobatics = 0.04f, kJumpMin = 2.0f;

bool validSkill(int32_t s) { return s >= 0 && s < character::kSkillCount; }
float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
float lerp(float a, float b, float t) { return a + (b - a) * t; }

float strengthFactor(const Stats& s) { return kStrengthBase + kStrengthPerPoint * float(s.attributes[character::Strength]); }
float skillFactor(int32_t skill) { return kSkillBase + kSkillPerPoint * float(skill); }
float fatigueFactor(const Stats& s) {
    const float ratio = s.maxFatigue > 0 ? clamp01(s.fatigue / s.maxFatigue) : 1.0f;
    return kFatigueFloor + (1.0f - kFatigueFloor) * ratio;
}
int32_t skillOf(const Stats& s, int32_t skill) { return validSkill(skill) ? s.skills[skill] : 0; }

void attackRange(const esm::WeaponData& w, AttackType t, float& lo, float& hi) {
    const uint8_t* r = w.chop;
    if (t == AttackType::Slash) r = w.slash;
    if (t == AttackType::Thrust) r = w.thrust;
    lo = float(r[0]);
    hi = float(r[1]);
}

// Autocalc (12-byte NPDT) numbers from race, class and level (spec/rules.md §1, I).
void autoCalc(const esm::WorldDatabase& db, const esm::BaseObject& npc, Stats& out) {
    const esm::ActorData& a = *npc.actor;
    const bool female = (a.flags & esm::kNpcFemale) != 0;
    const character::Character base = character::makeCharacter(db, "", a.race, female, a.cls, "");
    const int32_t gained = std::max(0, int32_t(a.stats.level) - 1);
    const esm::ClassData* cls = db.findClass(a.cls);
    for (int32_t i = 0; i < character::AttributeCount; ++i) {
        const bool favoured = cls && (cls->attributes[0] == i || cls->attributes[1] == i);
        out.attributes[i] = std::min(100, base.attributes[i] + (favoured ? 2 * gained : gained / 2));
    }
    for (int32_t s = 0; s < character::kSkillCount; ++s) {
        int32_t growth = gained / 2;
        if (std::find(base.majorSkills.begin(), base.majorSkills.end(), s) != base.majorSkills.end()) growth = 2 * gained;
        else if (std::find(base.minorSkills.begin(), base.minorSkills.end(), s) != base.minorSkills.end()) growth = gained;
        out.skills[s] = std::min(100, base.skills[s] + growth);
    }
    const int32_t* at = out.attributes;
    out.maxHealth = float((at[character::Strength] + at[character::Endurance]) / 2) +
                    float(gained) * db.gameFloat("fLevelUpHealthEndMult", 0.1f) * float(at[character::Endurance]);
    out.maxHealth = std::floor(out.maxHealth);
    out.maxFatigue = float(at[character::Strength] + at[character::Willpower] + at[character::Agility] + at[character::Endurance]);
    out.maxMagicka = std::floor(float(at[character::Intelligence]) * db.gameFloat("fNPCbaseMagickaMult", 2.0f));
}

// Armour coverage slots (spec/rules.md §3): helm, cuirass, left/right pauldron, greaves, boots,
// left/right gauntlet (or bracer), shield.
constexpr int kSlots = 9;
constexpr float kSlotWeight[kSlots] = {0.1f, 0.3f, 0.1f, 0.1f, 0.1f, 0.1f, 0.05f, 0.05f, 0.1f};
int slotForArmorType(int32_t type) {
    switch (type) {
        case 0: return 0;
        case 1: return 1;
        case 2: return 2;
        case 3: return 3;
        case 4: return 4;
        case 5: return 5;
        case 6: case 9: return 6;
        case 7: case 10: return 7;
        case 8: return 8;
        default: return -1;
    }
}

}  // namespace

Stats statsFor(const esm::WorldDatabase& db, const esm::BaseObject& actor) {
    Stats out;
    if (!actor.actor) return out;
    const esm::ActorData& a = *actor.actor;
    out.ai = a.ai;
    if (actor.type == esm::BaseType::Creature && a.creature) {
        const esm::CreatureStats& c = *a.creature;
        out.creature = true;
        out.level = c.level;
        for (int32_t i = 0; i < character::AttributeCount; ++i) out.attributes[i] = c.attributes[i];
        const std::vector<esm::SkillData>& skills = db.skills();
        for (int32_t s = 0; s < character::kSkillCount; ++s) {
            int32_t spec = 0;
            if (size_t(s) < skills.size() && skills[size_t(s)].index == s) spec = skills[size_t(s)].specialization;
            out.skills[s] = spec == 1 ? c.magic : (spec == 2 ? c.stealth : c.combat);
        }
        out.maxHealth = float(c.health);
        out.maxMagicka = float(c.magicka);
        out.maxFatigue = float(c.fatigue);
        for (int i = 0; i < 3; ++i) {
            out.creatureAttacks[i][0] = c.attacks[i][0];
            out.creatureAttacks[i][1] = c.attacks[i][1];
        }
    } else if (actor.type == esm::BaseType::Npc) {
        const esm::NpcStats& n = a.stats;
        out.level = std::max<int32_t>(1, n.level);
        if (n.size == 52) {
            for (int32_t i = 0; i < character::AttributeCount; ++i) out.attributes[i] = n.attributes[i];
            for (int32_t s = 0; s < character::kSkillCount; ++s) out.skills[s] = n.skills[s];
            out.maxHealth = float(n.health);
            out.maxMagicka = float(n.magicka);
            out.maxFatigue = float(n.fatigue);
        } else {
            autoCalc(db, actor, out);
        }
    } else {
        return out;
    }
    out.health = out.maxHealth;
    out.magicka = out.maxMagicka;
    out.fatigue = out.maxFatigue;
    return out;
}

std::vector<std::string> spellsOf(const esm::WorldDatabase& db, const esm::BaseObject& actor) {
    std::vector<std::string> out;
    if (!actor.actor) return out;
    out = actor.actor->spells;
    if (actor.type != esm::BaseType::Npc || actor.actor->stats.size != 12) return out;
    const Stats s = statsFor(db, actor);
    static const char* const most[6] = {"iAutoSpellAlterationMax", "iAutoSpellConjurationMax", "iAutoSpellDestructionMax", "iAutoSpellIllusionMax", "iAutoSpellMysticismMax", "iAutoSpellRestorationMax"};
    const float least = db.gameFloat("fAutoSpellChance", 80.f);
    const int32_t times = std::max(1, db.gameInt("iAutoSpellTimesCanCast", 3)), aimed = db.gameInt("iAutoSpellAttSkillMin", 70);
    std::vector<std::pair<int32_t, std::string>> found[6];
    for (const auto& [key, sp] : db.spells()) {
        if (sp.type != magic::kSpell || !(sp.flags & 0x1u) || sp.effects.empty()) continue;
        const int32_t school = magic::schoolOf(db, sp.effects);
        if (school < 0 || school > 5) continue;
        const int32_t skill = s.skills[magic::schoolSkill(school)], cost = magic::baseCost(db, sp);
        const float chance = 2.f * float(skill) + float(s.attributes[character::Willpower]) / 5.f + float(s.attributes[character::Luck]) / 10.f - float(cost);
        if (chance < least || float(cost) * float(times) > s.maxMagicka) continue;
        if (skill < aimed && std::any_of(sp.effects.begin(), sp.effects.end(), [](const esm::MagicEffect& e) { return e.attribute >= 0 || e.skill >= 0; })) continue;
        found[school].push_back({cost, esm::toLowerAscii(sp.id)});
    }
    for (int i = 0; i < 6; ++i) {
        // The strongest they are up to, and of equals always the same.
        std::sort(found[i].begin(), found[i].end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
        const size_t n = size_t(std::max(0, db.gameInt(most[i], 5)));
        for (size_t k = 0; k < found[i].size() && k < n; ++k)
            if (std::none_of(out.begin(), out.end(), [&](const std::string& o) { return esm::toLowerAscii(o) == found[i][k].second; })) out.push_back(found[i][k].second);
    }
    return out;
}

Stats statsFor(const esm::WorldDatabase& /*db*/, const character::Character& pc) {
    Stats out;
    out.level = pc.level;
    for (int32_t i = 0; i < character::AttributeCount; ++i) out.attributes[i] = pc.attributes[i];
    for (int32_t s = 0; s < character::kSkillCount; ++s) out.skills[s] = pc.skills[s];
    out.health = out.maxHealth = float(pc.health);
    out.magicka = out.maxMagicka = float(pc.magicka);
    out.fatigue = out.maxFatigue = float(pc.fatigue);
    return out;
}

int32_t weaponSkill(const esm::BaseObject* weapon) {
    if (!weapon || !weapon->weapon) return kHandToHand;
    switch (esm::WeaponType(weapon->weapon->type)) {
        case esm::WeaponType::ShortBlade: return kShortBlade;
        case esm::WeaponType::LongBlade:
        case esm::WeaponType::LongBladeTwoHand: return kLongBlade;
        case esm::WeaponType::BluntOneHand:
        case esm::WeaponType::BluntTwoClose:
        case esm::WeaponType::BluntTwoWide: return kBlunt;
        case esm::WeaponType::SpearTwoWide: return kSpear;
        case esm::WeaponType::AxeOneHand:
        case esm::WeaponType::AxeTwoHand: return kAxe;
        default: return kMarksman;
    }
}

bool isTwoHanded(const esm::BaseObject* weapon) {
    if (!weapon || !weapon->weapon) return false;
    switch (esm::WeaponType(weapon->weapon->type)) {
        case esm::WeaponType::LongBladeTwoHand:
        case esm::WeaponType::BluntTwoClose:
        case esm::WeaponType::BluntTwoWide:
        case esm::WeaponType::SpearTwoWide:
        case esm::WeaponType::AxeTwoHand:
        case esm::WeaponType::Bow:
        case esm::WeaponType::Crossbow: return true;
        default: return false;
    }
}

bool isRanged(const esm::BaseObject* weapon) {
    return weapon && weapon->weapon && weapon->weapon->type >= int16_t(esm::WeaponType::Bow);
}

float blockedShare(int32_t blockSkill, bool shield) {
    const float skill = float(std::max(0, std::min(blockSkill, 100)));
    return shield ? 0.4f + skill * 0.005f : 0.25f + skill * 0.0035f;
}

bool shouldFlee(const esm::AiSettings& ai, float health, float maxHealth) {
    if (ai.flee >= 90 && ai.fight < 50) return true;
    return maxHealth > 0 && health / maxHealth < float(std::min<int>(ai.flee, 100)) * 0.004f;
}

Hit meleeHit(const Stats& attacker, const esm::BaseObject* weapon, AttackType type, float swing, int32_t creatureAttack, int32_t victimAgility) {
    Hit h;
    const int32_t firm = kKnockdownPower + victimAgility;
    swing = clamp01(swing);
    const float fat = fatigueFactor(attacker);
    const bool armed = weapon && weapon->weapon;
    if (!armed && attacker.creature) {
        const int i = std::clamp(creatureAttack, 0, 2);
        const float base = lerp(float(attacker.creatureAttacks[i][0]), float(attacker.creatureAttacks[i][1]), swing);
        // Creature attack values already reflect the creature's strength: only skill and fatigue scale them.
        h.damage = base * skillFactor(skillOf(attacker, kHandToHand)) * fat;
        h.fatigueDamage = h.damage * kWeaponStagger;
        h.knockdown = swing >= kKnockdownSwing && attacker.attributes[character::Strength] + skillOf(attacker, kHandToHand) >= firm;
        return h;
    }
    const int32_t skill = skillOf(attacker, weaponSkill(armed ? weapon : nullptr));
    if (!armed) {
        h.handToHand = true;
        h.fatigueDamage = float(skill) * lerp(kHandToHandMin, kHandToHandMax, swing) * strengthFactor(attacker) * fat;
        h.damage = h.fatigueDamage * kHandToHandHealth;
    } else {
        const esm::WeaponData& w = *weapon->weapon;
        float lo = 0, hi = 0;
        attackRange(w, isRanged(weapon) ? AttackType::Chop : type, lo, hi);
        h.damage = lerp(lo, hi, swing) * strengthFactor(attacker) * skillFactor(skill) * fat;
        h.fatigueDamage = h.damage * kWeaponStagger;
    }
    h.knockdown = swing >= kKnockdownSwing && attacker.attributes[character::Strength] + skill >= firm;
    return h;
}

Hit rangedHit(const Stats& attacker, const esm::BaseObject* launcher, const esm::BaseObject* ammo, float draw) {
    Hit h;
    draw = clamp01(draw);
    float base = 0;
    for (const esm::BaseObject* o : {launcher, ammo})
        if (o && o->weapon) base += lerp(float(o->weapon->chop[0]), float(o->weapon->chop[1]), draw);
    const int32_t skill = skillOf(attacker, kMarksman);
    h.damage = base * strengthFactor(attacker) * skillFactor(skill) * fatigueFactor(attacker);
    h.fatigueDamage = h.damage * kWeaponStagger;
    return h;
}

bool applyHit(Stats& target, const Hit& hit, float rating) {
    const bool healthLands = !hit.handToHand || target.creature || target.fatigue <= 0;
    target.fatigue = std::max(0.0f, target.fatigue - hit.fatigueDamage);
    if (healthLands) target.health = std::max(0.0f, target.health - applyArmor(hit.damage, rating));
    return hit.knockdown || target.fatigue <= 0;
}

float applyArmor(float damage, float rating) {
    if (damage <= 0) return 0;
    if (rating <= 0) return damage;
    return damage * std::max(damage / (damage + rating), kArmorMinMult);
}

int32_t armorSkill(const esm::WorldDatabase& db, const esm::BaseObject& armor) {
    if (!armor.wearable || !armor.wearable->armor) return -1;
    const char* gmst = "iCuirassWeight";
    switch (armor.wearable->type) {
        case 0: gmst = "iHelmWeight"; break;
        case 1: gmst = "iCuirassWeight"; break;
        case 2: case 3: gmst = "iPauldronWeight"; break;
        case 4: gmst = "iGreavesWeight"; break;
        case 5: gmst = "iBootsWeight"; break;
        case 6: case 7: case 9: case 10: gmst = "iGauntletWeight"; break;
        case 8: gmst = "iShieldWeight"; break;
        default: break;
    }
    const float base = float(db.gameInt(gmst, 0));
    const float w = armor.wearable->weight;
    if (w <= base * db.gameFloat("fLightMaxMod", 0.6f)) return kLightArmor;
    if (w <= base * db.gameFloat("fMedMaxMod", 0.9f)) return kMediumArmor;
    return kHeavyArmor;
}

float armorRating(const esm::WorldDatabase& db, const Stats& wearer, const std::vector<std::string>& wornArmorIds) {
    float slot[kSlots] = {};
    bool covered[kSlots] = {};
    for (const std::string& id : wornArmorIds) {
        const esm::BaseObject* o = db.findBase(id);
        if (!o || !o->wearable || !o->wearable->armor) continue;
        const int s = slotForArmorType(o->wearable->type);
        if (s < 0) continue;
        const float base = float(db.gameInt("iBaseArmorSkill", 30));
        const float r = float(o->wearable->armorRating) * float(skillOf(wearer, armorSkill(db, *o))) / (base > 0 ? base : 30.0f);
        slot[s] = covered[s] ? std::max(slot[s], r) : r;
        covered[s] = true;
    }
    // Creatures have no skin rating: only worn pieces count.
    const float u = float(skillOf(wearer, kUnarmored));
    const float unarmored = wearer.creature ? 0.0f : db.gameFloat("fUnarmoredBase1", 0.1f) * u * db.gameFloat("fUnarmoredBase2", 0.065f) * u;
    float total = 0;
    for (int s = 0; s < kSlots; ++s) total += kSlotWeight[s] * (covered[s] ? slot[s] : unarmored);
    return total;
}

float swingFatigueCost(const Stats& /*attacker*/, const esm::BaseObject* weapon, float swing) {
    const float weight = weapon && weapon->item ? weapon->item->weight : 0.0f;
    // The weight's share grows with how far the blow was drawn back.
    return kSwingBase + kSwingPerWeight * weight * clamp01(swing);
}

float jumpFatigueCost(const Stats& s) {
    return std::max(kJumpMin, kJumpBase - kJumpPerAcrobatics * float(skillOf(s, kAcrobatics)));
}

// A quick step out of the way: 16 for who never ran, 8 for a master of Athletics.
float dodgeFatigueCost(const Stats& s) { return std::max(8.f, 16.f - 0.08f * float(skillOf(s, kAthletics))); }

float fatigueRegenPerSecond(const Stats& s) {
    return kRegenBase + kRegenPerEndurance * float(s.attributes[character::Endurance]);
}

float runSpeed(const esm::WorldDatabase& db, int32_t speed, int32_t athletics) {
    const float lo = db.gameFloat("fMinWalkSpeed", 100.0f), hi = db.gameFloat("fMaxWalkSpeed", 200.0f);
    const float walk = lo + 0.01f * float(speed) * (hi - lo);
    return walk * (db.gameFloat("fBaseRunMultiplier", 1.75f) + 0.01f * float(athletics) * db.gameFloat("fAthleticsRunBonus", 1.0f));
}

float flySpeed(const esm::WorldDatabase& db, int32_t speed) {
    const float lo = db.gameFloat("fMinFlySpeed", 5.0f), hi = db.gameFloat("fMaxFlySpeed", 300.0f);
    return lo + 0.01f * float(speed) * (hi - lo);
}

float fallDamage(const esm::WorldDatabase& db, float distance, int32_t acrobatics) {
    const float over = distance - db.gameFloat("fFallDamageDistanceMin", 400.0f);
    if (over <= 0) return 0;
    const float raw = db.gameFloat("fFallDistanceBase", 0.0f) + db.gameFloat("fFallDistanceMult", 0.07f) * over;
    const float spared = float(std::clamp(100 - acrobatics, 0, 100));
    return raw * (db.gameFloat("fFallAcroBase", 0.25f) + db.gameFloat("fFallAcroMult", 0.01f) * spared);
}

float skillUseValue(const esm::WorldDatabase& db, int32_t skill, int32_t use) {
    if (!validSkill(skill) || use < 0 || use > 3) return 0;
    const std::vector<esm::SkillData>& skills = db.skills();
    if (size_t(skill) >= skills.size() || skills[size_t(skill)].index != skill) return 0;
    return skills[size_t(skill)].useValues[use];
}

float skillProgressNeeded(const esm::WorldDatabase& db, const character::Character& pc, int32_t skill) {
    if (!validSkill(skill)) return 0;
    float mult = db.gameFloat("fMiscSkillBonus", 1.25f);
    const bool major = std::find(pc.majorSkills.begin(), pc.majorSkills.end(), skill) != pc.majorSkills.end();
    const bool minor = std::find(pc.minorSkills.begin(), pc.minorSkills.end(), skill) != pc.minorSkills.end();
    if (major) mult = db.gameFloat("fMajorSkillBonus", 0.75f);
    else if (minor) mult = db.gameFloat("fMinorSkillBonus", 1.0f);
    if (const esm::ClassData* k = db.findClass(pc.classId)) {
        const std::vector<esm::SkillData>& skills = db.skills();
        if (size_t(skill) < skills.size() && skills[size_t(skill)].index == skill && skills[size_t(skill)].specialization == k->specialization)
            mult *= db.gameFloat("fSpecialSkillBonus", 0.8f);
    }
    return float(pc.skills[skill] + 1) * mult;
}

bool useSkill(character::Character& pc, int32_t skill, float amount, const esm::WorldDatabase& db) {
    if (!validSkill(skill) || amount <= 0 || pc.skills[skill] >= 100) return false;
    pc.skillProgress[skill] += amount;
    const float needed = skillProgressNeeded(db, pc, skill);
    if (pc.skillProgress[skill] < needed) return false;
    pc.skillProgress[skill] = 0;  // one point per call at most; the surplus is dropped (I)
    ++pc.skills[skill];
    if (const esm::SkillData* sk = size_t(skill) < db.skills().size() ? &db.skills()[size_t(skill)] : nullptr; sk && sk->attribute >= 0 && sk->attribute < character::AttributeCount)
        ++pc.attributeIncreases[sk->attribute];
    pc.levelProgress += social::levelProgressFor(pc, skill);
    return true;
}

}  // namespace ash::combat
