#include "ash/items/Weight.h"

#include <algorithm>

namespace ash::items {

float weightOf(const esm::BaseObject& item) { return item.item ? item.item->weight : item.light ? item.light->weight : 0.f; }

bool floats(const esm::BaseObject& item, float litres) {
    using esm::BaseType;
    if (item.type == BaseType::Lockpick || item.type == BaseType::Probe || item.type == BaseType::RepairItem) return false;
    // Bows, staves and arrows are of wood; everything else one fights with is of metal or bone.
    if (item.type == BaseType::Weapon && item.weapon) {
        const int t = item.weapon->type;
        return t == 5 || t == 9 || t == 12;
    }
    if (item.type == BaseType::Armor) return weightOf(item) < 4.f;
    // A pound the unit, and a thing fills about two fifths of the box about it.
    return weightOf(item) * 0.45f < litres * 0.4f;
}

float liftsUpTo(int32_t strength) { return 10.f + 0.6f * float(std::max(0, strength)); }

float throwSpeed(int32_t strength, float weight) {
    return (650.f + 5.f * float(std::clamp(strength, 0, 100))) / (1.f + std::max(0.f, weight) / 18.f);
}

float fallReach(float weight, float speed) { return std::clamp(250.f + 35.f * weight + 0.7f * speed, 300.f, 1800.f); }

}  // namespace ash::items
