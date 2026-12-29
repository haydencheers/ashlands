// Items at runtime: inventories, gold, leveled item and creature list resolution, and the initial
// contents of containers and actors. Spec: spec/esm.md §4.6 (leveled lists) and §4.16 (item stats).
#pragma once

#include "ash/Export.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ash::esm {
class WorldDatabase;
struct BaseObject;
}

namespace ash::items {

// Deterministic, portable random source (splitmix64), so leveled resolution can be reproduced from
// a seed on every platform.
class ASH_API Rng {
public:
    explicit Rng(uint64_t seed = 0) : state_(seed) {}
    uint32_t next();
    // Uniform integer in [0, n); 0 when n <= 0.
    int32_t below(int32_t n);
    uint64_t state() const { return state_; }

private:
    uint64_t state_;
};

// ---- Gold ----------------------------------------------------------------------------------------

// Lower-cased ID of the one-coin gold item. Every gold pile is held as this item.
inline constexpr const char* kGoldId = "gold_001";
// Coins per item for the gold piles Gold_001/005/010/025/100 (case-insensitive), else 0. The numbers
// equal each pile's MCDT value (spec §4.16, V).
ASH_API int32_t goldDenomination(std::string_view id);

// ---- Single things ------------------------------------------------------------------------------
// A thing that has become different from others of its kind (worn, partly used, with variables of its own) goes by an ID of
// its own: the kind's ID, '#' and a number, as "iron longsword#17". What is kept by ID then belongs to that one thing. The
// records are found by either form (WorldDatabase::findBase).
ASH_API std::string_view kindOf(std::string_view id);        // without the number
inline bool isSingle(std::string_view id) { return kindOf(id).size() != id.size(); }
ASH_API std::string singleId(std::string_view id, uint32_t number);

// ---- Inventory -------------------------------------------------------------------------------

// Per-stack state. Stacks of one item merge only when their state is equal.
struct StackState {
    std::optional<int32_t> condition;  // remaining health (WEAP, ARMO) or uses (LOCK, PROB, REPA)
    std::optional<float> charge;       // remaining enchantment charge
    std::string owner;                 // NPC ID (lower-cased); empty = the holder
    std::string soul;                  // creature ID in a soul gem
    bool operator==(const StackState& o) const {
        return condition == o.condition && charge == o.charge && owner == o.owner && soul == o.soul;
    }
};

struct ItemStack {
    std::string id;       // lower-cased base object ID
    int32_t count = 0;
    StackState state;
    bool restocks = false;  // from a negative NPCO count: a merchant restocks it (I)
};

class ASH_API Inventory {
public:
    // Adds count (> 0) of an item. Gold piles become kGoldId x (count * denomination). Returns the
    // number of units added under the stored ID (0 when count <= 0 or the ID is empty).
    int32_t add(std::string_view id, int32_t count, const StackState& state = {}, bool restocks = false);
    // Removes up to count units of the item (gold piles convert as in add), stateless stacks first,
    // then the newest. Returns how many were removed, in units of the given ID (a gold pile rounds down).
    // A kind's ID takes plain ones first, then single things; a single thing's ID only that one.
    int32_t remove(std::string_view id, int32_t count);
    // Removes up to count units held in exactly this state. Returns how many were removed.
    int32_t removeExact(std::string_view id, int32_t count, const StackState& state);
    // Removes every stolen stack (one with an owner); returns how many units went.
    int32_t removeStolen();
    // The same, and what they were.
    std::vector<ItemStack> takeStolen();
    // Takes one soul gem holding this creature's soul. False if there is none.
    bool removeSoul(std::string_view creature);
    bool hasSoul(std::string_view creature) const;
    // Makes one of these a single thing under a new ID (its owner and the like stay). False if none is held.
    bool split(std::string_view id, std::string_view single);
    // Units held of an item across all stacks (gold piles convert as in add); of a kind, single things included.
    int32_t count(std::string_view id) const;
    int32_t gold() const { return count(kGoldId); }
    // Units held under exactly this ID: of a kind, only its plain ones.
    int32_t have(std::string_view id) const;
    // The stack remove() would take the next one from; null if none is held.
    const ItemStack* next(std::string_view id) const;
    // Gives a single thing another ID, or back its kind's (it is like the others again).
    void rename(std::string_view from, std::string_view to);
    bool empty() const { return stacks_.empty(); }
    void clear() { stacks_.clear(); }
    const std::vector<ItemStack>& stacks() const { return stacks_; }

    // Sum of weight * count over stacks whose ID is an item in db. Unknown IDs count as 0.
    float totalWeight(const esm::WorldDatabase& db) const;
    // Sum of base value * count (no condition scaling). Gold counts 1 per coin.
    int64_t totalValue(const esm::WorldDatabase& db) const;

private:
    std::vector<ItemStack> stacks_;
};

// ---- Leveled lists (spec §4.6) ------------------------------------------------------------------

// Leveled list DATA flags (spec §4.6). The bits differ between the two record types (I, by survey).
constexpr uint32_t kLevcAllLevels = 0x1;  // LEVC: choose from every entry <= player level
constexpr uint32_t kLeviEachItem = 0x1;   // LEVI: roll separately for each unit of a count
constexpr uint32_t kLeviAllLevels = 0x2;  // LEVI: choose from every entry <= player level
// Flag tests for a LEVI or LEVC base object (false for anything else).
ASH_API bool leveledAllLevels(const esm::BaseObject& list);
ASH_API bool leveledEachItem(const esm::BaseObject& list);

// One pick from a leveled list (LEVI or LEVC), following nested lists. Returns the chosen non-list base
// object ID as stored, or "" when nothing is chosen (chance none, no entry at or below the level, a
// missing record, or a cycle). Draws from rng; the same seed gives the same result.
ASH_API std::string pickLeveled(const esm::WorldDatabase& db, const esm::BaseObject& list, int32_t playerLevel, Rng& rng);
ASH_API std::string pickLeveled(const esm::WorldDatabase& db, std::string_view listId, int32_t playerLevel, Rng& rng);

// Expands an inventory entry (ID, count >= 1). A plain item gives itself; a leveled item list is rolled
// once for the whole count, or once per unit when it has kLeviEachItem. Appends (ID, count) pairs.
ASH_API void resolveEntry(const esm::WorldDatabase& db, std::string_view id, int32_t count, int32_t playerLevel,
                          Rng& rng, std::vector<std::pair<std::string, int32_t>>& out);

// Initial contents from NPCO entries (count, ID) of a CONT, NPC_ or CREA, leveled entries resolved.
// A negative count is a restocking merchant item (I): its magnitude is used and the stack is marked.
ASH_API Inventory buildInventory(const esm::WorldDatabase& db, const std::vector<std::pair<int32_t, std::string>>& entries,
                                 int32_t playerLevel, Rng& rng);
// Same, for a base object: CONT contents, or NPC_/CREA carried items. Empty for other types.
ASH_API Inventory buildInventory(const esm::WorldDatabase& db, const esm::BaseObject& holder, int32_t playerLevel, Rng& rng);

}  // namespace ash::items
