// The social rules: factions and promotion, disposition, prices, training, travel, persuasion and level-up.
// Numbers come from the game settings where they exist. The formulas are our own reading of the data and of public
// knowledge of the original (I): spec/rules.md §7.
#pragma once

#include "ash/Export.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "ash/character/Character.h"
#include "ash/esm/WorldDatabase.h"

namespace ash::social {

// ---- Factions -------------------------------------------------------------------------------------------------

struct Membership {
    int32_t rank = -1;        // -1: not a member (a faction can still hold reputation or an expulsion)
    int32_t reputation = 0;
    bool expelled = false;
};

struct ASH_API Factions {
    std::map<std::string, Membership> book;  // by faction id, lower case

    const Membership* find(std::string_view id) const;
    int32_t rank(std::string_view id) const;  // -1: not a member
    bool member(std::string_view id) const { return rank(id) >= 0; }
    bool expelled(std::string_view id) const;
    int32_t reputation(std::string_view id) const;
    void join(std::string_view id);                      // at rank 0; a member keeps their rank
    void raise(std::string_view id, int32_t maxRank);    // one rank; joins a non-member
    void lower(std::string_view id);                     // one rank, not below 0
    void expel(std::string_view id);
    void clearExpelled(std::string_view id);
    void modReputation(std::string_view id, int32_t by);
};

// The Rank Requirement dialogue function for the next rank: 0 neither, 1 attributes and skills only,
// 2 reputation only, 3 both (the meanings follow from the guild lines that test each value, V).
ASH_API int32_t rankRequirement(const esm::FactionData& faction, int32_t nextRank, const character::Character& pc,
                                int32_t factionReputation);

// How one faction feels about another (FACT ANAM/INTV); 0 when unstated.
ASH_API int32_t reaction(const esm::FactionData& of, std::string_view towards);

// ---- Disposition ----------------------------------------------------------------------------------------------

struct DispositionInput {
    int32_t base = 50;                 // the NPC's, plus changes from dialogue, scripts and persuasion
    bool sameRace = false;
    int32_t personality = 50;          // the player's
    std::string npcFaction;            // "" if none
    int32_t bounty = 0;
    bool weaponDrawn = false;
    bool diseased = false;             // the player carries a disease
};
ASH_API int32_t disposition(const esm::WorldDatabase& db, const Factions& player, const DispositionInput& in);

// ---- Trade ----------------------------------------------------------------------------------------------------

struct Trader {
    int32_t mercantile = 5, luck = 40, personality = 40;
    float fatigueRatio = 1.f;
};
// The price an item of this value changes hands for. Buying is never cheaper than selling.
ASH_API int32_t price(int32_t value, bool playerBuys, int32_t disposition, const Trader& player, const Trader& npc);
// Whether a merchant with these service flags (AIDT) deals in an object of this type.
ASH_API bool dealsIn(uint32_t services, const esm::BaseObject& item);
constexpr uint32_t kServiceBarterMask = 0x37FF;
constexpr uint32_t kServiceSpells = 0x0800;
constexpr uint32_t kServiceTraining = 0x4000;
constexpr uint32_t kServiceSpellmaking = 0x8000, kServiceEnchanting = 0x10000, kServiceRepair = 0x20000;

// ---- Training, travel -----------------------------------------------------------------------------------------

// The base cost (before haggling) of training a skill at this level.
ASH_API int32_t trainingCost(const esm::WorldDatabase& db, int32_t playerSkill);
// The three skills an NPC teaches: their highest.
ASH_API std::array<int32_t, 3> trainingSkills(const int32_t (&skills)[character::kSkillCount]);

struct Journey {
    int32_t cost = 0;   // before haggling
    int32_t hours = 0;
};
// From a place to a destination, both in original units. Interior destinations (guild guides) cost a flat sum and
// take no time.
ASH_API Journey journey(const esm::WorldDatabase& db, const std::array<float, 3>& from, const std::array<float, 3>& to,
                        bool interior);

// ---- Persuasion -----------------------------------------------------------------------------------------------

enum class Persuasion : uint8_t { Admire, Intimidate, Taunt, Bribe10, Bribe100, Bribe1000 };
struct Persuader {
    int32_t speechcraft = 5, mercantile = 5, personality = 40, luck = 40, level = 1;
};
ASH_API int32_t persuasionChance(Persuasion how, const Persuader& player, const Persuader& npc);
struct PersuasionResult {
    bool success = false;
    int32_t disposition = 0;  // change
    int32_t fight = 0;        // change (taunts goad)
    int32_t gold = 0;         // paid
};
// roll: 0..99, success when below the chance.
ASH_API PersuasionResult persuade(Persuasion how, const Persuader& player, const Persuader& npc, int32_t roll);

// ---- A short talk (ours, docs/plan-new-play.md 4) ----
// What somebody is like to talk to, told from their record: calling, faction, how readily they flee or fight.
enum class Temper : uint8_t { Plain, Humble, Timid, Trader, Law, Rough, Noble, Devout, Learned, Merry, Ashlander };
constexpr int32_t kTempers = 11;
ASH_API Temper temperOf(const esm::ActorData& who);
enum class Manner : uint8_t { Praise, Joke, Ask, Threat, Coin };
constexpr int32_t kManners = 5;
// How it is taken, -2 to 2. levels: how many the player is above them. before: how often the same was tried in this talk.
ASH_API int32_t taken(Temper temper, Manner manner, int32_t levels, int32_t before);
// What it does to their opinion, by how well the one speaks and how hard the other is to win.
ASH_API int32_t opinionOf(int32_t taken, const Persuader& player, const Persuader& npc);
ASH_API int32_t coinFor(Temper temper, int32_t level);  // what is no insult by its size, gold

// What of a change of opinion lasts, and what wears off over kOpinionHours. Half of what is won with fair words or gold lasts; what is
// won by threats wears off whole; what is lost stays lost.
struct OpinionParts {
    int32_t lasting = 0, passing = 0;
};
ASH_API OpinionParts opinionParts(Persuasion how, int32_t change);
constexpr float kOpinionHours = 48.f;
// How much of a passing change is left after so many hours.
ASH_API float opinionLeft(float amount, float hours);
// Dealing with a merchant moves their opinion by this much in all, up or down, and that wears off as well.
constexpr int32_t kTradeOpinionMost = 5;

// ---- Level-up -------------------------------------------------------------------------------------------------

ASH_API bool canLevelUp(const esm::WorldDatabase& db, const character::Character& pc);
// Every skill increase moves the next level closer: a major skill by one and a half, a minor by one and a quarter, any
// other by one. pc.levelProgress counts in quarters; iLevelUpTotal whole points make a level.
constexpr int32_t kLevelProgressUnit = 4;
ASH_API int32_t levelProgressFor(const character::Character& pc, int32_t skill);
// What a level-up adds to a chosen attribute, from the increases of the skills it governs since the last one:
// none 1, 1-4 2, 5-7 3, 8-9 4, 10 or more 5. Luck governs no skill and always gains 1.
ASH_API int32_t levelUpGain(int32_t increases);
constexpr int32_t kLevelUpChoices = 3;

}  // namespace ash::social
