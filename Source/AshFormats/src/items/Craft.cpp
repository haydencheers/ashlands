#include "ash/items/Craft.h"

#include <algorithm>
#include <cmath>

namespace ash::items {

int32_t mendChance(int32_t armorer, int32_t strength, int32_t luck, float fatigue) {
    const float skill = 35.f + float(armorer) + float(strength) / 10.f + float(luck) / 10.f;
    return std::clamp(int32_t(std::lround(skill * (0.75f + 0.25f * std::clamp(fatigue, 0.f, 1.f)))), 5, 100);
}

int32_t rechargeChance(int32_t enchant, int32_t intelligence, int32_t luck) {
    return std::clamp(int32_t(std::lround(30.f + float(enchant) + float(intelligence) / 10.f + float(luck) / 10.f)), 5, 100);
}

float securityPower(int32_t security, int32_t agility, int32_t luck) {
    return float(security) + float(agility) / 5.f + float(luck) / 10.f;
}

bool noticesTrap(float power, int32_t spellCost) { return power >= 15.f + float(spellCost); }

}  // namespace ash::items
