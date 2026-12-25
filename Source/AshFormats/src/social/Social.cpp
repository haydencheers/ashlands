#include "ash/social/Social.h"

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

int32_t disposition(const esm::WorldDatabase& db, const Factions& player, const DispositionInput& in) {
    float x = float(in.base);
    if (in.sameRace) x += db.gameFloat("fDispRaceMod", 5.f);
    x += db.gameFloat("fDispPersonalityMult", 0.5f) * (float(in.personality) - db.gameFloat("fDispPersonalityBase", 50.f));
    if (const esm::FactionData* theirs = in.npcFaction.empty() ? nullptr : db.findFaction(in.npcFaction)) {
        // Their own faction's standing if the player belongs to it; else the coolest view of the player's factions.
        int32_t react = 0, rank = 0;
        if (player.member(in.npcFaction)) {
            react = player.expelled(in.npcFaction) ? std::min(0, reaction(*theirs, "")) : reaction(*theirs, in.npcFaction);
            rank = player.rank(in.npcFaction);
        } else {
            bool any = false;
            for (const auto& [id, m] : player.book)
                if (m.rank >= 0) {
                    const int32_t r = reaction(*theirs, id);
                    if (!any || r < react) { react = r; rank = m.rank; any = true; }
                }
        }
        x += (db.gameFloat("fDispFactionRankBase", 1.f) + db.gameFloat("fDispFactionRankMult", 0.5f) * float(rank)) *
             db.gameFloat("fDispFactionMod", 3.f) * float(react);
    }
    x -= std::min(25.f, float(in.bounty) / 50.f);
    if (in.diseased) x += db.gameFloat("fDispDiseaseMod", -10.f);
    if (in.weaponDrawn) x += db.gameFloat("fDispWeaponDrawn", -5.f);
    return std::clamp(int32_t(std::floor(x)), 0, 100);
}

int32_t price(int32_t value, bool playerBuys, int32_t disposition, const Trader& player, const Trader& npc) {
    if (value <= 0) return 0;
    auto term = [](const Trader& t) {
        return std::min(float(t.mercantile), 100.f) + std::min(0.1f * float(t.luck), 10.f) +
               std::min(0.2f * float(t.personality), 10.f);
    };
    auto tired = [](const Trader& t) { return 1.25f - 0.5f * (1.f - std::clamp(t.fatigueRatio, 0.f, 1.f)); };
    const float pc = (float(std::clamp(disposition, 0, 100)) - 50.f + term(player)) * tired(player);
    const float them = term(npc) * tired(npc);
    const float buy = std::max(0.5f, 0.01f * (100.f - 0.5f * (pc - them)));
    const float sell = std::clamp(0.01f * (50.f - 0.5f * (them - pc)), 0.1f, buy);
    return std::max(1, int32_t(std::floor(float(value) * (playerBuys ? buy : sell))));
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
