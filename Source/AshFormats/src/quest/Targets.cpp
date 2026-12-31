#include "ash/quest/Targets.h"

#include "ash/script/Script.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <set>

namespace ash::quest {
namespace {

// Words of one line; spaces, commas and tabs separate, quotes group, ; starts a comment.
std::vector<std::string> wordsOf(std::string_view line) {
    std::vector<std::string> out;
    std::string word;
    bool quoted = false;
    for (char c : line) {
        if (c == '"') { quoted = !quoted; continue; }
        if (!quoted && c == ';') break;
        if (!quoted && (c == ' ' || c == ',' || c == '\t' || c == '\r')) {
            if (!word.empty()) out.push_back(std::move(word));
            word.clear();
            continue;
        }
        word += c;
    }
    if (!word.empty()) out.push_back(std::move(word));
    return out;
}

template <class Fn>
void forEachLine(std::string_view text, Fn&& fn) {
    while (!text.empty()) {
        const size_t end = text.find('\n');
        fn(text.substr(0, end));
        if (end == std::string_view::npos) break;
        text.remove_prefix(end + 1);
    }
}

}  // namespace

std::vector<std::pair<std::string, int>> journalCalls(std::string_view source) {
    std::vector<std::pair<std::string, int>> out;
    forEachLine(source, [&](std::string_view line) {
        const std::vector<std::string> w = wordsOf(line);
        for (size_t i = 0; i + 2 < w.size(); ++i)
            if (const std::string f = esm::toLowerAscii(w[i]); f == "journal" || f.ends_with("->journal"))
                out.emplace_back(esm::toLowerAscii(w[i + 1]), std::atoi(w[i + 2].c_str()));
    });
    return out;
}

std::vector<Targets::Door> Targets::journeys(const esm::WorldDatabase& db, std::string_view source) {
    std::vector<Door> out;
    forEachLine(source, [&](std::string_view line) {
        const std::vector<std::string> w = wordsOf(line);
        if (w.size() < 6 || esm::toLowerAscii(w[0]) != "player->positioncell") return;
        Door d;
        for (size_t i = 0; i < 3; ++i) d.arrive[i] = std::strtof(w[i + 1].c_str(), nullptr);
        d.to = esm::toLowerAscii(w[5]);
        if (!db.interiors().count(d.to)) d.to.clear();  // the name of a place outdoors
        out.push_back(std::move(d));
    });
    return out;
}

void Targets::build(const esm::WorldDatabase& db, const dialogue::DialogueDatabase& dialogue) {
    advances_.clear();
    answers_.clear();
    places_.clear();
    doors_.clear();
    passages_.clear();
    routes_.clear();
    outdoors_.clear();

    const auto addRefs = [&](const esm::MergedCell& cell, const std::string& name, const std::string& home) {
        for (const esm::PlacedRef& p : cell.refs) {
            places_[esm::toLowerAscii(p.ref.baseId)].push_back({name, p.ref.pos, home, p.ref.refNum});
            if (p.ref.door)
                doors_[name].push_back({p.ref.pos, esm::toLowerAscii(p.ref.door->cell), p.ref.door->pos, p.ref.lockLevel.value_or(0) > 0});
        }
    };
    for (const auto& [name, cell] : db.interiors()) addRefs(cell, name, cell.header.name);
    for (const auto& [grid, cell] : db.exteriors()) {
        addRefs(cell, std::string(), std::to_string(grid.first) + "," + std::to_string(grid.second));
        outdoors_.push_back({esm::toLowerAscii(cell.header.name), esm::toLowerAscii(cell.header.region), grid.first, grid.second});
    }

    for (const dialogue::Topic& topic : dialogue.topics()) {
        if (topic.type == dialogue::TopicType::Journal) continue;
        for (const dialogue::Response& r : topic.responses) {
            if (!r.actor.empty() && topic.type == dialogue::TopicType::Topic) {
                Answer a{topic.id, {}};
                for (const dialogue::Condition& c : r.conditions)
                    if (c.kind == dialogue::ConditionKind::Journal) a.gates.push_back({esm::toLowerAscii(c.name), c.op, c.value()});
                if (!a.gates.empty()) answers_[esm::toLowerAscii(r.actor)].push_back(std::move(a));
            }
            if (r.actor.empty() || r.result.empty()) continue;  // only a named speaker gives a place
            std::string needs;
            for (const dialogue::Condition& c : r.conditions)
                if (c.kind == dialogue::ConditionKind::Item && c.value() >= 0 &&
                    (c.op == dialogue::CompareOp::Greater || c.op == dialogue::CompareOp::GreaterEqual) &&
                    (c.value() > 0 || c.op == dialogue::CompareOp::Greater))
                    needs = esm::toLowerAscii(c.name);
            for (const auto& [quest, stage] : journalCalls(r.result))
            {
                Advance a{stage, true, {TargetKind::Actor, esm::toLowerAscii(r.actor)}, needs, {}, {}};
                if (topic.type == dialogue::TopicType::Topic) a.topic = topic.id;
                for (const dialogue::Condition& c : r.conditions)
                    if (c.kind == dialogue::ConditionKind::Journal) a.gates.push_back({esm::toLowerAscii(c.name), c.op, c.value()});
                advances_[quest].push_back(std::move(a));
            }
        }
    }

    // Scripts: the objects that run each one.
    std::map<std::string, std::vector<const esm::BaseObject*>> users;
    for (const auto& [key, base] : db.baseObjects())
        if (!base.script.empty()) users[esm::toLowerAscii(base.script)].push_back(&base);
    for (const auto& [key, rec] : db.scripts()) {
        const auto calls = journalCalls(rec.source);
        const auto it = users.find(key);
        if (calls.empty() || it == users.end() || it->second.size() != 1) continue;
        const esm::BaseObject& base = *it->second.front();
        const Target who{base.actor ? TargetKind::Actor : TargetKind::Object, esm::toLowerAscii(base.id)};
        for (const auto& [quest, stage] : calls) advances_[quest].push_back({stage, false, who, {}, {}, {}});
    }

    // Who or what takes the player elsewhere: a named speaker whose answer does it or starts the script that does, and
    // things that stand in the world and run such a script.
    const auto addPassages = [&](const std::string& id, const std::vector<Door>& to) {
        for (const Place& at : placements(id))
            for (Door d : to) {
                d.pos = at.pos;
                passages_[at.cell].push_back(std::move(d));
            }
    };
    std::map<std::string, std::vector<Door>> carries;  // script -> where it takes the player
    for (const auto& [key, rec] : db.scripts())
        if (auto to = journeys(db, rec.source); !to.empty()) carries[key] = std::move(to);
    for (const auto& [script, to] : carries)
        if (const auto it = users.find(script); it != users.end())
            for (const esm::BaseObject* base : it->second)
                if (!base->item) addPassages(base->id, to);  // (a thing in the pack stands nowhere)
    for (const dialogue::Topic& topic : dialogue.topics())
        for (const dialogue::Response& r : topic.responses) {
            if (r.actor.empty() || r.result.empty()) continue;
            addPassages(r.actor, journeys(db, r.result));
            forEachLine(r.result, [&](std::string_view line) {
                const std::vector<std::string> w = wordsOf(line);
                if (w.size() < 2 || esm::toLowerAscii(w[0]) != "startscript") return;
                if (const auto it = carries.find(esm::toLowerAscii(w[1])); it != carries.end()) addPassages(r.actor, it->second);
            });
        }
}

Target Targets::next(std::string_view quest, int stage, const std::function<bool(const std::string&)>& have) const {
    const std::string key = esm::toLowerAscii(quest);
    const auto it = advances_.find(key);
    if (it == advances_.end()) return {};
    // The lowest later stage; a conversation is preferred to a script for the same one.
    const Advance* best = nullptr;
    for (const Advance& a : it->second)
        if (a.stage > stage && (!best || a.stage < best->stage || (a.stage == best->stage && a.fromDialogue && !best->fromDialogue)))
            best = &a;
    if (!best) return {};
    if (!best->needs.empty() && !have(best->needs) && places_.count(best->needs))
        return {TargetKind::Object, best->needs};
    return best->who;
}

std::string Targets::about(std::string_view speaker, std::string_view quest, int stage, const std::vector<Condition>& done) const {
    const std::string who = esm::toLowerAscii(speaker), mine = esm::toLowerAscii(quest);
    const auto open = [&](const auto& a) {
        for (const Advance::Gate& g : a.gates) {
            if (g.quest != mine) continue;
            const double at = stage;
            using Op = dialogue::CompareOp;
            const bool holds = g.op == Op::Equal ? at == g.value : g.op == Op::NotEqual ? at != g.value : g.op == Op::Greater ? at > g.value
                             : g.op == Op::GreaterEqual ? at >= g.value : g.op == Op::Less ? at < g.value : at <= g.value;
            if (!holds) return false;
        }
        return true;
    };
    // The next stage this speaker can bring, and by which topics. A greeting that does it needs no asking.
    const auto ask = [&](const std::string& of, int from) -> std::string {
        const auto it = advances_.find(of);
        if (it == advances_.end()) return {};
        int next = 0;
        std::vector<std::string> topics;
        bool greets = false;
        for (const Advance& a : it->second) {
            if (!a.fromDialogue || a.who.id != who || a.stage < from || !open(a)) continue;
            if (!next || a.stage < next) next = a.stage, topics.clear(), greets = false;
            if (a.stage != next) continue;
            if (a.topic.empty()) greets = true;
            else if (std::find(topics.begin(), topics.end(), a.topic) == topics.end()) topics.push_back(a.topic);
        }
        if (greets || topics.empty() || topics.size() > 2) return {};
        return "\"" + topics[0] + "\"" + (topics.size() > 1 ? " or \"" + topics[1] + "\"" : "");
    };
    for (const Condition& c : done) {
        if (c.test == Test::Spoken) return {};  // that they are spoken to is all that is asked
        if (c.test == Test::Journal)
            if (std::string t = ask(c.id, c.number); !t.empty()) return t;
    }
    if (std::string t = ask(mine, stage + 1); !t.empty()) return t;
    // They do not write the journal themselves: what they have to say only since it stands where it does.
    const auto known = answers_.find(who);
    if (known == answers_.end()) return {};
    if (const auto it = advances_.find(mine); it != advances_.end())
        for (const Advance& a : it->second)
            if (a.fromDialogue && a.topic.empty() && a.who.id == who && a.stage > stage && open(a)) return {};  // a greeting of theirs does it
    std::vector<std::string> topics;
    for (const Answer& a : known->second) {
        bool now = false;
        for (const Advance::Gate& g : a.gates)
            now |= g.quest == mine && g.value > 0 && (g.op == dialogue::CompareOp::Equal || g.op == dialogue::CompareOp::GreaterEqual || g.op == dialogue::CompareOp::Greater) && g.value + (g.op == dialogue::CompareOp::Greater ? 1 : 0) == stage;
        if (now && open(a) && std::find(topics.begin(), topics.end(), a.topic) == topics.end()) topics.push_back(a.topic);
    }
    if (topics.empty() || topics.size() > 2) return {};
    return "\"" + topics[0] + "\"" + (topics.size() > 1 ? " or \"" + topics[1] + "\"" : "");
}


std::optional<Place> Targets::locate(
std::string_view id) const {
    const auto it = places_.find(esm::toLowerAscii(id));
    if (it == places_.end() || it->second.empty()) return std::nullopt;
    return it->second.front();
}

const std::vector<Place>& Targets::placements(std::string_view id) const {
    static const std::vector<Place> none;
    const auto it = places_.find(esm::toLowerAscii(id));
    return it == places_.end() ? none : it->second;
}

Targets::Spot Targets::spot(const Goal& goal) const {
    Spot s;
    if (goal.where == Where::Actor || goal.where == Where::Object) {
        s.places = placements(goal.id);
        return s;
    }
    if (goal.where == Where::Circle) {
        s.places.push_back({std::string(), {goal.circle[0], goal.circle[1], 0.f}});
        s.radius = goal.circle[2];
        return s;
    }
    // Outdoors: a circle around the cells of that name or region.
    std::vector<const Outdoor*> cells;
    for (const Outdoor& o : outdoors_)
        if (goal.where == Where::Region ? o.region == goal.id : partOfPlace(o.name, goal.id)) cells.push_back(&o);
    if (!cells.empty()) {
        constexpr float kCell = 8192.f;
        float x = 0, y = 0;
        for (const Outdoor* o : cells) x += (float(o->x) + 0.5f) * kCell, y += (float(o->y) + 0.5f) * kCell;
        x /= float(cells.size());
        y /= float(cells.size());
        for (const Outdoor* o : cells)
            s.radius = std::max(s.radius, std::hypot((float(o->x) + 0.5f) * kCell - x, (float(o->y) + 0.5f) * kCell - y) + kCell * 0.5f);
        s.places.push_back({std::string(), {x, y, 0.f}});
        return s;
    }
    if (goal.where == Where::Region) return s;
    // Indoors: where its doors let you in; route() then leads to the first.
    for (const auto& [from, doors] : doors_)
        for (const Door& d : doors)
            if (partOfPlace(d.to, goal.id) && !partOfPlace(from, goal.id)) s.places.push_back({d.to, d.arrive});
    return s;
}

std::optional<Place> Targets::route(std::string_view from, const Place& to) const {
    if (esm::toLowerAscii(from) == to.cell) return to;
    const std::vector<Place>& all = starts(from, to);
    return all.empty() ? std::nullopt : std::optional<Place>(all.front());
}

const std::vector<Place>& Targets::starts(std::string_view from, const Place& to) const {
    const std::string start = esm::toLowerAscii(from);
    const auto [it, fresh] = routes_.try_emplace({start, to.cell});
    if (fresh && start != to.cell) {
        it->second = search(start, to.cell, false);
        if (it->second.empty()) it->second = search(start, to.cell, true);
    }
    return it->second;
}

std::vector<Place> Targets::search(const std::string& from, const std::string& to, bool passages) const {
    // The cheapest way through the doors, with the first doors of all that cost the same.
    constexpr int kLocked = 6;  // doors that a locked one is worth (I)
    struct Way { int cost; std::vector<Place> first; };
    std::map<std::string, Way> ways{{from, {0, {}}}};
    std::set<std::pair<int, std::string>> open{{0, from}};
    while (!open.empty()) {
        const auto [cost, cell] = *open.begin();
        open.erase(open.begin());
        const std::vector<Place> first = ways[cell].first;
        if (cell == to) return first;
        for (const auto* kind : {&doors_, &passages_}) {
            if (kind == &passages_ && !passages) continue;
            const auto d = kind->find(cell);
            if (d == kind->end()) continue;
            for (const Door& door : d->second) {
                const int next = cost + (door.locked ? kLocked : 1);
                const auto [w, fresh] = ways.try_emplace(door.to, Way{next, {}});
                if (!fresh && next > w->second.cost) continue;
                if (!fresh && next < w->second.cost) {
                    open.erase({w->second.cost, door.to});
                    w->second = {next, {}};
                }
                open.insert({next, door.to});
                std::vector<Place>& into = w->second.first;
                for (const Place& p : cell == from ? std::vector<Place>{{cell, door.pos}} : first)
                    if (std::none_of(into.begin(), into.end(), [&](const Place& o) { return o.pos == p.pos; })) into.push_back(p);
            }
        }
    }
    return {};
}

}  // namespace ash::quest
