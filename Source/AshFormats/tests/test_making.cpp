#include "ash/magic/Making.h"
#include "test.h"

using namespace ash;

TEST(making_ids_round_trip) {
    esm::MagicEffect e;
    e.effect = 14;
    e.range = 2;
    e.duration = 3;
    e.magnitudeMin = e.magnitudeMax = 10;
    std::vector<esm::MagicEffect> out;
    CHECK(magic::spellEffects(magic::spellId({e}), out));
    CHECK_EQ(out.size(), size_t(1));
    CHECK_EQ(out[0].range, 2);
    CHECK_EQ(out[0].magnitudeMax, 10);

    esm::EnchantmentData en;
    en.type = 1;
    en.cost = 7;
    en.charge = 120;
    en.effects = {e};
    std::string base;
    esm::EnchantmentData back;
    CHECK(magic::enchantedParts(magic::enchantedId("iron dagger", en), base, back));
    CHECK(base == "iron dagger");
    CHECK_EQ(back.charge, 120);
    CHECK_EQ(int(back.effects[0].effect), 14);
    CHECK(!magic::enchantedParts("ash_ench:rubbish", base, back));
    CHECK(!magic::spellEffects("fireball", out));
}
