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

void Targets::build(const esm::WorldDatabase& db, const dialogue::DialogueDatabase& dialogue) {
    advances_.clear();
    places_.clear();
    doors_.clear();
    outdoors_.clear();

    const auto addRefs = [&](const esm::MergedCell& cell, const std::string& name) {
        for (const esm::PlacedRef& p : cell.refs) {
            places_[esm::toLowerAscii(p.ref.baseId)].push_back({name, p.ref.pos});
            if (p.ref.door)
                doors_[name].push_back({p.ref.pos, esm::toLowerAscii(p.ref.door->cell), p.ref.door->pos});
        }
    };
    for (const auto& [name, cell] : db.interiors()) addRefs(cell, name);
    for (const auto& [grid, cell] : db.exteriors()) {
        addRefs(cell, std::string());
        outdoors_.push_back({esm::toLowerAscii(cell.header.name), esm::toLowerAscii(cell.header.region), grid.first, grid.second});
    }

    for (const dialogue::Topic& topic : dialogue.topics()) {
        if (topic.type == dialogue::TopicType::Journal) continue;
        for (const dialogue::Response& r : topic.responses) {
            if (r.actor.empty() || r.result.empty()) continue;  // only a named speaker gives a place
            std::string needs;
            for (const dialogue::Condition& c : r.conditions)
                if (c.kind == dialogue::ConditionKind::Item && c.value() >= 0 &&
                    (c.op == dialogue::CompareOp::Greater || c.op == dialogue::CompareOp::GreaterEqual) &&
                    (c.value() > 0 || c.op == dialogue::CompareOp::Greater))
                    needs = esm::toLowerAscii(c.name);
            for (const auto& [quest, stage] : journalCalls(r.result))
                advances_[quest].push_back({stage, true, {TargetKind::Actor, esm::toLowerAscii(r.actor)}, needs});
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
        for (const auto& [quest, stage] : calls) advances_[quest].push_back({stage, false, who, {}});
    }
}

int Targets::addOverrides(std::string_view text) {
    int n = 0;
    forEachLine(text, [&](std::string_view line) {
        const size_t hash = line.find('#');
        const std::vector<std::string> w = wordsOf(line.substr(0, hash));
        if (w.size() < 3) return;
        const std::string kind = esm::toLowerAscii(w[2]);
        Target t;
        if (kind == "none") t.kind = TargetKind::None;
        else if (w.size() < 4) return;
        else if (kind == "actor") t = {TargetKind::Actor, esm::toLowerAscii(w[3])};
        else if (kind == "object") t = {TargetKind::Object, esm::toLowerAscii(w[3])};
        else if (kind == "area") t = {TargetKind::Area, w[3]};
        else return;
        overrides_[esm::toLowerAscii(w[0])][std::atoi(w[1].c_str())].push_back(t);
        ++n;
    });
    return n;
}

Target Targets::next(std::string_view quest, int stage, const std::function<bool(const std::string&)>& have,
                     const std::function<bool(const std::string&)>& dead) const {
    const std::string key = esm::toLowerAscii(quest);
    if (const auto q = overrides_.find(key); q != overrides_.end())
        if (const auto s = q->second.find(stage); s != q->second.end())
            for (const Target& o : s->second)
                if (o.kind != TargetKind::Actor || !dead || !dead(o.id)) return o;  // all dead: on to the next step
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

std::optional<Place> Targets::locate(std::string_view id) const {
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
    const std::string start = esm::toLowerAscii(from);
    if (start == to.cell) return to;
    // Breadth first through the doors; remember the first door of each path.
    std::set<std::string> seen{start};
    std::deque<std::pair<std::string, std::optional<Place>>> open{{start, std::nullopt}};
    while (!open.empty()) {
        const auto [cell, first] = open.front();
        open.pop_front();
        const auto d = doors_.find(cell);
        if (d == doors_.end()) continue;
        for (const Door& door : d->second) {
            const Place step = first ? *first : Place{cell, door.pos};
            if (door.to == to.cell) return step;
            if (seen.insert(door.to).second) open.push_back({door.to, step});
        }
    }
    return std::nullopt;
}

}  // namespace ash::quest
