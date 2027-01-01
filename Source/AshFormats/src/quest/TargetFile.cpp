#include "ash/quest/TargetFile.h"

#include "ash/pack/Json.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace ash::quest {
namespace {

using pack::Json;
using esm::toLowerAscii;

// An id as the game's files are read, lower-cased. False if a letter has no place in them (Windows-1252), for then no id can have it.
bool toGameId(const std::string& utf8, std::string& out) {
    static const uint16_t high[32] = {0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
                                      0x2039, 0x0152, 0, 0x017D, 0, 0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013,
                                      0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178};
    out.clear();
    for (size_t i = 0; i < utf8.size();) {
        const uint8_t c = static_cast<uint8_t>(utf8[i++]);
        if (c < 0x20) return false;
        if (c < 0x80) { out += char(c); continue; }
        const int more = c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : -1;
        if (more < 0 || i + size_t(more) > utf8.size()) return false;
        uint32_t v = more == 1 ? c & 31 : c & 15;
        for (int k = 0; k < more; ++k) {
            const uint8_t n = static_cast<uint8_t>(utf8[i++]);
            if ((n & 0xC0) != 0x80) return false;
            v = v << 6 | (n & 63);
        }
        if (v >= 0xA0 && v <= 0xFF) { out += char(v); continue; }
        const auto* at = std::find(std::begin(high), std::end(high), v);
        if (at == std::end(high)) return false;
        out += char(0x80 + (at - high));
    }
    out = toLowerAscii(utf8);
    return !out.empty() && out.front() != ' ' && out.back() != ' ';
}

bool wholeNumber(const Json& j, int& out) {
    if (j.type != Json::Type::Number || !(j.number >= 1 && j.number <= 1e6) || j.number != std::floor(j.number)) return false;
    out = int(j.number);
    return true;
}

struct TestName { const char* name; Test test; };
constexpr TestName kTests[] = {{"spoken", Test::Spoken}, {"dead", Test::Dead},       {"carried", Test::Carried},
                               {"given", Test::Given},   {"entered", Test::Entered}, {"journal", Test::Journal},
                               {"read", Test::Read}};
struct WhereName { const char* name; Where where; };
constexpr WhereName kWheres[] = {{"actor", Where::Actor}, {"object", Where::Object}, {"place", Where::Place}, {"region", Where::Region}};

const char* testName(Test t) {
    for (const TestName& n : kTests) if (n.test == t) return n.name;
    return "?";
}

// Reads one entry. A mistake that could change its meaning ends it (error is set); the rest is a warning.
struct Parser {
    std::vector<std::string> warnings;
    std::string error;

    bool fail(const std::string& what) {
        if (error.empty()) error = what;
        return false;
    }
    void known(const Json& j, const char* where, std::initializer_list<std::string_view> names) {
        for (const auto& f : j.fields)
            if (f.first != "note" && std::find(names.begin(), names.end(), f.first) == names.end())
                warnings.push_back("unknown field \"" + f.first + "\" in " + where + " ignored");
    }
    bool line(const Json& j, std::string& out) {
        if (j.isNull()) return true;
        if (j.type != Json::Type::String) return fail("\"goal\" must be text");
        out = j.text;
        return true;
    }

    bool condition(const Json& j, const Goal& of, std::vector<Condition>& out) {
        Condition c;
        if (j.type == Json::Type::String) {  // about the target itself
            for (const TestName& n : kTests) {
                if (j.text != n.name) continue;
                const bool fits = n.test == Test::Spoken || n.test == Test::Dead ? of.where == Where::Actor
                                : n.test == Test::Carried || n.test == Test::Given || n.test == Test::Read ? of.where == Where::Object
                                : n.test == Test::Entered && of.where == Where::Place;
                if (!fits) return fail("\"done\": \"" + j.text + "\" does not fit this kind of target");
                c.test = n.test;
                c.id = of.id;
                out.push_back(c);
                return true;
            }
            return fail("unknown \"done\": \"" + j.text + "\"");
        }
        if (j.type != Json::Type::Object) return fail("\"done\" must be a word, a condition or a list of them");
        int found = 0;
        for (const TestName& n : kTests) {
            const Json& id = j[n.name];
            if (id.isNull()) continue;
            ++found;
            c.test = n.test;
            if (id.type != Json::Type::String || !toGameId(id.text, c.id)) return fail(std::string("bad ID for \"") + n.name + "\"");
        }
        if (found != 1) return fail(found ? "a condition may test only one thing" : "a condition of an unknown kind");
        const bool counts = c.test == Test::Dead || c.test == Test::Carried || c.test == Test::Given;
        if (c.test == Test::Journal) {
            if (!wholeNumber(j["index"], c.number)) return fail("a \"journal\" condition needs an \"index\" of 1 or more");
            if (!j["below"].isNull() && (!wholeNumber(j["below"], c.below) || c.below <= c.number)) return fail("\"below\" must be more than \"index\"");
        } else if (counts && !j["count"].isNull() && !wholeNumber(j["count"], c.number)) {
            return fail("\"count\" must be a whole number of 1 or more");
        }
        if (c.test == Test::Journal) known(j, "a condition", {"journal", "index", "below"});
        else if (counts) known(j, "a condition", {testName(c.test), "count"});
        else known(j, "a condition", {testName(c.test)});
        out.push_back(std::move(c));
        return true;
    }

    bool target(const Json& j, Goal& g) {
        if (j.type != Json::Type::Object) return fail("a target must be an object");
        int found = 0;
        for (const WhereName& n : kWheres) {
            const Json& id = j[n.name];
            if (id.isNull()) continue;
            ++found;
            g.where = n.where;
            if (id.type != Json::Type::String || !toGameId(id.text, g.id)) return fail(std::string("bad ID for \"") + n.name + "\"");
        }
        if (const Json& c = j["circle"]; !c.isNull()) {
            ++found;
            g.where = Where::Circle;
            if (c.type != Json::Type::Array || c.items.size() != 3) return fail("\"circle\" must be [x, y, radius]");
            for (size_t i = 0; i < 3; ++i) {
                if (c.items[i].type != Json::Type::Number || !(std::fabs(c.items[i].number) <= 1e6)) return fail("\"circle\" must be [x, y, radius]");
                g.circle[i] = float(c.items[i].number);
            }
            if (g.circle[2] <= 0) return fail("the radius of a circle must be above 0");
        }
        if (found != 1) return fail(found ? "a target may name only one thing" : "a target of an unknown kind");
        known(j, "a target", {"actor", "object", "place", "region", "circle", "done", "speak", "cure"});
        g.speak = j["speak"].type == Json::Type::Bool && j["speak"].number > 0;
        g.cure = j["cure"].type == Json::Type::Bool && j["cure"].number > 0;
        const Json& done = j["done"];
        if (done.isNull()) return true;
        if (done.type != Json::Type::Array) return condition(done, g, g.done);
        for (const Json& c : done.items)
            if (!condition(c, g, g.done)) return false;
        return !done.items.empty() || fail("\"done\" is an empty list");
    }

    bool step(const Json& j, Step& s) {
        const Json& list = j["targets"];
        if (list.type != Json::Type::Array) return fail("\"targets\" must be a list");
        for (const Json& t : list.items)
            if (!target(t, s.targets.emplace_back())) return false;
        const Json& need = j["need"];
        if (!need.isNull() && need.text != "all" && need.text != "any") return fail("\"need\" must be \"all\" or \"any\"");
        s.any = need.text == "any";
        return line(j["goal"], s.line);
    }

    bool entry(const Json& j, Entry& e) {
        if (j.type != Json::Type::Object) return fail("an entry must be an object");
        const Json& finishes = j["finishes"];
        if (!finishes.isNull() && finishes.type != Json::Type::Bool) return fail("\"finishes\" must be true or false");
        e.finishes = finishes.number != 0;
        const Json& part = j["part"];
        if (!part.isNull() && part.type != Json::Type::Bool) return fail("\"part\" must be true or false");
        e.part = part.number != 0;
        e.unsure = j["unsure"].text;
        const bool one = !j["targets"].isNull(), many = !j["steps"].isNull();
        if (one && many) return fail("give \"targets\" or \"steps\", not both");
        if (many) {
            known(j, "an entry", {"steps", "finishes", "part", "unsure"});
            if (j["steps"].type != Json::Type::Array || j["steps"].items.empty()) return fail("\"steps\" must be a list of steps");
            for (const Json& s : j["steps"].items) {
                if (s.type != Json::Type::Object) return fail("a step must be an object");
                known(s, "a step", {"targets", "need", "goal"});
                if (!step(s, e.steps.emplace_back())) return false;
                if (e.steps.back().targets.empty()) return fail("a step without targets");
            }
        } else if (one) {
            known(j, "an entry", {"targets", "need", "goal", "finishes", "part", "unsure"});
            if (!step(j, e.steps.emplace_back())) return false;
            if (e.steps.back().targets.empty()) e.steps.clear();  // knowingly nothing
        } else {
            known(j, "an entry", {"finishes", "part", "unsure"});
            if (!e.finishes && !e.part) return fail("no \"targets\" (write an empty list if there is nothing to point at)");
        }
        // Only the last step may wait for the journal: nothing after such a step would ever be reached.
        for (size_t i = 0; i + 1 < e.steps.size() || (e.finishes && i < e.steps.size()); ++i) {
            const Step& s = e.steps[i];
            const auto ends = [](const Goal& g) { return !g.done.empty(); };
            if (s.any ? std::none_of(s.targets.begin(), s.targets.end(), ends) : !std::all_of(s.targets.begin(), s.targets.end(), ends))
                return fail(e.finishes ? "\"finishes\" needs a \"done\" on its targets" : "a step before the last can never end: a target has no \"done\"");
        }
        return true;
    }
};

// "1" or "1, 10, 20".
bool indexList(const std::string& s, std::vector<int>& out) {
    size_t i = 0;
    const auto spaces = [&] { while (i < s.size() && s[i] == ' ') ++i; };
    for (;;) {
        spaces();
        int v = 0, digits = 0;
        for (; i < s.size() && s[i] >= '0' && s[i] <= '9' && digits < 7; ++i, ++digits) v = v * 10 + (s[i] - '0');
        if (!digits || digits >= 7) return false;
        out.push_back(v);
        spaces();
        if (i == s.size()) return true;
        if (s[i++] != ',') return false;
    }
}

}  // namespace

bool inPlace(std::string_view cell, std::string_view place) {
    return !place.empty() && toLowerAscii(cell.substr(0, place.size())) == toLowerAscii(place);
}

bool partOfPlace(std::string_view cell, std::string_view place) {
    return inPlace(cell, place) && (cell.size() == place.size() || cell[place.size()] == ',');
}

bool TargetFiles::add(std::string_view json, const std::string& source, Report& report) {
    Json root;
    size_t at = 0;
    if (!Json::parse(json, root, &at) || root.type != Json::Type::Object) {
        const auto line = 1 + std::count(json.begin(), json.begin() + ptrdiff_t(std::min(at, json.size())), '\n');
        report.push_back(source + ": refused: not valid JSON (near line " + std::to_string(line) + ")");
        return false;
    }
    int format = 0;
    if (!wholeNumber(root["format"], format)) {
        report.push_back(source + ": refused: no \"format\" number");
        return false;
    }
    if (format > kTargetFormat) {
        report.push_back(source + ": refused: format " + std::to_string(format) + " is newer than this game knows (" +
                         std::to_string(kTargetFormat) + ")");
        return false;
    }
    if (root["quests"].type != Json::Type::Object) {
        report.push_back(source + ": refused: no \"quests\"");
        return false;
    }
    for (const auto& f : root.fields)
        if (f.first != "format" && f.first != "quests" && f.first != "note")
            report.push_back(source + ": unknown field \"" + f.first + "\" ignored");

    std::set<std::pair<std::string, int>> seen;
    for (const auto& [name, quest] : root["quests"].fields) {
        std::string id;
        if (!toGameId(name, id) || quest.type != Json::Type::Object) {
            report.push_back(source + ": quest \"" + name + "\" skipped: bad ID or not an object");
            continue;
        }
        for (const auto& [key, value] : quest.fields) {
            if (key == "note") continue;
            const std::string label = source + ": " + name + " " + key + ": ";
            std::vector<int> indexes;
            Parser p;
            Entry e;
            e.source = source;
            if (!indexList(key, indexes)) p.fail("not a journal index");
            else p.entry(value, e);
            for (const std::string& w : p.warnings) report.push_back(label + w);
            if (!p.error.empty()) {
                report.push_back(label + "skipped: " + p.error);
                continue;
            }
            for (int index : indexes) {
                if (!seen.insert({id, index}).second)
                    report.push_back(label + "entry " + std::to_string(index) + " is given twice; the last one counts");
                entries_[id][index].push_back(e);
            }
        }
    }
    return true;
}

int TargetFiles::dropUnknown(const esm::WorldDatabase& db, const dialogue::DialogueDatabase& dialogue, Report& report) {
    std::vector<std::string> cells;
    for (const auto& [name, c] : db.interiors()) cells.push_back(name);
    for (const auto& [grid, c] : db.exteriors())
        if (!c.header.name.empty()) cells.push_back(c.header.name);
    const auto anyCell = [&](const std::string& place, bool (*fits)(std::string_view, std::string_view)) {
        return std::any_of(cells.begin(), cells.end(), [&](const std::string& c) { return fits(c, place); });
    };
    const auto actor = [&](const std::string& id) { const auto* b = db.findBase(id); return b && b->actor; };
    const auto isQuest = [&](const std::string& id) {
        const auto* t = dialogue.find(id);
        return t && t->type == dialogue::TopicType::Journal;
    };
    const auto missing = [&](const Entry& e) -> std::string {
        for (const Step& s : e.steps)
            for (const Goal& g : s.targets) {
                if (g.where == Where::Actor && !actor(g.id)) return "no person or creature \"" + g.id + "\"";
                if (g.where == Where::Object && (!db.findBase(g.id) || actor(g.id))) return "no object \"" + g.id + "\"";
                if (g.where == Where::Place && !anyCell(g.id, partOfPlace)) return "no place \"" + g.id + "\"";
                if (g.where == Where::Region && !db.findRegion(g.id)) return "no region \"" + g.id + "\"";
                for (const Condition& c : g.done) {
                    if ((c.test == Test::Spoken || c.test == Test::Dead) && !actor(c.id)) return "no person or creature \"" + c.id + "\"";
                    if ((c.test == Test::Carried || c.test == Test::Given || c.test == Test::Read) && !db.findItem(c.id)) return "no item \"" + c.id + "\"";
                    if (c.test == Test::Entered && !anyCell(c.id, inPlace)) return "no place \"" + c.id + "\"";
                    if (c.test == Test::Journal && !isQuest(c.id)) return "no quest \"" + c.id + "\"";
                }
            }
        return {};
    };
    int left = 0;
    for (auto q = entries_.begin(); q != entries_.end();) {
        if (!isQuest(q->first)) { q = entries_.erase(q); continue; }
        for (auto i = q->second.begin(); i != q->second.end();) {
            auto& list = i->second;
            list.erase(std::remove_if(list.begin(), list.end(), [&](const Entry& e) {
                const std::string why = missing(e);
                if (!why.empty()) report.push_back(e.source + ": " + q->first + " " + std::to_string(i->first) + ": skipped: " + why);
                return !why.empty();
            }), list.end());
            left += !list.empty();
            i = list.empty() ? q->second.erase(i) : std::next(i);
        }
        q = q->second.empty() ? entries_.erase(q) : std::next(q);
    }
    return left;
}

const Entry* TargetFiles::find(std::string_view quest, int index) const {
    const auto q = entries_.find(toLowerAscii(quest));
    if (q == entries_.end()) return nullptr;
    const auto i = q->second.find(index);
    return i == q->second.end() || i->second.empty() ? nullptr : &i->second.back();
}

Progress TargetFiles::progress(std::string_view quest, int index, const World& w) const {
    Progress p;
    p.entry = find(quest, index);
    if (!p.entry) return p;
    const std::string base = "goal|" + toLowerAscii(quest) + "|" + std::to_string(index) + "|";
    const auto known = [&](const std::string& key) {
        return (w.remembered && w.remembered(key)) || std::find(p.remember.begin(), p.remember.end(), key) != p.remember.end();
    };
    const auto count = [](const std::function<int(const std::string&)>& f, const std::string& id) { return f ? f(id) : 0; };

    // An item can only be given away after it was had; that counts from the moment the entry is written.
    for (const Step& s : p.entry->steps)
        for (const Goal& g : s.targets)
            for (const Condition& c : g.done)
                if (const std::string key = base + "had|" + c.id; c.test == Test::Given && count(w.carried, c.id) >= c.number && !known(key))
                    p.remember.push_back(key);

    const auto met = [&](const Condition& c) {
        bool now = false;
        switch (c.test) {
            case Test::Dead: return count(w.dead, c.id) >= c.number;
            case Test::Carried: return count(w.carried, c.id) >= c.number;
            case Test::Journal: {
                const int at = count(w.journal, c.id);
                return at >= c.number && (!c.below || at < c.below);
            }
            case Test::Spoken: now = !w.speaker.empty() && toLowerAscii(w.speaker) == c.id; break;
            case Test::Read: now = !w.book.empty() && toLowerAscii(w.book) == c.id; break;
            case Test::Entered: now = inPlace(w.cell, c.id); break;
            case Test::Given: now = known(base + "had|" + c.id) && count(w.carried, c.id) < c.number; break;
        }
        // These pass, so they are kept: once done, done.
        const std::string key = base + testName(c.test) + "|" + c.id;
        if (known(key)) return true;
        if (now) p.remember.push_back(key);
        return now;
    };

    // The dead are not pointed at, unless what they carried is still wanted.
    const auto gone = [&](const Goal& g) {
        if (g.where != Where::Actor) return false;
        int all = 1;
        for (const Condition& c : g.done) {
            if (c.test == Test::Carried) return false;
            if (c.test == Test::Dead && c.id == g.id) all = c.number;
        }
        return count(w.dead, g.id) >= all;
    };

    for (const Step& s : p.entry->steps) {
        std::vector<const Goal*> open;
        bool one = false, waiting = false;
        for (const Goal& g : s.targets) {
            bool done = false;
            for (const Condition& c : g.done) done |= met(c);
            one |= done;
            if (!done && !gone(g)) open.push_back(&g);
            waiting |= !done;
        }
        if (s.any ? one : !waiting) continue;
        p.step = &s;
        p.targets = std::move(open);
        return p;
    }
    p.finished = p.entry->finishes;
    return p;
}

}  // namespace ash::quest
