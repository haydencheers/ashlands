#include "ash/items/Items.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>

#include "ash/esm/WorldDatabase.h"

namespace ash::items {

using esm::BaseObject;
using esm::BaseType;
using esm::toLowerAscii;

uint32_t Rng::next() {
    uint64_t z = (state_ += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return uint32_t((z ^ (z >> 31)) >> 32);
}

int32_t Rng::below(int32_t n) {
    if (n <= 0) return 0;
    return int32_t((uint64_t(next()) * uint64_t(n)) >> 32);
}

int32_t goldDenomination(std::string_view id) {
    const std::string k = toLowerAscii(id);
    if (k == "gold_001") return 1;
    if (k == "gold_005") return 5;
    if (k == "gold_010") return 10;
    if (k == "gold_025") return 25;
    if (k == "gold_100") return 100;
    return 0;
}

std::string_view kindOf(std::string_view id) {
    const size_t at = id.rfind('#');
    if (at == std::string_view::npos || at == 0 || at + 1 >= id.size()) return id;
    for (size_t i = at + 1; i < id.size(); ++i)
        if (id[i] < '0' || id[i] > '9') return id;
    return id.substr(0, at);
}

std::string singleId(std::string_view id, uint32_t number) { return std::string(kindOf(id)) + "#" + std::to_string(number); }

namespace {
bool matches(const std::string& held, const std::string& asked) { return held == asked || (!isSingle(asked) && kindOf(held) == asked); }

// Stored ID and unit multiplier for an ID: gold piles become one-coin gold.
std::pair<std::string, int32_t> normalise(std::string_view id) {
    if (int32_t d = goldDenomination(id)) return {kGoldId, d};
    return {toLowerAscii(id), 1};
}
}  // namespace

int32_t Inventory::add(std::string_view id, int32_t count, const StackState& state, bool restocks) {
    if (count <= 0 || id.empty()) return 0;
    auto [key, mult] = normalise(id);
    const int32_t units = count * mult;
    for (ItemStack& s : stacks_)
        if (s.id == key && s.state == state && s.restocks == restocks) {
            s.count += units;
            return units;
        }
    stacks_.push_back({std::move(key), units, state, restocks});
    return units;
}

int32_t Inventory::remove(std::string_view id, int32_t count) {
    if (count <= 0) return 0;
    auto [key, mult] = normalise(id);
    int32_t want = count * mult, removed = 0;
    // Plain stacks first, then the newest stacks.
    for (int pass = 0; pass < 2 && want > 0; ++pass)
        for (size_t i = stacks_.size(); i-- > 0 && want > 0;) {
            ItemStack& s = stacks_[i];
            if (!matches(s.id, key) || (pass == 0 && (s.id != key || !(s.state == StackState{})))) continue;
            const int32_t take = std::min(want, s.count);
            s.count -= take;
            want -= take;
            removed += take;
            if (s.count == 0) stacks_.erase(stacks_.begin() + std::ptrdiff_t(i));
        }
    return removed / mult;
}

int32_t Inventory::removeExact(std::string_view id, int32_t count, const StackState& state) {
    const auto [key, mult] = normalise(id);
    int32_t removed = 0;
    for (size_t i = stacks_.size(); i-- > 0 && removed < count;) {
        ItemStack& s = stacks_[i];
        if (s.id != key || !(s.state == state)) continue;
        const int32_t take = std::min(count - removed, s.count);
        s.count -= take;
        removed += take;
        if (s.count == 0) stacks_.erase(stacks_.begin() + std::ptrdiff_t(i));
    }
    return removed;
}

std::vector<ItemStack> Inventory::takeStolen() {
    std::vector<ItemStack> out;
    for (size_t i = stacks_.size(); i-- > 0;)
        if (!stacks_[i].state.owner.empty()) {
            out.push_back(std::move(stacks_[i]));
            stacks_.erase(stacks_.begin() + ptrdiff_t(i));
        }
    return out;
}

int32_t Inventory::removeStolen() {
    int32_t n = 0;
    for (const ItemStack& s : takeStolen()) n += s.count;
    return n;
}

bool Inventory::hasSoul(std::string_view creature) const {
    const std::string k = toLowerAscii(creature);
    for (const ItemStack& s : stacks_)
        if (s.count > 0 && toLowerAscii(s.state.soul) == k) return true;
    return false;
}

bool Inventory::removeSoul(std::string_view creature) {
    const std::string k = toLowerAscii(creature);
    for (auto it = stacks_.begin(); it != stacks_.end(); ++it)
        if (it->count > 0 && toLowerAscii(it->state.soul) == k) {
            if (--it->count == 0) stacks_.erase(it);
            return true;
        }
    return false;
}

int32_t Inventory::count(std::string_view id) const {
    auto [key, mult] = normalise(id);
    int32_t n = 0;
    for (const ItemStack& s : stacks_)
        if (matches(s.id, key)) n += s.count;
    return n / mult;
}

bool Inventory::split(std::string_view id, std::string_view single) {
    const std::string key = toLowerAscii(id);
    for (size_t i = 0; i < stacks_.size(); ++i) {
        if (stacks_[i].id != key || stacks_[i].count <= 0) continue;
        ItemStack one{toLowerAscii(single), 1, stacks_[i].state, stacks_[i].restocks};
        if (--stacks_[i].count == 0) stacks_[i] = std::move(one);  // in its old place
        else stacks_.insert(stacks_.begin() + std::ptrdiff_t(i) + 1, std::move(one));
        return true;
    }
    return false;
}

int32_t Inventory::have(std::string_view id) const {
    const auto [key, mult] = normalise(id);
    int32_t n = 0;
    for (const ItemStack& s : stacks_)
        if (s.id == key) n += s.count;
    return n / mult;
}

const ItemStack* Inventory::next(std::string_view id) const {
    const std::string key = normalise(id).first;
    for (int pass = 0; pass < 2; ++pass)
        for (size_t i = stacks_.size(); i-- > 0;) {
            const ItemStack& s = stacks_[i];
            if (matches(s.id, key) && s.count > 0 && (pass == 1 || (s.id == key && s.state == StackState{}))) return &s;
        }
    return nullptr;
}

void Inventory::rename(std::string_view from, std::string_view to) {
    const std::string key = toLowerAscii(from);
    for (size_t i = 0; i < stacks_.size(); ++i)
        if (stacks_[i].id == key) {
            const ItemStack was = stacks_[i];
            stacks_.erase(stacks_.begin() + std::ptrdiff_t(i));
            add(to, was.count, was.state, was.restocks);
            return;
        }
}

float Inventory::totalWeight(const esm::WorldDatabase& db) const {
    float w = 0;
    for (const ItemStack& s : stacks_)
        if (const BaseObject* b = db.findItem(s.id)) w += b->item->weight * float(s.count);
    return w;
}

int64_t Inventory::totalValue(const esm::WorldDatabase& db) const {
    int64_t v = 0;
    for (const ItemStack& s : stacks_)
        if (const BaseObject* b = db.findItem(s.id)) v += int64_t(b->item->value) * s.count;
    return v;
}

// ---- Leveled lists -------------------------------------------------------------------------------

bool leveledAllLevels(const BaseObject& list) {
    if (!list.leveled) return false;
    if (list.type == BaseType::LeveledCreature) return (list.leveled->flags & kLevcAllLevels) != 0;
    return list.type == BaseType::LeveledItem && (list.leveled->flags & kLeviAllLevels) != 0;
}

bool leveledEachItem(const BaseObject& list) {
    return list.type == BaseType::LeveledItem && list.leveled && (list.leveled->flags & kLeviEachItem) != 0;
}

std::string pickLeveled(const esm::WorldDatabase& db, const BaseObject& list, int32_t playerLevel, Rng& rng) {
    const BaseObject* cur = &list;
    for (int depth = 0; depth < 16; ++depth) {
        if (cur->type != BaseType::LeveledItem && cur->type != BaseType::LeveledCreature) return cur->id;
        if (!cur->leveled) return {};
        const esm::LeveledData& l = *cur->leveled;
        if (rng.below(100) < int32_t(l.chanceNone)) return {};
        const bool allLevels = leveledAllLevels(*cur);
        // Entries at or below the player's level; without "all levels", only those at the highest such level.
        int32_t top = -1;
        for (const auto& e : l.entries)
            if (int32_t(e.level) <= playerLevel) top = std::max(top, int32_t(e.level));
        if (top < 0) return {};
        std::vector<const esm::LeveledEntry*> pool;
        for (const auto& e : l.entries)
            if (int32_t(e.level) <= playerLevel && (allLevels || int32_t(e.level) == top)) pool.push_back(&e);
        const esm::LeveledEntry* chosen = pool[size_t(rng.below(int32_t(pool.size())))];
        cur = db.findBase(chosen->id);
        if (!cur) return {};
    }
    return {};  // nesting too deep: a cycle
}

std::string pickLeveled(const esm::WorldDatabase& db, std::string_view listId, int32_t playerLevel, Rng& rng) {
    const BaseObject* b = db.findBase(listId);
    return b ? pickLeveled(db, *b, playerLevel, rng) : std::string();
}

void resolveEntry(const esm::WorldDatabase& db, std::string_view id, int32_t count, int32_t playerLevel, Rng& rng,
                  std::vector<std::pair<std::string, int32_t>>& out) {
    if (count <= 0) return;
    const BaseObject* b = db.findBase(id);
    if (!b || b->type != BaseType::LeveledItem) {
        out.emplace_back(b ? b->id : std::string(id), count);
        return;
    }
    if (leveledEachItem(*b)) {
        for (int32_t i = 0; i < count; ++i)
            if (std::string pick = pickLeveled(db, *b, playerLevel, rng); !pick.empty()) out.emplace_back(std::move(pick), 1);
    } else if (std::string pick = pickLeveled(db, *b, playerLevel, rng); !pick.empty()) {
        out.emplace_back(std::move(pick), count);
    }
}

Inventory buildInventory(const esm::WorldDatabase& db, const std::vector<std::pair<int32_t, std::string>>& entries,
                         int32_t playerLevel, Rng& rng) {
    Inventory inv;
    std::vector<std::pair<std::string, int32_t>> resolved;
    for (const auto& [count, id] : entries) {
        resolved.clear();
        resolveEntry(db, id, std::abs(count), playerLevel, rng, resolved);
        for (const auto& [rid, n] : resolved) inv.add(rid, n, {}, count < 0);
    }
    return inv;
}

Inventory buildInventory(const esm::WorldDatabase& db, const BaseObject& holder, int32_t playerLevel, Rng& rng) {
    if (holder.container) return buildInventory(db, holder.container->contents, playerLevel, rng);
    if (holder.actor) return buildInventory(db, holder.actor->inventory, playerLevel, rng);
    return {};
}

}  // namespace ash::items
