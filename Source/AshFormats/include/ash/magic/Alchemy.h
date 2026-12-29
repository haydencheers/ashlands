// Making potions. The rules are our own (I, Remastered): no failure roll. Ingredients that share an effect (two or
// more of them) give a potion with it; skill, attributes and the apparatus set how strong it is and how long it lasts.
#pragma once

#include "ash/Export.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "ash/esm/WorldRecords.h"

namespace ash::magic {

struct Alchemist {
    int32_t skill = 0, intelligence = 0, luck = 0;
    // Apparatus quality; 0 = not carried. A mortar is needed.
    float mortar = 0, alembic = 0, calcinator = 0, retort = 0;
};

// The effects the ingredients share, in the order first met. Magnitude and duration are filled in.
ASH_API std::vector<esm::MagicEffect> brew(const std::vector<const esm::IngredientData*>& ingredients, const Alchemist& who,
                                           const std::function<float(int32_t effect)>& baseCost);
// How many of an ingredient's four effects a brewer can name: one more every fifteen points of skill.
ASH_API int32_t knownEffects(int32_t skill);

// A made potion is its own record: the id spells out its effects, so equal potions stack and nothing else is saved.
constexpr std::string_view kPotionPrefix = "ash_potion:";
// name: what its maker calls it, or nothing (makersName in Making.h reads it back).
ASH_API std::string potionId(const std::vector<esm::MagicEffect>& effects, std::string_view name = {});
ASH_API bool potionEffects(std::string_view id, std::vector<esm::MagicEffect>& out);

}  // namespace ash::magic
