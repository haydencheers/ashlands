#include "ash/quest/QuestItems.h"

#include "ash/items/Items.h"
#include "ash/quest/Targets.h"

#include <cctype>
#include <string_view>
#include <vector>

namespace ash::quest {
namespace {

// The words of one script line, quotes taken off; commas, brackets and the arrow of "player->" only separate.
std::vector<std::string> lineWords(std::string_view line) {
    std::vector<std::string> out;
    for (size_t i = 0; i < line.size();) {
        const char c = line[i];
        if (c == ';') break;  // a comment
        if (c == '"') {
            const size_t end = line.find('"', i + 1);
            out.emplace_back(line.substr(i + 1, (end == std::string_view::npos ? line.size() : end) - i - 1));
            i = end == std::string_view::npos ? line.size() : end + 1;
        } else if (std::isspace(static_cast<unsigned char>(c)) || c == ',' || c == '(' || c == ')' || c == '>' ||
                   (c == '-' && i + 1 < line.size() && line[i + 1] == '>')) {
            ++i;
        } else {
            const size_t from = i;
            while (i < line.size() && !std::isspace(static_cast<unsigned char>(line[i])) && line[i] != ',' && line[i] != '(' &&
                   line[i] != ')' && line[i] != '"' && !(line[i] == '-' && i + 1 < line.size() && line[i + 1] == '>'))
                ++i;
            out.emplace_back(line.substr(from, i - from));
        }
    }
    return out;
}

// The words after each call of one of the named functions.
template <class F>
void eachCall(std::string_view source, std::initializer_list<const char*> names, F&& found) {
    for (size_t at = 0; at < source.size();) {
        size_t end = source.find_first_of("\r\n", at);
        if (end == std::string_view::npos) end = source.size();
        const std::vector<std::string> w = lineWords(source.substr(at, end - at));
        for (size_t i = 0; i + 1 < w.size(); ++i)
            for (const char* name : names)
                if (esm::toLowerAscii(w[i]) == name) found(esm::toLowerAscii(w[i + 1]));
        at = end + 1;
    }
}

}  // namespace

std::set<std::string> questItems(const esm::WorldDatabase& db, const dialogue::DialogueDatabase& dialogue) {
    std::set<std::string> out;
    const auto add = [&](const std::string& id) {
        if (id != items::kGoldId && !items::goldDenomination(id) && db.findItem(id)) out.insert(id);
    };
    for (const dialogue::Topic& topic : dialogue.topics()) {
        if (topic.type == dialogue::TopicType::Journal) continue;
        for (const dialogue::Response& r : topic.responses) {
            if (r.deleted || r.result.empty()) continue;
            eachCall(r.result, {"removeitem"}, add);
            if (journalCalls(r.result).empty()) continue;
            for (const dialogue::Condition& c : r.conditions)
                if (c.kind == dialogue::ConditionKind::Item) add(esm::toLowerAscii(c.name));
        }
    }
    std::set<std::string> moving;  // scripts that move a quest on
    for (const auto& [name, rec] : db.scripts()) {
        if (journalCalls(rec.source).empty()) continue;
        moving.insert(name);
        eachCall(rec.source, {"getitemcount", "removeitem"}, add);
    }
    for (const auto& [id, base] : db.baseObjects())
        if (!base.script.empty() && moving.count(esm::toLowerAscii(base.script))) add(esm::toLowerAscii(base.id));
    return out;
}

}  // namespace ash::quest
