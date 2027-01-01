#include "ash/quest/Wording.h"

#include <algorithm>
#include <cctype>

namespace ash::quest {

namespace {

using esm::toLowerAscii;

const Condition* find(const Goal& g, Test test) {
    for (const Condition& c : g.done)
        if (c.test == test) return &c;
    return nullptr;
}

std::string nameOf(const std::string& id, const esm::WorldDatabase& db) {
    const esm::BaseObject* b = db.findBase(id);
    return b && !b->name.empty() ? b->name : std::string();
}

bool isPerson(const std::string& id, const esm::WorldDatabase& db) {
    const esm::BaseObject* b = db.findBase(id);
    return b && b->type == esm::BaseType::Npc;
}

// "the Dwemer Tube", "3 Muck", but "Sunder" and "Lord's Mail".
std::string thing(const std::string& id, int number, const esm::WorldDatabase& db) {
    const std::string name = nameOf(id, db);
    if (name.empty()) return "what is asked for";
    if (number > 1) return std::to_string(number) + " " + name;
    const std::string low = toLowerAscii(name);
    const size_t space = name.find(' ');
    if (space == std::string::npos || low.rfind("the ", 0) == 0 || low.rfind("a ", 0) == 0) return name;
    if (low.find("'s ") != std::string::npos || low.find("' ") != std::string::npos) return name;  // someone's
    return "the " + name;
}

// The person, or "the" creature unless its name is its own (Vivec).
std::string who(const std::string& id, int number, const esm::WorldDatabase& db, const Targets& places) {
    const std::string name = nameOf(id, db);
    if (name.empty()) return "them";
    if (number > 1) return std::to_string(number) + " " + name;
    if (isPerson(id, db)) return name;
    const esm::BaseObject* b = db.findBase(id);
    std::string low = toLowerAscii(name), key = toLowerAscii(b->id);
    std::replace(key.begin(), key.end(), '_', ' ');
    const bool own = low.rfind("the ", 0) == 0 || (places.placements(id).size() == 1 && (key == low || (low.find(' ') == std::string::npos && key.find(low) != std::string::npos)));
    return own ? name : "the " + name;
}

// A place's name as its cells spell it.
std::string placeName(const std::string& id, const esm::WorldDatabase& db) {
    if (const esm::MergedCell* c = db.findInterior(id)) return c->header.name;
    for (const auto& [at, c] : db.exteriors())
        if (partOfPlace(c.header.name, id)) return c.header.name.substr(0, id.size());
    for (const auto& [key, c] : db.interiors())
        if (partOfPlace(c.header.name, id)) return c.header.name.substr(0, id.size());
    return id;
}

std::string regionName(const std::string& id, const esm::WorldDatabase& db) {
    const esm::Region* r = db.findRegion(id);
    std::string name = r ? r->name : id;
    if (toLowerAscii(name).rfind("the ", 0) != 0) name = "the " + name;
    return name;
}

// " in Balmora, Guild of Mages", or "" when the player is there, it stands in several places or the place has no name.
std::string address(const std::string& id, const esm::WorldDatabase& db, const Targets& places, const std::string& cell) {
    const std::vector<Place>& all = places.placements(id);
    if (all.empty()) return {};
    for (const Place& p : all)
        if (p.cell != all[0].cell) return {};
    std::string home = all[0].home;
    if (all[0].cell.empty()) {
        const size_t comma = home.find(',');
        if (comma == std::string::npos) return {};
        const esm::MergedCell* c = db.findExterior(std::atoi(home.c_str()), std::atoi(home.c_str() + comma + 1));
        if (!c) return {};
        for (const Place& p : all)
            if (p.home != home && all.size() > 1) return {};
        if (c->header.name.empty()) return c->header.region.empty() ? std::string() : " in " + regionName(c->header.region, db);
        home = c->header.name;
        return " in " + home;
    }
    if (all[0].cell == cell) return {};
    if (const size_t plain = home.rfind(", Interior"); plain != std::string::npos && plain + 10 == home.size()) home.resize(plain);
    return " in " + home;
}

std::string whereOf(const Goal& g, const esm::WorldDatabase& db) {
    if (g.where == Where::Circle) return "the marked area";
    return g.where == Where::Region ? regionName(g.id, db) : placeName(g.id, db);
}

std::string joined(const std::vector<std::string>& parts, const char* last) {
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) out += (i == 0 ? "" : i + 1 == parts.size() ? last : ", ") + parts[i];
    return out;
}

}  // namespace

std::string goalLine(const Entry& entry, const Step& step, const std::vector<const Goal*>& open, const esm::WorldDatabase& db,
                     const Targets& places, const std::string& cell, const std::string& quest, int stage) {
    if (!step.line.empty()) return step.line;
    // What the steps before this one had the player fetch is what they now bring.
    std::vector<std::string> fetched;
    for (const Step& s : entry.steps) {
        if (&s == &step) break;
        fetched.clear();
        for (const Goal& g : s.targets)
            if (const Condition* c = find(g, Test::Carried))
                if (std::string t = thing(c->id, c->number, db); std::find(fetched.begin(), fetched.end(), t) == fetched.end()) fetched.push_back(std::move(t));
    }
    if (fetched.size() > 2) fetched = {"what you have found"};

    struct Part { std::string verb, what, where, tail, about; };
    std::vector<Part> parts;
    for (const Goal* g : open) {
        Part p;
        const Condition *dead = g->speak || g->cure ? nullptr : find(*g, Test::Dead), *carried = find(*g, Test::Carried), *given = find(*g, Test::Given), *spoken = find(*g, Test::Spoken);
        const bool inside = !cell.empty() && g->where == Where::Place && partOfPlace(cell, g->id);
        if (g->where == Where::Actor) {
            p.where = address(g->id, db, places, cell);
            const std::string name = who(g->id, 1, db, places);
            const std::string about = quest.empty() || dead ? std::string() : places.about(g->id, quest, stage, g->done);
            if (g->cure) p.verb = "Cure ", p.what = name;
            else if (dead && dead->id == g->id) p.verb = "Kill ", p.what = who(g->id, dead->number, db, places);
            else if (dead) p.verb = "Kill ", p.what = who(dead->id, dead->number, db, places);
            else if (carried) p.verb = "Get ", p.what = thing(carried->id, carried->number, db), p.tail = " from " + name;
            else if (given) p.verb = "Give ", p.what = thing(given->id, given->number, db), p.tail = " to " + name;
            else if (!spoken && !fetched.empty()) p.verb = "Take ", p.what = joined(fetched, " and "), p.tail = " to " + name, p.about = about.empty() ? "" : " and ask about " + about;
            else if (!about.empty()) p.verb = "Ask ", p.what = name, p.about = " about " + about;
            else p.verb = isPerson(g->id, db) || spoken || name.rfind("the ", 0) != 0 ? "Speak to " : "Find ", p.what = name;
        } else if (g->where == Where::Object) {
            p.where = address(g->id, db, places, cell);
            const esm::BaseObject* b = db.findBase(g->id);
            const bool item = b && b->item, holds = b && b->type == esm::BaseType::Container;
            if (carried) {
                p.verb = "Get ", p.what = thing(carried->id, carried->number, db);
                if (carried->id != g->id && !nameOf(g->id, db).empty()) p.tail = " from " + thing(g->id, 1, db);
            } else if (given) p.verb = "Leave ", p.what = thing(given->id, given->number, db), p.tail = " at " + thing(g->id, 1, db);
            else if (dead) p.verb = "Kill ", p.what = who(dead->id, dead->number, db, places);
            else if (nameOf(g->id, db).empty()) p.verb = "Go to ", p.what = "the marked spot";
            else p.verb = item ? "Get " : holds ? "Look in " : "Go to ", p.what = thing(g->id, 1, db);
        } else {
            const std::string where = whereOf(*g, db);
            const std::string in = inside ? std::string() : " in " + where;
            if (dead) p.verb = "Kill ", p.what = who(dead->id, dead->number, db, places), p.where = in;
            else if (carried) p.verb = "Find ", p.what = thing(carried->id, carried->number, db), p.where = in;
            else if (spoken) p.verb = "Speak to ", p.what = who(spoken->id, 1, db, places), p.where = in;
            else if (g->where == Where::Place && g->done.empty()) p.verb = inside ? "Look around here" : "Look around in ", p.what = inside ? "" : where;
            else if (g->where == Where::Place) p.verb = "Go to ", p.what = where;
            else p.verb = "Search ", p.what = where;
        }
        parts.push_back(std::move(p));
    }
    if (parts.empty()) return {};
    // The same thing asked of several is said once: "Speak to A, B and C".
    const char* last = step.any ? " or " : " and ";
    std::vector<std::string> lines;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (parts[i].verb.empty()) continue;
        std::vector<std::string> what{parts[i].what + parts[i].tail};
        std::vector<std::string> where{parts[i].where};
        for (size_t j = i + 1; j < parts.size(); ++j)
            if (parts[j].verb == parts[i].verb && parts[j].tail == parts[i].tail && parts[j].about == parts[i].about) {
                if (std::string w = parts[j].what + parts[j].tail; std::find(what.begin(), what.end(), w) == what.end()) what.push_back(std::move(w));
                where.push_back(parts[j].where);
                parts[j].verb.clear();
            }
        const bool together = std::all_of(where.begin(), where.end(), [&](const std::string& w) { return w == where[0]; });
        // In different places each is said with its own, or the line reads as if they were all where the last one is; who is here comes last.
        if (!together && what.size() <= 3 && what.size() == where.size()) {
            std::vector<std::string> away, here;
            for (size_t k = 0; k < what.size(); ++k) (where[k].empty() ? here : away).push_back(what[k] + where[k]);
            what = away;
            what.insert(what.end(), here.begin(), here.end());
            // The places have commas of their own.
            if (what.size() == 3) what = {what[0] + "; " + what[1] + ";" + last + what[2]};
        }
        std::string line = parts[i].verb;
        line += what.size() > 4 ? joined({what[0], what[1], what[2], std::to_string(what.size() - 3) + " more"}, last) : joined(what, last);
        if (together) line += where[0];
        line += parts[i].about;
        lines.push_back(std::move(line));
    }
    std::string out = lines[0];
    for (size_t i = 1; i < lines.size() && i < 3; ++i) {
        std::string next = lines[i];
        next[0] = char(std::tolower(static_cast<unsigned char>(next[0])));
        out += (step.any ? ", or " : i + 1 == lines.size() ? " and " : ", ") + next;
    }
    return esm::toUtf8(out);
}

}  // namespace ash::quest
