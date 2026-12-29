// Spells and enchanted items the player makes. Like brewed potions, each is its own record whose id spells out what it
// is, so nothing but the id is ever saved.
#pragma once

#include "ash/Export.h"
#include "ash/esm/WorldDatabase.h"

#include <string>
#include <string_view>
#include <vector>

namespace ash::magic {

constexpr std::string_view kSpellPrefix = "ash_spell:";
constexpr std::string_view kEnchantedPrefix = "ash_ench:";

// name: what its maker calls it, or nothing. It is kept in the id, letter by letter as numbers, since ids lose their capitals.
ASH_API std::string spellId(const std::vector<esm::MagicEffect>& effects, std::string_view name = {});
ASH_API bool spellEffects(std::string_view id, std::vector<esm::MagicEffect>& out);
// The name in a made spell's, potion's or enchanted thing's id; empty if it has none.
ASH_API std::string makersName(std::string_view id);
// The end of an id that says it: nothing for no name.
ASH_API std::string nameSuffix(std::string_view name);

// base: the item enchanted (lower case); the enchantment's type, cost, charge and effects follow it in the id.
ASH_API std::string enchantedId(std::string_view base, const esm::EnchantmentData& enchantment, std::string_view name = {});
ASH_API bool enchantedParts(std::string_view id, std::string& base, esm::EnchantmentData& enchantment);

// How much enchantment an item can hold: the record's figure is in tenths.
ASH_API int32_t enchantCapacity(const esm::ItemData& item);
// The points these effects take of it. A constant effect is priced as a hundred seconds.
ASH_API int32_t enchantCost(const esm::WorldDatabase& db, const esm::EnchantmentData& enchantment);
// The smallest soul that will power a constant effect.
constexpr int32_t kConstantSoul = 400;
// The largest soul a gem holds: three times its value.
ASH_API int32_t soulCapacity(const esm::ItemData& gem);

}  // namespace ash::magic
