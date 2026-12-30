#include "ash/social/Social.h"

#include <cctype>
#include <initializer_list>
#include <string>
#include <algorithm>
#include <cmath>
#include <functional>

namespace ash::social {

namespace {
std::string folded(std::string_view s) { return esm::toLowerAscii(s); }
}  // namespace

const Membership* Factions::find(std::string_view id) const {
    const auto it = book.find(folded(id));
    return it == book.end() ? nullptr : &it->second;
}
int32_t Factions::rank(std::string_view id) const {
    const Membership* m = find(id);
    return m ? m->rank : -1;
}
bool Factions::expelled(std::string_view id) const {
    const Membership* m = find(id);
    return m && m->expelled;
}
int32_t Factions::reputation(std::string_view id) const {
    const Membership* m = find(id);
    return m ? m->reputation : 0;
}
void Factions::join(std::string_view id) {
    Membership& m = book[folded(id)];
    if (m.rank < 0) m.rank = 0;
}
void Factions::raise(std::string_view id, int32_t maxRank) {
    Membership& m = book[folded(id)];
    m.rank = std::min(m.rank + 1, std::max(maxRank, 0));
}
void Factions::lower(std::string_view id) {
    Membership& m = book[folded(id)];
    if (m.rank > 0) --m.rank;
}
void Factions::expel(std::string_view id) { book[folded(id)].expelled = true; }
void Factions::clearExpelled(std::string_view id) { book[folded(id)].expelled = false; }
void Factions::modReputation(std::string_view id, int32_t by) { book[folded(id)].reputation += by; }

int32_t rankRequirement(const esm::FactionData& faction, int32_t nextRank, const character::Character& pc,
                        int32_t factionReputation) {
    if (nextRank < 0 || size_t(nextRank) >= faction.ranks.size()) return 0;
    const esm::FactionRank& r = faction.ranks[size_t(nextRank)];
    bool able = true;
    for (int k = 0; k < 2; ++k) {
        const int32_t a = faction.attributes[k];
        if (a >= 0 && a < character::AttributeCount) able &= pc.attributes[a] >= r.attribute[k];
    }
    std::vector<int32_t> favoured;
    for (const int32_t s : faction.skills)
        if (s >= 0 && s < character::kSkillCount) favoured.push_back(pc.skills[s]);
    std::sort(favoured.begin(), favoured.end(), std::greater<>());
    favoured.resize(3, 0);
    // One favoured skill at the higher figure, two more at the lower.
    able &= favoured[0] >= r.skill[0] && favoured[1] >= r.skill[1] && favoured[2] >= r.skill[1];
    const bool known = factionReputation >= r.reputation;
    return (able ? 1 : 0) + (known ? 2 : 0);
}

int32_t reaction(const esm::FactionData& of, std::string_view towards) {
    const std::string want = folded(towards);
    for (const esm::FactionReaction& r : of.reactions)
        if (folded(r.faction) == want) return r.reaction;
    return 0;
}

// What someone of a faction makes of the player's memberships, in points of disposition. Within their own faction rank
// earns respect and expulsion is held against the player. From outside, their best friend and their worst enemy among the
// player's factions both count, each more the higher the player stands there.
static float factionFeeling(const esm::WorldDatabase& db, const Factions& player, const std::string& theirs) {
    if (player.expelled(theirs)) return -20.f;
    if (player.member(theirs)) return 8.f + 3.f * float(std::max(0, player.rank(theirs)));
    const esm::FactionData* them = db.findFaction(theirs);
    if (!them) return 0.f;
    float friendly = 0.f, hostile = 0.f;
    for (const auto& [id, m] : player.book) {
        if (m.rank < 0 || m.expelled) continue;
        const float view = 4.f * float(reaction(*them, id)) * (1.f + 0.1f * float(m.rank));
        friendly = std::max(friendly, view);
        hostile = std::min(hostile, view);
    }
    return std::clamp(friendly + hostile, -30.f, 30.f);
}

// Our own rule (spec/rules.md §7.1). The one-step adjustments are the game's settings; factions and bounty are ours.
int32_t disposition(const esm::WorldDatabase& db, const Factions& player, const DispositionInput& in) {
    float x = float(in.base);
    if (in.sameRace) x += db.gameFloat("fDispRaceMod", 5.f);
    if (in.diseased) x += db.gameFloat("fDispDiseaseMod", -10.f);
    if (in.weaponDrawn) x += db.gameFloat("fDispWeaponDrawn", -5.f);
    x += db.gameFloat("fDispPersonalityMult", 0.5f) * (float(in.personality) - db.gameFloat("fDispPersonalityBase", 50.f));
    if (!in.npcFaction.empty()) x += factionFeeling(db, player, in.npcFaction);
    // Each doubling of a bounty costs the same again: the first crime matters most, and a legend is feared, not hated more.
    if (in.bounty > 0) x -= std::min(40.f, 5.f * std::log2(1.f + float(in.bounty) / 100.f));
    return std::clamp(int32_t(std::lround(x)), 0, 100);
}

// How well someone haggles, 0..100: mostly trade, then charm, then luck. Weariness takes up to two fifths of it.
static float haggling(const Trader& t) {
    const float able = 0.7f * float(t.mercantile) + 0.2f * float(t.personality) + 0.1f * float(t.luck);
    return std::clamp(able, 0.f, 100.f) * (0.6f + 0.4f * std::clamp(t.fatigueRatio, 0.f, 1.f));
}

// Our own rule (spec/rules.md §7.2): the merchant's margin halves or doubles with the difference in haggling and with how
// they feel about the player. It is added when they sell and divided out when they buy, so no round trip can profit.
int32_t price(int32_t value, bool playerBuys, int32_t disposition, const Trader& player, const Trader& npc) {
    if (value <= 0) return 0;
    const float edge = (haggling(player) - haggling(npc)) / 100.f;                 // -1..1
    const float warmth = (float(std::clamp(disposition, 0, 100)) - 50.f) / 50.f;  // -1..1
    const float margin = std::clamp(std::exp2(-1.5f * edge - 0.5f * warmth), 0.1f, 4.f);
    if (playerBuys) return int32_t(std::ceil(float(value) * (1.f + 0.25f * margin)));
    return std::max(1, int32_t(std::floor(float(value) / (1.f + 1.5f * margin))));
}

bool dealsIn(uint32_t services, const esm::BaseObject& item) {
    using esm::BaseType;
    if (item.item && !item.item->enchantment.empty() && (services & 0x1000)) return true;
    switch (item.type) {
        case BaseType::Weapon: return services & 0x1;
        case BaseType::Armor: return services & 0x2;
        case BaseType::Clothing: return services & 0x4;
        case BaseType::Book: return services & 0x8;
        case BaseType::Ingredient: return services & 0x10;
        case BaseType::Lockpick: return services & 0x20;
        case BaseType::Probe: return services & 0x40;
        case BaseType::Light: return services & 0x80;
        case BaseType::Apparatus: return services & 0x100;
        case BaseType::RepairItem: return services & 0x200;
        case BaseType::Misc: return services & 0x400;
        case BaseType::Potion: return services & 0x2000;
        default: return false;
    }
}

int32_t trainingCost(const esm::WorldDatabase& db, int32_t playerSkill) {
    return std::max(1, playerSkill) * db.gameInt("iTrainingMod", 10);
}

std::array<int32_t, 3> trainingSkills(const int32_t (&skills)[character::kSkillCount]) {
    std::array<int32_t, 3> out{};
    std::array<bool, character::kSkillCount> used{};
    for (int k = 0; k < 3; ++k) {
        int best = -1;
        for (int s = 0; s < character::kSkillCount; ++s)
            if (!used[s] && (best < 0 || skills[s] > skills[best])) best = s;
        used[best] = true;
        out[k] = best;
    }
    return out;
}

Journey journey(const esm::WorldDatabase& db, const std::array<float, 3>& from, const std::array<float, 3>& to,
                bool interior) {
    if (interior) return {std::max(1, int32_t(db.gameFloat("fMagesGuildTravel", 10.f))), 0};
    const float dx = to[0] - from[0], dy = to[1] - from[1];
    const float dist = std::sqrt(dx * dx + dy * dy);
    return {std::max(1, int32_t(dist / std::max(1.f, db.gameFloat("fTravelMult", 4000.f)))),
            std::max(1, int32_t(dist / std::max(1.f, db.gameFloat("fTravelTimeMult", 16000.f))))};
}

int32_t persuasionChance(Persuasion how, const Persuader& player, const Persuader& npc) {
    const bool bribe = how >= Persuasion::Bribe10;
    auto rating = [bribe](const Persuader& p) {
        return float(bribe ? p.mercantile : p.speechcraft) + 0.2f * float(p.personality) + 0.1f * float(p.luck) +
               2.f * float(p.level);
    };
    float chance = 50.f + rating(player) - rating(npc);
    if (how == Persuasion::Bribe100) chance += 15.f;
    if (how == Persuasion::Bribe1000) chance += 35.f;
    return std::clamp(int32_t(chance), 5, 95);
}

PersuasionResult persuade(Persuasion how, const Persuader& player, const Persuader& npc, int32_t roll) {
    PersuasionResult r;
    const int32_t chance = persuasionChance(how, player, npc);
    r.success = roll < chance;
    const int32_t margin = std::abs(chance - roll) / 10;  // 0..9
    switch (how) {
        case Persuasion::Admire: r.disposition = r.success ? 4 + margin : -(3 + margin / 2); break;
        case Persuasion::Intimidate: r.disposition = r.success ? 6 + margin : -(6 + margin); break;
        case Persuasion::Taunt:
            r.disposition = r.success ? -(6 + margin) : -2;
            r.fight = r.success ? 20 + 2 * margin : 0;
            break;
        case Persuasion::Bribe10: r.disposition = r.success ? 5 + margin / 2 : -4; r.gold = r.success ? 10 : 0; break;
        case Persuasion::Bribe100: r.disposition = r.success ? 10 + margin : -4; r.gold = r.success ? 100 : 0; break;
        case Persuasion::Bribe1000: r.disposition = r.success ? 20 + margin : -4; r.gold = r.success ? 1000 : 0; break;
    }
    return r;
}

Temper temperOf(const esm::ActorData& who) {
    std::string cls = who.cls, faction = who.faction;
    for (std::string* s : {&cls, &faction})
        for (char& c : *s) c = char(std::tolower(static_cast<unsigned char>(c)));
    const auto any = [&cls](std::initializer_list<const char*> words) {
        return std::any_of(words.begin(), words.end(), [&](const char* w) { return cls.find(w) != std::string::npos; });
    };
    if (faction == "ashlanders" || any({"wise woman", "mabrigash"})) return Temper::Ashlander;
    if (faction == "imperial legion" || any({"guard", "ordinator", "buoyant", "witchhunter"})) return Temper::Law;
    if (any({"noble"})) return Temper::Noble;
    if (who.ai.flee >= 50 && who.ai.fight <= 40) return Temper::Timid;
    if (any({"slave", "pauper", "commoner", "miner", "farmer", "herder", "kwama"})) return Temper::Humble;
    if (any({"publican", "bard", "acrobat", "caravaner", "shipmaster", "gondolier"})) return Temper::Merry;
    if (any({"trader", "merchant", "pawnbroker", "clothier", "smith"})) return Temper::Trader;
    if (any({"priest", "monk", "healer", "pilgrim", "crusader"})) return Temper::Devout;
    if (any({"savant", "mage", "enchanter", "alchemist", "apothecary", "bookseller", "sorcerer", "warlock", "witch", "guild guide"})) return Temper::Learned;
    if (any({"thief", "smuggler", "rogue", "barbarian", "enforcer", "warrior", "hunter", "assassin", "archer", "champion", "agent", "nightblade"})) return Temper::Rough;
    return Temper::Plain;
}

int32_t taken(Temper temper, Manner manner, int32_t levels, int32_t before) {
    static constexpr int8_t kTaken[kTempers][kManners] = {
        // praise, joke, ask, threat, coin
        {1, 1, 2, -1, 1},     // plain
        {1, 1, 1, -1, 2},     // humble
        {1, 0, 1, 2, -1},     // timid
        {0, 1, -1, -1, 2},    // trader
        {0, -1, 2, -2, -1},   // law
        {-1, 2, 0, 1, 1},     // rough
        {2, 0, -1, -1, -2},   // noble
        {-1, -1, 2, -1, 1},   // devout
        {2, 0, 1, -1, -1},    // learned
        {1, 2, 0, -1, 1},     // merry
        {1, -1, 2, -2, 0},    // ashlander
    };
    int32_t t = kTaken[int(temper)][int(manner)];
    if (manner == Manner::Threat && temper != Temper::Law) t += levels >= 10 ? 1 : levels <= -5 ? -1 : 0;
    return std::clamp(t - std::max(0, before), -2, 2);
}

int32_t opinionOf(int32_t taken, const Persuader& player, const Persuader& npc) {
    const auto weight = [](const Persuader& p) { return float(p.speechcraft) + float(p.personality) / 5.f + float(p.luck) / 10.f; };
    const float skill = std::clamp(0.7f + (weight(player) - 0.5f * weight(npc)) / 100.f, 0.5f, 1.6f);
    const float by = taken >= 2 ? 7.f : taken == 1 ? 4.f : taken == 0 ? 1.f : taken == -1 ? -4.f : -7.f;
    return int32_t(std::lround(by > 0.f ? by * skill : by / skill));
}

int32_t coinFor(Temper temper, int32_t level) {
    const int32_t l = std::max(1, level);
    return std::min(500, temper == Temper::Humble ? 5 + 2 * l : temper == Temper::Trader ? 20 + 8 * l : 10 + 5 * l);
}

OpinionParts opinionParts(Persuasion how, int32_t change) {
    if (change <= 0) return {change, 0};
    if (how == Persuasion::Intimidate) return {0, change};
    return {change / 2, change - change / 2};
}

float opinionLeft(float amount, float hours) { return amount * std::clamp(1.f - hours / kOpinionHours, 0.f, 1.f); }

bool canLevelUp(const esm::WorldDatabase& db, const character::Character& pc) {
    return pc.levelProgress >= db.gameInt("iLevelUpTotal", 10) * kLevelProgressUnit;
}

int32_t levelProgressFor(const character::Character& pc, int32_t skill) {
    if (std::find(pc.majorSkills.begin(), pc.majorSkills.end(), skill) != pc.majorSkills.end()) return 6;
    if (std::find(pc.minorSkills.begin(), pc.minorSkills.end(), skill) != pc.minorSkills.end()) return 5;
    return kLevelProgressUnit;
}

int32_t levelUpGain(int32_t increases) {
    return increases >= 10 ? 5 : increases >= 8 ? 4 : increases >= 5 ? 3 : increases >= 1 ? 2 : 1;
}

}  // namespace ash::social
