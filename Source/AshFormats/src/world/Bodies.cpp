#include "ash/world/Bodies.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>

namespace ash::world {
namespace {

bool isActor(const esm::BaseObject* b) {
    return b && (b->type == esm::BaseType::Npc || b->type == esm::BaseType::Creature);
}

// Every word of a script, quoted ones whole, that is the id of somebody.
void addNamed(const esm::WorldDatabase& db, const std::string& source, std::set<std::string>& out) {
    const auto take = [&](const std::string& word) {
        if (!word.empty() && isActor(db.findBase(word))) out.insert(esm::toLowerAscii(word));
    };
    std::string word;
    bool quoted = false, comment = false;
    for (size_t i = 0; i <= source.size(); ++i) {
        const char c = i < source.size() ? source[i] : '\n';
        const bool line = c == '\n' || c == '\r';
        if (comment) { comment = !line; continue; }
        const bool ends = line || c == '"' || (!quoted && (std::isspace(static_cast<unsigned char>(c)) || c == ',' || c == '(' || c == ')' ||
                                                            c == ';' || (c == '-' && i + 1 < source.size() && source[i + 1] == '>')));
        if (!ends) { word += c; continue; }
        take(word);
        word.clear();
        if (c == '-') ++i;
        if (c == ';' && !quoted) comment = true;
        quoted = !line && (c == '"' ? !quoted : quoted);
    }
}

// The most of each item that one line of a record's belongings can come to.
void addMost(const esm::WorldDatabase& db, const std::string& id, int64_t count, std::map<std::string, int64_t>& most, int depth) {
    if (const int32_t coins = items::goldDenomination(id)) { most[items::kGoldId] += count * coins; return; }
    const esm::BaseObject* b = db.findBase(id);
    if (!b || !b->leveled) { most[esm::toLowerAscii(id)] += count; return; }
    if (depth > 16) return;
    std::map<std::string, int64_t> best;  // of one list only one entry comes for each
    for (const esm::LeveledEntry& e : b->leveled->entries) {
        std::map<std::string, int64_t> one;
        addMost(db, e.id, count, one, depth + 1);
        for (const auto& [k, n] : one) best[k] = std::max(best[k], n);
    }
    for (const auto& [k, n] : best) most[k] += n;
}

}  // namespace

std::set<std::string> namedActors(const esm::WorldDatabase& db, const dialogue::DialogueDatabase* dialogue) {
    std::set<std::string> out;
    for (const auto& [name, script] : db.scripts()) addNamed(db, script.source, out);
    if (dialogue)
        for (const dialogue::Topic& t : dialogue->topics())
            for (const dialogue::Response& r : t.responses)
                if (!r.deleted && !r.result.empty()) addNamed(db, r.result, out);
    return out;
}

bool respawns(const esm::BaseObject& who) {
    return who.actor && (who.actor->flags & (who.type == esm::BaseType::Npc ? 0x4u : 0x2u)) != 0;
}

Fate fateOf(const esm::BaseObject& who, bool fromList, const std::set<std::string>& named) {
    if (!isActor(&who)) return Fate::Stays;
    if (fromList || respawns(who)) return Fate::Returns;
    if ((who.recordFlags & kCorpsePersists) || !who.script.empty() || named.count(esm::toLowerAscii(who.id))) return Fate::Stays;
    return Fate::Goes;
}

bool holdsForeign(const esm::WorldDatabase& db, const esm::BaseObject& holder, const items::Inventory& held) {
    std::map<std::string, int64_t> most;
    if (holder.actor)
        for (const auto& [count, id] : holder.actor->inventory) addMost(db, id, std::abs(int64_t(count)), most, 0);
    std::map<std::string, int64_t> has;
    for (const items::ItemStack& s : held.stacks()) has[std::string(items::kindOf(s.id))] += s.count;  // worn or not, it is the same thing
    for (const auto& [id, count] : has) {
        const auto it = most.find(id);
        if (it == most.end() || count > it->second) return true;
    }
    return false;
}

bool holdsWanted(const esm::WorldDatabase& db, const items::Inventory& held, const std::set<std::string>& questItems) {
    for (const items::ItemStack& s : held.stacks()) {
        const esm::BaseObject* b = db.findItem(s.id);
        if (questItems.count(std::string(items::kindOf(s.id))) || (b && (!b->script.empty() || (b->misc && (b->misc->flags & 0x1))))) return true;
    }
    return false;
}

}  // namespace ash::world
