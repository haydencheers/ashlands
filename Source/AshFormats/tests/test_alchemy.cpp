#include "test.h"

#include "ash/magic/Alchemy.h"

using namespace ash;

namespace {
esm::IngredientData ingredient(int a, int b) {
    esm::IngredientData d;
    d.effects[0] = a;
    d.effects[1] = b;
    return d;
}
}  // namespace

TEST(alchemy_shared_effects) {
    const esm::IngredientData a = ingredient(75, 14), b = ingredient(75, 45), c = ingredient(45, 2);
    magic::Alchemist who;
    who.skill = 30;
    who.intelligence = 50;
    who.luck = 50;
    who.mortar = 1.f;
    const auto cost = [](int32_t) { return 4.f; };
    CHECK(magic::brew({&a}, who, cost).empty());
    const auto two = magic::brew({&a, &b}, who, cost);
    CHECK(two.size() == 1 && two[0].effect == 75 && two[0].magnitudeMin == 8 && two[0].duration == 30);
    CHECK(magic::brew({&a, &b, &c}, who, cost).size() == 2);
    who.mortar = 0.f;
    CHECK(magic::brew({&a, &b}, who, cost).empty());
    CHECK(magic::knownEffects(5) == 0 && magic::knownEffects(31) == 2 && magic::knownEffects(100) == 4);
}

TEST(alchemy_potion_ids) {
    esm::MagicEffect e;
    e.effect = 79;
    e.attribute = 3;
    e.duration = 40;
    e.magnitudeMin = e.magnitudeMax = 12;
    const std::string id = magic::potionId({e, e});
    std::vector<esm::MagicEffect> back;
    CHECK(magic::potionEffects(id, back));
    CHECK(back.size() == 2 && back[1].effect == 79 && back[1].attribute == 3 && back[1].skill == -1 && back[1].duration == 40);
    CHECK(!magic::potionEffects("p_restore_health_s", back));
    CHECK(!magic::potionEffects("ash_potion:1,2", back));
}
