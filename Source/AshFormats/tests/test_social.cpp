// The social rules (ash/social), against the masters' factions and game settings.
#include "ash/esm/WorldDatabase.h"
#include "ash/social/Social.h"
#include "test.h"

using namespace ash::social;

TEST(factions_join_rise_and_expulsion) {
    Factions f;
    CHECK_EQ(f.rank("Fighters Guild"), -1);
    f.join("Fighters Guild");
    CHECK_EQ(f.rank("fighters guild"), 0);
    f.raise("Fighters Guild", 9);
    f.join("Fighters Guild");  // joining again changes nothing
    CHECK_EQ(f.rank("Fighters Guild"), 1);
    f.lower("Fighters Guild");
    f.lower("Fighters Guild");
    CHECK_EQ(f.rank("Fighters Guild"), 0);
    f.expel("Fighters Guild");
    CHECK(f.expelled("FIGHTERS GUILD"));
    f.clearExpelled("Fighters Guild");
    CHECK(!f.expelled("Fighters Guild"));
    f.modReputation("Mages Guild", 3);
    CHECK_EQ(f.reputation("mages guild"), 3);
    CHECK(!f.member("Mages Guild"));
}

TEST(rank_requirement_counts_skills_and_reputation_apart) {
    ash::esm::FactionData d;
    d.attributes[0] = 0;
    d.attributes[1] = 1;
    d.skills[0] = 0;
    d.skills[1] = 1;
    d.skills[2] = 2;
    for (int i = 3; i < 7; ++i) d.skills[i] = -1;
    ash::esm::FactionRank r;
    r.attribute[0] = r.attribute[1] = 30;
    r.skill[0] = 20;
    r.skill[1] = 10;
    r.reputation = 5;
    d.ranks = {r, r};
    ash::character::Character pc;
    CHECK_EQ(rankRequirement(d, 1, pc, 0), 0);
    CHECK_EQ(rankRequirement(d, 1, pc, 5), 2);
    pc.attributes[0] = pc.attributes[1] = 30;
    pc.skills[2] = 20;
    pc.skills[0] = pc.skills[1] = 10;
    CHECK_EQ(rankRequirement(d, 1, pc, 0), 1);
    CHECK_EQ(rankRequirement(d, 1, pc, 5), 3);
    CHECK_EQ(rankRequirement(d, 2, pc, 5), 0);  // no such rank
}

TEST(prices_favour_the_merchant_and_improve_with_skill) {
    const Trader weak{5, 40, 40, 1.f}, keen{80, 40, 40, 1.f}, npc{30, 40, 50, 1.f};
    const int32_t buy = price(100, true, 50, weak, npc), sell = price(100, false, 50, weak, npc);
    CHECK(buy > 100);
    CHECK(sell < 100);
    CHECK(price(100, true, 50, keen, npc) < buy);
    CHECK(price(100, false, 50, keen, npc) > sell);
    CHECK(price(100, true, 90, weak, npc) < buy);
    CHECK(price(100, false, 100, keen, weak) <= price(100, true, 100, keen, weak));
    CHECK_EQ(price(0, true, 50, weak, npc), 0);
    CHECK_EQ(price(1, false, 50, weak, npc), 1);
}

TEST(no_round_trip_with_a_merchant_profits) {
    for (int disp = 0; disp <= 100; disp += 25)
        for (int mine = 0; mine <= 100; mine += 20)
            for (int theirs = 0; theirs <= 100; theirs += 20)
                for (int value : {1, 2, 7, 100, 30000}) {
                    const Trader a{mine, mine, mine, 1.f}, b{theirs, theirs, theirs, 1.f};
                    CHECK(price(value, true, disp, a, b) >= value);
                    CHECK(price(value, false, disp, a, b) <= value);
                }
    // A tired haggler does worse.
    const Trader fresh{50, 50, 50, 1.f}, tired{50, 50, 50, 0.f}, npc{50, 50, 50, 1.f};
    CHECK(price(100, true, 50, tired, npc) > price(100, true, 50, fresh, npc));
}

TEST(disposition_weighs_factions_and_bounty) {
    ash::esm::WorldDatabase db;  // no data: the settings' defaults
    Factions player;
    DispositionInput in;
    in.base = 50;
    in.personality = 50;
    CHECK_EQ(disposition(db, player, in), 50);
    in.bounty = 100;
    const int32_t petty = disposition(db, player, in);
    in.bounty = 5000;
    const int32_t wanted = disposition(db, player, in);
    CHECK(petty < 50 && wanted < petty);
    in.bounty = 0;
    in.npcFaction = "guild";
    player.book["guild"].rank = 0;
    const int32_t novice = disposition(db, player, in);
    player.book["guild"].rank = 5;
    CHECK(novice > 50 && disposition(db, player, in) > novice);
    player.expel("guild");
    CHECK(disposition(db, player, in) < 50);
}

TEST(persuasion_follows_the_roll) {
    const Persuader pc{40, 40, 50, 40, 5}, npc{40, 40, 50, 40, 5};
    CHECK_EQ(persuasionChance(Persuasion::Admire, pc, npc), 50);
    CHECK(persuade(Persuasion::Admire, pc, npc, 0).disposition > 0);
    CHECK(persuade(Persuasion::Admire, pc, npc, 99).disposition < 0);
    CHECK(persuade(Persuasion::Taunt, pc, npc, 0).fight > 0);
    CHECK_EQ(persuade(Persuasion::Bribe100, pc, npc, 0).gold, 100);
    CHECK_EQ(persuade(Persuasion::Bribe100, pc, npc, 99).gold, 0);
}

TEST(training_skills_are_the_highest_three) {
    int32_t skills[ash::character::kSkillCount] = {};
    skills[4] = 60;
    skills[9] = 80;
    skills[20] = 40;
    const auto top = trainingSkills(skills);
    CHECK_EQ(top[0], 9);
    CHECK_EQ(top[1], 4);
    CHECK_EQ(top[2], 20);
}

TEST(social_opinion_wears_off) {
    using ash::social::Persuasion;
    const auto fair = ash::social::opinionParts(Persuasion::Admire, 7);
    CHECK(fair.lasting == 3 && fair.passing == 4);
    const auto threat = ash::social::opinionParts(Persuasion::Intimidate, 9);
    CHECK(threat.lasting == 0 && threat.passing == 9);
    const auto lost = ash::social::opinionParts(Persuasion::Bribe10, -4);
    CHECK(lost.lasting == -4 && lost.passing == 0);
    CHECK(ash::social::opinionLeft(4.f, 0.f) == 4.f && ash::social::opinionLeft(4.f, 24.f) == 2.f && ash::social::opinionLeft(4.f, 100.f) == 0.f);
}

TEST(a_talk_goes_by_what_somebody_is_like) {
    ash::esm::ActorData who;
    who.cls = "Trader Service";
    CHECK(ash::social::temperOf(who) == ash::social::Temper::Trader);
    who.cls = "Guard";
    CHECK(ash::social::temperOf(who) == ash::social::Temper::Law);
    who.cls = "Savant";
    CHECK(ash::social::temperOf(who) == ash::social::Temper::Learned);
    who.cls = "Clothier";
    who.ai.flee = 80;
    CHECK(ash::social::temperOf(who) == ash::social::Temper::Timid);
    who.cls = "Noble";
    CHECK(ash::social::temperOf(who) == ash::social::Temper::Noble);
    // Everybody can be won and everybody can be offended, and the same thing twice is worth less.
    for (int32_t t = 0; t < ash::social::kTempers; ++t) {
        int32_t best = -9, worst = 9;
        for (int32_t m = 0; m < ash::social::kManners; ++m) {
            const int32_t how = ash::social::taken(ash::social::Temper(t), ash::social::Manner(m), 0, 0);
            best = std::max(best, how);
            worst = std::min(worst, how);
            CHECK(ash::social::taken(ash::social::Temper(t), ash::social::Manner(m), 0, 1) <= how);
        }
        CHECK(best == 2 && worst < 0);
    }
    const ash::social::Persuader poor{5, 5, 30, 40, 1}, good{90, 5, 80, 40, 1};
    CHECK(ash::social::opinionOf(2, good, poor) > ash::social::opinionOf(2, poor, poor));
    CHECK(ash::social::opinionOf(-2, good, poor) > ash::social::opinionOf(-2, poor, poor));
    CHECK(ash::social::opinionOf(-1, good, poor) < 0);
}
