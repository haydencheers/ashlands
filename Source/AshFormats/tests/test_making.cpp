#include "ash/items/Craft.h"
#include "ash/magic/Alchemy.h"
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
    {   // free numbers and a name with capitals, through an id that is lower-cased on its way
        esm::MagicEffect wide = e;
        wide.magnitudeMin = 3;
        wide.magnitudeMax = 77;
        wide.area = 12;
        const std::string id = esm::toLowerAscii(magic::spellId({wide, e}, "Fire & Ice | No. 1~"));
        std::vector<esm::MagicEffect> back;
        CHECK(magic::spellEffects(id, back) && back.size() == 2);
        CHECK(back[0].magnitudeMin == 3 && back[0].magnitudeMax == 77 && back[0].area == 12);
        CHECK(magic::makersName(id) == "Fire & Ice | No. 1~");
        CHECK(magic::makersName(magic::spellId({e})).empty());
        esm::EnchantmentData en;
        en.type = 0;
        en.cost = en.charge = 5;
        en.effects = {wide};
        const std::string thing = esm::toLowerAscii(magic::enchantedId("sc_paper plain", en, "My Scroll"));
        std::string base;
        esm::EnchantmentData read;
        CHECK(magic::enchantedParts(thing, base, read) && base == "sc_paper plain" && read.effects.size() == 1 && read.effects[0].magnitudeMax == 77);
        CHECK(magic::makersName(thing) == "My Scroll");
    }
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

TEST(potion_named_by_its_maker) {
    esm::MagicEffect e;
    e.effect = 75;
    e.duration = 5;
    e.magnitudeMin = e.magnitudeMax = 10;
    const std::string plain = magic::potionId({e}), named = esm::toLowerAscii(magic::potionId({e}, "Old Friend"));
    CHECK(plain != named);
    std::vector<esm::MagicEffect> back;
    CHECK(magic::potionEffects(named, back) && back.size() == 1 && back[0].magnitudeMax == 10);
    CHECK(magic::makersName(named) == "Old Friend");
    CHECK(magic::makersName(plain).empty());
}

TEST(craft_chances) {
    // spec/rules.md 14
    CHECK_EQ(items::mendChance(5, 50, 40, 1.f), 49);
    CHECK_EQ(items::mendChance(5, 50, 40, 0.f), 37);
    CHECK_EQ(items::mendChance(100, 50, 40, 1.f), 100);
    CHECK_EQ(items::rechargeChance(0, 40, 40), 38);
    CHECK_EQ(items::rechargeChance(90, 40, 40), 100);
    CHECK(!items::noticesTrap(items::securityPower(5, 40, 40), 3));
    CHECK(items::noticesTrap(items::securityPower(15, 40, 40), 3));
    CHECK(!items::noticesTrap(items::securityPower(15, 40, 40), 37));
}
