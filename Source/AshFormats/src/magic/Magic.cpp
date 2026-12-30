#include "ash/magic/Magic.h"

#include <algorithm>
#include <cmath>

namespace ash::magic {

namespace {
const char* const kNames[kEffectCount] = {
    "Water Breathing", "Swift Swim", "Water Walking", "Shield", "Fire Shield",
    "Lightning Shield", "Frost Shield", "Burden", "Feather", "Jump",
    "Levitate", "Slow Fall", "Lock", "Open", "Fire Damage",
    "Shock Damage", "Frost Damage", "Drain Attribute", "Drain Health", "Drain Magicka",
    "Drain Fatigue", "Drain Skill", "Damage Attribute", "Damage Health", "Damage Magicka",
    "Damage Fatigue", "Damage Skill", "Poison", "Weakness to Fire", "Weakness to Frost",
    "Weakness to Shock", "Weakness to Magicka", "Weakness to Common Disease", "Weakness to Blight Disease", "Weakness to Corprus Disease",
    "Weakness to Poison", "Weakness to Normal Weapons", "Disintegrate Weapon", "Disintegrate Armor", "Invisibility",
    "Chameleon", "Light", "Sanctuary", "Night Eye", "Charm",
    "Paralyze", "Silence", "Blind", "Sound", "Calm Humanoid",
    "Calm Creature", "Frenzy Humanoid", "Frenzy Creature", "Demoralize Humanoid", "Demoralize Creature",
    "Rally Humanoid", "Rally Creature", "Dispel", "Soultrap", "Telekinesis",
    "Mark", "Recall", "Divine Intervention", "Almsivi Intervention", "Detect Animal",
    "Detect Enchantment", "Detect Key", "Spell Absorption", "Reflect", "Cure Common Disease",
    "Cure Blight Disease", "Cure Corprus Disease", "Cure Poison", "Cure Paralyzation", "Restore Attribute",
    "Restore Health", "Restore Magicka", "Restore Fatigue", "Restore Skill", "Fortify Attribute",
    "Fortify Health", "Fortify Magicka", "Fortify Fatigue", "Fortify Skill", "Fortify Maximum Magicka",
    "Absorb Attribute", "Absorb Health", "Absorb Magicka", "Absorb Fatigue", "Absorb Skill",
    "Resist Fire", "Resist Frost", "Resist Shock", "Resist Magicka", "Resist Common Disease",
    "Resist Blight Disease", "Resist Corprus Disease", "Resist Poison", "Resist Normal Weapons", "Resist Paralysis",
    "Remove Curse", "Turn Undead", "Summon Scamp", "Summon Clannfear", "Summon Daedroth",
    "Summon Dremora", "Summon Ancestral Ghost", "Summon Skeletal Minion", "Summon Bonewalker", "Summon Greater Bonewalker",
    "Summon Bonelord", "Summon Winged Twilight", "Summon Hunger", "Summon Golden Saint", "Summon Flame Atronach",
    "Summon Frost Atronach", "Summon Storm Atronach", "Fortify Attack", "Command Creature", "Command Humanoid",
    "Bound Dagger", "Bound Longsword", "Bound Mace", "Bound Battle Axe", "Bound Spear",
    "Bound Longbow", "Extra Spell", "Bound Cuirass", "Bound Helm", "Bound Boots",
    "Bound Shield", "Bound Gloves", "Corprus", "Vampirism", "Summon Centurion Sphere",
    "Sun Damage", "Stunted Magicka", "Summon Fabricant", "Call Wolf", "Call Bear",
    "Summon Bonewolf", "Summon Creature", "Summon Creature"};

bool usesAttribute(int e) {
    return e == fx::DrainAttribute || e == fx::DamageAttribute || e == fx::RestoreAttribute || e == fx::FortifyAttribute ||
           e == fx::AbsorbAttribute;
}
bool usesSkill(int e) {
    return e == fx::DrainSkill || e == fx::DamageSkill || e == fx::RestoreSkill || e == fx::FortifySkill ||
           e == fx::AbsorbSkill;
}
}  // namespace

const char* effectName(int effect) { return effect >= 0 && effect < kEffectCount ? kNames[effect] : ""; }

bool harmful(int e) {
    return e == fx::Burden || (e >= fx::FireDamage && e <= 38) || (e >= fx::Paralyze && e <= 48) || e == 58 ||
           (e >= fx::AbsorbAttribute && e <= fx::AbsorbSkill) || e == 135;
}

bool instant(int e) {
    return e == fx::Lock || e == fx::Open || e == fx::Dispel || (e >= fx::Mark && e <= fx::AlmsiviIntervention) ||
           (e >= fx::CureCommon && e <= fx::CureParalyze) || e == 100;
}

bool reflectable(const esm::MagicEffectData& effect) { return (effect.flags & 0x600) != 0; }

bool isCorprus(const esm::SpellData& spell) {
    return std::any_of(spell.effects.begin(), spell.effects.end(), [](const esm::MagicEffect& e) { return e.effect == fx::Corprus; });
}

float corprusGrowth(int days, float resistance) { return 1.f + float(std::max(0, days)) * std::clamp(1.f - resistance / 100.f, 0.f, 2.f); }

std::string describe(const esm::MagicEffect& e) {
    std::string out = effectName(e.effect);
    if (usesAttribute(e.effect) && e.attribute >= 0) out += std::string(" (") + character::attributeName(e.attribute) + ")";
    if (usesSkill(e.effect) && e.skill >= 0) out += std::string(" (") + character::skillName(e.skill) + ")";
    if (e.magnitudeMax > 0 && !instant(e.effect)) {
        out += " " + std::to_string(e.magnitudeMin);
        if (e.magnitudeMax != e.magnitudeMin) out += "-" + std::to_string(e.magnitudeMax);
    }
    if (e.duration > 1 && !instant(e.effect)) out += " for " + std::to_string(e.duration) + " s";
    out += e.range == kRangeSelf ? "" : e.range == kRangeTouch ? " on touch" : " on target";
    return out;
}

int32_t schoolSkill(int32_t school) {
    static const int32_t skills[6] = {11, 13, 10, 12, 14, 15};
    return school >= 0 && school < 6 ? skills[school] : 11;
}

int32_t schoolOf(const esm::WorldDatabase& db, const std::vector<esm::MagicEffect>& effects) {
    if (effects.empty() || effects[0].effect < 0 || size_t(effects[0].effect) >= db.magicEffects().size()) return 0;
    return db.magicEffects()[size_t(effects[0].effect)].school;
}

int32_t baseCost(const esm::WorldDatabase& db, const esm::SpellData& spell) {
    if (spell.cost > 0 && !(spell.flags & 0x1)) return spell.cost;
    float cost = 0;
    for (const esm::MagicEffect& e : spell.effects) {
        if (e.effect < 0 || size_t(e.effect) >= db.magicEffects().size()) continue;
        const float base = db.magicEffects()[size_t(e.effect)].baseCost;
        float x = base * (float(e.magnitudeMin + e.magnitudeMax) * float(std::max(1, int32_t(e.duration))) + float(e.area)) / 40.f;
        if (e.range == kRangeTarget) x *= 1.5f;
        cost += x;
    }
    return std::max(1, int32_t(std::lround(cost)));
}

int32_t castCost(const esm::WorldDatabase& db, const esm::SpellData& spell, int32_t skill) {
    if (spell.type != kSpell) return 0;  // powers are free, once a day
    const float scale = 1.25f - 0.005f * float(std::clamp(skill, 0, 100));
    return std::max(1, int32_t(std::lround(float(baseCost(db, spell)) * scale)));
}

void Effects::add(std::string_view source, const std::vector<esm::MagicEffect>& effects, int32_t range, const Roll& roll,
                  bool constant, bool resisted) {
    const std::string id = esm::toLowerAscii(source);
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const Active& a) {
                                  if (a.source != id) return false;
                                  for (const esm::MagicEffect& e : effects)
                                      if (e.range == range && e.effect == a.effect) return true;
                                  return false;
                              }),
               list.end());
    // Resistances as they stood before this arrival.
    const float general = total(fx::WeaknessMagicka) - total(fx::ResistMagicka);
    const float fire = total(fx::WeaknessFire) - total(fx::ResistFire) - total(fx::FireShield);
    const float frost = total(fx::WeaknessFrost) - total(fx::ResistFrost) - total(fx::FrostShield);
    const float shock = total(fx::WeaknessShock) - total(fx::ResistShock) - total(fx::LightningShield);
    const float venom = total(fx::WeaknessPoison) - total(fx::ResistPoison);
    const float stiff = -total(fx::ResistParalysis);
    for (const esm::MagicEffect& e : effects) {
        if (e.range != range || e.effect < 0 || e.effect >= kEffectCount) continue;
        Active a;
        a.effect = e.effect;
        a.arg = usesAttribute(e.effect) ? e.attribute : usesSkill(e.effect) ? e.skill : -1;
        const int32_t lo = std::min(e.magnitudeMin, e.magnitudeMax), hi = std::max(e.magnitudeMin, e.magnitudeMax);
        a.magnitude = float(lo + std::min(hi - lo, int32_t(roll() * float(hi - lo + 1))));
        if (a.magnitude <= 0) a.magnitude = 1;  // effects without a magnitude (Water Walking) still count
        if (resisted && harmful(e.effect)) {
            // Fire, frost, shock and poison have resistances of their own; the general one is for everything else.
            const float more = e.effect == fx::FireDamage ? fire : e.effect == fx::FrostDamage ? frost
                             : e.effect == fx::ShockDamage ? shock : e.effect == fx::Poison ? venom
                             : e.effect == fx::Paralyze ? general + stiff : general;
            a.magnitude *= std::max(0.f, 1.f + more / 100.f);
            if (a.magnitude <= 0) continue;
        }
        a.constant = constant;
        a.remaining = instant(e.effect) ? 0.f : float(std::max(1, e.duration));
        a.source = id;
        // Damage to attributes and skills outlasts the effect.
        if (a.effect == fx::CurePoison) removeEffect(fx::Poison);
        else if (a.effect == fx::CureParalyze) removeEffect(fx::Paralyze);
        else list.push_back(a);
    }
}

Pulse Effects::tick(float seconds) {
    Pulse p;
    for (Active& a : list) {
        const float step = a.constant ? seconds : std::min(seconds, std::max(0.f, a.remaining));
        const float x = a.magnitude * step;
        switch (a.effect) {
            case fx::FireDamage: case fx::ShockDamage: case fx::FrostDamage: case fx::DamageHealth: case fx::Poison:
                p.health -= x; break;
            case fx::DamageMagicka: p.magicka -= x; break;
            case fx::DamageFatigue: p.fatigue -= x; break;
            case fx::RestoreHealth: p.health += x; break;
            case fx::RestoreMagicka: p.magicka += x; break;
            case fx::RestoreFatigue: p.fatigue += x; break;
            case fx::AbsorbHealth: p.health -= x; p.healthToCaster += x; break;
            case fx::AbsorbMagicka: p.magicka -= x; p.magickaToCaster += x; break;
            case fx::AbsorbFatigue: p.fatigue -= x; p.fatigueToCaster += x; break;
            case fx::DamageAttribute:
                if (a.arg >= 0 && a.arg < character::AttributeCount) damagedAttribute[a.arg] += x;
                break;
            case fx::DamageSkill:
                if (a.arg >= 0 && a.arg < character::kSkillCount) damagedSkill[a.arg] += x;
                break;
            case fx::RestoreAttribute:
                if (a.arg >= 0 && a.arg < character::AttributeCount) damagedAttribute[a.arg] = std::max(0.f, damagedAttribute[a.arg] - x);
                break;
            case fx::RestoreSkill:
                if (a.arg >= 0 && a.arg < character::kSkillCount) damagedSkill[a.arg] = std::max(0.f, damagedSkill[a.arg] - x);
                break;
            default: break;
        }
        if (!a.constant) a.remaining -= seconds;
    }
    list.erase(std::remove_if(list.begin(), list.end(), [](const Active& a) { return !a.constant && a.remaining <= 0.f; }),
               list.end());
    return p;
}

float Effects::secondsUntil(float health, float maxHealth, float heals, float least, float seconds) const {
    Effects copy = *this;
    constexpr float kStep = 1.f;
    for (float t = 0; t < seconds; t += kStep) {
        bool more = false;  // nothing left that harms: the rest is healing
        for (const Active& a : copy.list)
            more = more || a.effect == fx::FireDamage || a.effect == fx::ShockDamage || a.effect == fx::FrostDamage || a.effect == fx::DamageHealth || a.effect == fx::Poison || a.effect == fx::AbsorbHealth;
        if (!more) return seconds;
        const float dt = std::min(kStep, seconds - t);
        health = std::min(maxHealth, health + copy.tick(dt).health + heals * dt);
        if (health < least) return t;
    }
    return seconds;
}

Modifiers Effects::modifiers() const {
    Modifiers m;
    for (int i = 0; i < character::AttributeCount; ++i) m.attributes[i] = -damagedAttribute[i];
    for (int i = 0; i < character::kSkillCount; ++i) m.skills[i] = -damagedSkill[i];
    for (const Active& a : list) {
        const bool attr = a.arg >= 0 && a.arg < character::AttributeCount;
        const bool skill = a.arg >= 0 && a.arg < character::kSkillCount;
        switch (a.effect) {
            case fx::FortifyAttribute: if (attr) m.attributes[a.arg] += a.magnitude; break;
            case fx::DrainAttribute: case fx::AbsorbAttribute: if (attr) m.attributes[a.arg] -= a.magnitude; break;
            case fx::FortifySkill: if (skill) m.skills[a.arg] += a.magnitude; break;
            case fx::DrainSkill: case fx::AbsorbSkill: if (skill) m.skills[a.arg] -= a.magnitude; break;
            case fx::FortifyHealth: m.health += a.magnitude; break;
            case fx::DrainHealth: m.health -= a.magnitude; break;
            case fx::FortifyMagicka: m.magicka += a.magnitude; break;
            case fx::DrainMagicka: m.magicka -= a.magnitude; break;
            case fx::FortifyFatigue: m.fatigue += a.magnitude; break;
            case fx::DrainFatigue: m.fatigue -= a.magnitude; break;
            default: break;
        }
    }
    return m;
}

float Effects::total(int effect, int arg) const {
    float sum = 0;
    for (const Active& a : list)
        if (a.effect == effect && (arg < 0 || a.arg == arg)) sum += a.magnitude;
    return sum;
}

bool Effects::hasSource(std::string_view source) const {
    const std::string id = esm::toLowerAscii(source);
    for (const Active& a : list)
        if (a.source == id) return true;
    return false;
}

void Effects::removeSource(std::string_view source) {
    const std::string id = esm::toLowerAscii(source);
    list.erase(std::remove_if(list.begin(), list.end(), [&](const Active& a) { return a.source == id; }), list.end());
}

void Effects::removeEffect(int effect) {
    list.erase(std::remove_if(list.begin(), list.end(), [&](const Active& a) { return a.effect == effect; }), list.end());
}

}  // namespace ash::magic
