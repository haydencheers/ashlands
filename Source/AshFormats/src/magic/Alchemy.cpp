#include "ash/magic/Alchemy.h"
#include "ash/magic/Making.h"
#include "ash/magic/Magic.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace ash::magic {

std::vector<esm::MagicEffect> brew(const std::vector<const esm::IngredientData*>& ingredients, const Alchemist& who,
                                   const std::function<float(int32_t)>& baseCost) {
    struct Seen {
        int32_t effect, skill, attribute, count;
    };
    std::vector<Seen> seen;
    for (const esm::IngredientData* in : ingredients) {
        if (!in) continue;
        std::vector<Seen> mine;  // an ingredient counts once for each effect
        for (int i = 0; i < 4; ++i) {
            // Only skill and attribute effects mean anything by the other two numbers (the data leaves 0 or -1).
            const int32_t fx = in->effects[i];
            const bool ofSkill = fx == 21 || fx == 26 || fx == 78 || fx == 83 || fx == 89;
            const bool ofAttribute = fx == 17 || fx == 22 || fx == 74 || fx == 79 || fx == 85;
            const Seen e{fx, ofSkill ? in->skills[i] : -1, ofAttribute ? in->attributes[i] : -1, 1};
            auto same = [&](const Seen& s) { return s.effect == e.effect && s.skill == e.skill && s.attribute == e.attribute; };
            if (e.effect >= 0 && std::none_of(mine.begin(), mine.end(), same)) mine.push_back(e);
        }
        for (const Seen& e : mine) {
            auto it = std::find_if(seen.begin(), seen.end(), [&](const Seen& s) {
                return s.effect == e.effect && s.skill == e.skill && s.attribute == e.attribute;
            });
            if (it == seen.end()) seen.push_back(e);
            else ++it->count;
        }
    }
    std::vector<esm::MagicEffect> out;
    if (who.mortar <= 0) return out;
    const float power = (who.skill + who.intelligence / 10.f + who.luck / 10.f) * who.mortar;
    for (const Seen& s : seen) {
        if (s.count < 2) continue;
        // Costly effects come out weaker.
        const float cost = std::max(0.1f, baseCost ? baseCost(s.effect) : 1.f);
        esm::MagicEffect e;
        e.effect = int16_t(s.effect);
        e.skill = int8_t(s.skill);
        e.attribute = int8_t(s.attribute);
        float magnitude = power * 0.4f / std::sqrt(cost) * (1.f + 0.25f * who.retort);
        if (harmful(s.effect)) magnitude /= 1.f + who.alembic;  // the alembic draws off what hurts
        const float duration = (10.f + power / 2.f) * (1.f + 0.25f * who.calcinator);
        e.magnitudeMin = e.magnitudeMax = std::clamp(int(std::lround(magnitude)), 1, 100);
        e.duration = std::clamp(int(std::lround(duration)), 1, 600);
        out.push_back(e);
    }
    return out;
}

int32_t knownEffects(int32_t skill) { return std::clamp(skill / 15, 0, 4); }

std::string potionId(const std::vector<esm::MagicEffect>& effects, std::string_view name) {
    std::string id(kPotionPrefix);
    for (const esm::MagicEffect& e : effects) {
        char part[96];
        std::snprintf(part, sizeof part, "%d,%d,%d,%d,%d;", int(e.effect), int(e.skill), int(e.attribute), int(e.duration),
                      int(e.magnitudeMin));
        id += part;
    }
    return id + nameSuffix(name);
}

bool potionEffects(std::string_view id, std::vector<esm::MagicEffect>& out) {
    out.clear();
    if (id.substr(0, kPotionPrefix.size()) != kPotionPrefix) return false;
    const std::string rest(id.substr(kPotionPrefix.size()));
    const char* p = rest.c_str();
    while (*p && *p != '~') {
        long v[5];
        for (int i = 0; i < 5; ++i) {
            char* end = nullptr;
            v[i] = std::strtol(p, &end, 10);
            if (end == p || *end != (i < 4 ? ',' : ';')) return false;
            p = end + 1;
        }
        esm::MagicEffect e;
        e.effect = int16_t(v[0]);
        e.skill = int8_t(v[1]);
        e.attribute = int8_t(v[2]);
        e.duration = int32_t(v[3]);
        e.magnitudeMin = e.magnitudeMax = int32_t(v[4]);
        out.push_back(e);
    }
    return !out.empty() && out.size() <= 16;
}

}  // namespace ash::magic
