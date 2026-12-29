#include "ash/character/Character.h"

#include <algorithm>

#include <cmath>

#include "ash/esm/WorldDatabase.h"
#include "ash/magic/Magic.h"

namespace ash::character {

namespace {

const char* const kAttributeNames[AttributeCount] = {
    "Strength", "Intelligence", "Willpower", "Agility", "Speed", "Endurance", "Personality", "Luck"};

// SKIL INDX order; the names equal the GMST sSkill* strings in Morrowind.esm (V, character_masters_skills).
const char* const kSkillNames[kSkillCount] = {
    "Block", "Armorer", "Medium Armor", "Heavy Armor", "Blunt Weapon", "Long Blade", "Axe", "Spear",
    "Athletics", "Enchant", "Destruction", "Alteration", "Illusion", "Conjuration", "Mysticism",
    "Restoration", "Alchemy", "Unarmored", "Security", "Sneak", "Acrobatics", "Light Armor",
    "Short Blade", "Marksman", "Mercantile", "Speechcraft", "Hand-to-hand"};

const char* const kSpecializationNames[3] = {"Combat", "Magic", "Stealth"};

constexpr int32_t kSkillBase = 5, kSkillMinor = 15, kSkillMajor = 30, kSkillSpecializationBonus = 5;
constexpr int32_t kFavouredAttributeBonus = 10;

bool validSkill(int32_t s) { return s >= 0 && s < kSkillCount; }
bool validAttribute(int32_t a) { return a >= 0 && a < AttributeCount; }

void addSpell(Character& c, const std::string& id) {
    std::string key = esm::toLowerAscii(id);
    if (key.empty() || std::find(c.spells.begin(), c.spells.end(), key) != c.spells.end()) return;
    c.spells.push_back(std::move(key));
}

template <typename T>
void sortByName(std::vector<const T*>& v) {
    std::sort(v.begin(), v.end(), [](const T* a, const T* b) {
        return a->name != b->name ? a->name < b->name : esm::toLowerAscii(a->id) < esm::toLowerAscii(b->id);
    });
}

}  // namespace

const char* attributeName(int32_t a) { return validAttribute(a) ? kAttributeNames[a] : ""; }
const char* skillName(int32_t s) { return validSkill(s) ? kSkillNames[s] : ""; }
const char* specializationName(int32_t s) { return s >= 0 && s < 3 ? kSpecializationNames[s] : ""; }

float magickaMultiplier(const esm::WorldDatabase& db, const Character& c) {
    float mult = db.gameFloat("fPCbaseMagickaMult", 1.0f);
    for (const std::string& id : c.spells) {
        const esm::SpellData* sp = db.findSpell(id);
        if (!sp || sp->type != 1) continue;  // abilities only (I)
        for (const esm::MagicEffect& e : sp->effects)
            if (e.effect == kEffectFortifyMaximumMagicka) mult += float(e.magnitudeMin) / 10.0f;
    }
    return mult;
}

void recompute(const esm::WorldDatabase& db, Character& c) {
    const int32_t* a = c.attributes;
    c.health = (a[Strength] + a[Endurance]) / 2;
    if (c.levelHealth >= 0) c.health += int32_t(c.levelHealth);
    else if (c.level > 1) c.health += int32_t(float(c.level - 1) * db.gameFloat("fLevelUpHealthEndMult", 0.1f) * float(a[Endurance]));
    c.fatigue = a[Strength] + a[Willpower] + a[Agility] + a[Endurance];
    c.magicka = int32_t(float(a[Intelligence]) * magickaMultiplier(db, c));
}

bool parseCustomClass(std::string_view id, esm::ClassData& out) {
    constexpr std::string_view kPrefix = "custom:";
    if (id.substr(0, kPrefix.size()) != kPrefix) return false;
    std::vector<int32_t> v;
    int32_t n = 0;
    bool any = false;
    for (char ch : id.substr(kPrefix.size())) {
        if (ch >= '0' && ch <= '9') {
            n = n * 10 + (ch - '0');
            any = true;
        } else if (any) {
            v.push_back(n);
            n = 0;
            any = false;
        }
    }
    if (any) v.push_back(n);
    if (v.size() != 13) return false;
    out = esm::ClassData();
    out.id = std::string(id);
    out.name = "Custom";
    out.specialization = v[0];
    out.attributes[0] = v[1];
    out.attributes[1] = v[2];
    for (int i = 0; i < 5; ++i) {
        out.skills[i * 2 + 1] = v[3 + i];  // major
        out.skills[i * 2] = v[8 + i];      // minor
    }
    return true;
}

Character makeCharacter(const esm::WorldDatabase& db, std::string_view name, std::string_view race, bool female,
                        std::string_view classId, std::string_view birthsign) {
    Character c;
    c.name = std::string(name);
    c.female = female;
    for (int32_t& s : c.skills) s = kSkillBase;

    if (const esm::RaceData* r = db.findRace(race)) {
        c.race = esm::toLowerAscii(r->id);
        for (int32_t i = 0; i < AttributeCount; ++i) c.attributes[i] = r->attributes[i][female ? 1 : 0];
        for (const std::string& s : r->spells) addSpell(c, s);
    }
    // A class of the player's own is written into its id: "custom:spec,attr,attr," then five major and five minor skills.
    esm::ClassData own;
    const esm::ClassData* k = db.findClass(classId);
    if (parseCustomClass(classId, own)) k = &own;
    if (k) {
        c.classId = esm::toLowerAscii(k->id);
        for (int32_t a : k->attributes)
            if (validAttribute(a)) c.attributes[a] += kFavouredAttributeBonus;
        c.majorSkills = k->majorSkills();
        c.minorSkills = k->minorSkills();
        for (int32_t s : c.minorSkills)
            if (validSkill(s)) c.skills[s] = kSkillMinor;
        for (int32_t s : c.majorSkills)
            if (validSkill(s)) c.skills[s] = kSkillMajor;
        const std::vector<esm::SkillData>& skills = db.skills();
        for (int32_t s = 0; s < kSkillCount && size_t(s) < skills.size(); ++s)
            if (skills[size_t(s)].index == s && skills[size_t(s)].specialization == k->specialization)
                c.skills[s] += kSkillSpecializationBonus;
    }
    if (const esm::RaceData* r = db.findRace(race))
        for (const auto& [skill, bonus] : r->skillBonuses)
            if (validSkill(skill)) c.skills[skill] += bonus;
    if (const esm::BirthsignData* b = db.findBirthsign(birthsign)) {
        c.birthsign = esm::toLowerAscii(b->id);
        for (const std::string& s : b->spells) addSpell(c, s);
    }
    recompute(db, c);
    return c;
}

std::vector<const esm::RaceData*> playableRaces(const esm::WorldDatabase& db) {
    std::vector<const esm::RaceData*> v;
    for (const auto& [id, r] : db.races())
        if (r.flags & esm::kRacePlayable) v.push_back(&r);
    sortByName(v);
    return v;
}

std::vector<const esm::ClassData*> playableClasses(const esm::WorldDatabase& db) {
    std::vector<const esm::ClassData*> v;
    for (const auto& [id, k] : db.classes())
        if (k.playable & 1u) v.push_back(&k);
    sortByName(v);
    return v;
}

std::vector<const esm::BirthsignData*> birthsigns(const esm::WorldDatabase& db) {
    std::vector<const esm::BirthsignData*> v;
    for (const auto& [id, b] : db.birthsigns()) v.push_back(&b);
    sortByName(v);
    return v;
}

std::vector<std::string> looks(const esm::WorldDatabase& db, std::string_view race, bool female, int32_t part) {
    std::vector<std::string> v;
    const std::string of = esm::toLowerAscii(std::string(race));
    for (const auto& [key, b] : db.baseObjects()) {
        if (!b.body || b.body->type != 0 || b.body->vampire || b.body->part != part) continue;
        if (((b.body->flags & 1) != 0) != female || (b.body->flags & 2)) continue;
        if (esm::toLowerAscii(b.body->race) != of) continue;
        const std::string id = esm::toLowerAscii(b.id);
        if (id.size() > 4 && id.compare(id.size() - 4, 4, ".1st") == 0) continue;  // hands seen by oneself
        v.push_back(id);
    }
    std::sort(v.begin(), v.end());
    return v;
}

std::vector<std::string> startingSpells(const esm::WorldDatabase& db, const Character& c) {
    std::vector<std::string> v;
    const float least = db.gameFloat("fAutoPCSpellChance", 50.f);
    const size_t most = size_t(std::max(0, db.gameInt("iAutoPCSpellMax", 100)));
    const int32_t aimed = db.gameInt("iAutoSpellAttSkillMin", 70);
    for (const auto& [key, sp] : db.spells()) {
        if (sp.type != magic::kSpell || !(sp.flags & 0x2u)) continue;
        const int32_t skill = c.skills[magic::schoolSkill(magic::schoolOf(db, sp.effects))];
        const int32_t cost = magic::baseCost(db, sp);
        const float chance = 2.f * float(skill) + float(c.attributes[Willpower]) / 5.f + float(c.attributes[Luck]) / 10.f - float(cost);
        if (cost > c.magicka || chance < least) continue;
        // Those for one attribute or skill are only for the skilled.
        if (skill < aimed && std::any_of(sp.effects.begin(), sp.effects.end(), [](const esm::MagicEffect& e) { return e.attribute >= 0 || e.skill >= 0; })) continue;
        const std::string id = esm::toLowerAscii(sp.id);
        if (std::find(c.spells.begin(), c.spells.end(), id) == c.spells.end()) v.push_back(id);
    }
    std::sort(v.begin(), v.end());
    if (v.size() > most) v.resize(most);
    return v;
}

std::string classForAnswers(const esm::WorldDatabase& db, int32_t combat, int32_t magic, int32_t stealth) {
    const int32_t given[3] = {combat, magic, stealth};
    static const char* const plain[3] = {"warrior", "mage", "thief"};
    for (int i = 0; i < 3; ++i)
        if (given[i] >= 7 && db.findClass(plain[i])) return plain[i];
    const float all = float(std::max(1, combat + magic + stealth));
    std::string best;
    float nearest = 1e9f;
    for (const esm::ClassData* k : playableClasses(db)) {
        // A major skill counts twice, a minor once, the specialization as much as two major ones.
        float mix[3] = {};
        const auto count = [&](int32_t s, float weight) {
            if (validSkill(s) && size_t(s) < db.skills().size())
                if (const int32_t of = db.skills()[size_t(s)].specialization; of >= 0 && of < 3) mix[of] += weight;
        };
        for (int32_t s : k->majorSkills()) count(s, 2.f);
        for (int32_t s : k->minorSkills()) count(s, 1.f);
        if (k->specialization >= 0 && k->specialization < 3) mix[k->specialization] += 4.f;
        const float sum = std::max(1.f, mix[0] + mix[1] + mix[2]);
        float off = 0.f;
        for (int i = 0; i < 3; ++i) off += (mix[i] / sum - float(given[i]) / all) * (mix[i] / sum - float(given[i]) / all);
        if (off < nearest - 1e-6f) {
            nearest = off;
            best = esm::toLowerAscii(k->id);
        }
    }
    return best;
}

}  // namespace ash::character
