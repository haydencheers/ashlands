#include "ash/character/Character.h"

#include <algorithm>

#include "ash/esm/WorldDatabase.h"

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

}  // namespace ash::character
