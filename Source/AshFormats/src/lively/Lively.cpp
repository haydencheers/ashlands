#include "ash/lively/Lively.h"

#include "ash/esm/Ground.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/pack/Json.h"
#include "ash/quest/TargetFile.h"
#include "ash/quest/Targets.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <set>

namespace ash::lively {
namespace {
using pack::Json;
constexpr float kCell = 8192.f;
constexpr const char* kWeathers[] = {"clear", "cloudy", "foggy", "overcast", "rain", "thunder", "ash", "blight", "snow", "blizzard"};

// What is wrong with an entry, or nothing. The first problem is enough: the entry is left out.
struct Reader {
    std::string wrong;
    void bad(const std::string& what) { if (wrong.empty()) wrong = what; }

    void onlyFields(const Json& o, std::initializer_list<std::string_view> known, const char* where) {
        for (const auto& [k, v] : o.fields)
            if (k != "note" && std::find(known.begin(), known.end(), k) == known.end()) bad("unknown field \"" + k + "\"" + where);
    }
    std::string text(const Json& v, const char* what) {
        if (v.type != Json::Type::String || v.text.empty()) { bad(std::string(what) + " is not a text"); return {}; }
        return esm::toLowerAscii(v.text);
    }
    std::vector<std::string> texts(const Json& v, const char* what) {
        std::vector<std::string> out;
        if (v.type != Json::Type::Array || v.items.empty()) bad(std::string(what) + " is not a list");
        for (const Json& i : v.items) out.push_back(text(i, what));
        return out;
    }
    float number(const Json& v, float least, float most, const char* what) {
        if (v.type != Json::Type::Number || !(v.number >= least && v.number <= most)) { bad(std::string(what) + " is out of range"); return least; }
        return float(v.number);
    }
    std::pair<float, float> two(const Json& v, float least, float most, const char* what) {
        if (v.type != Json::Type::Array || v.items.size() != 2) { bad(std::string(what) + " is not a pair of numbers"); return {least, least}; }
        return {number(v.items[0], least, most, what), number(v.items[1], least, most, what)};
    }
    Range range(const Json& v, int least, int most, const char* what) {
        const auto [a, b] = two(v, float(least), float(most), what);
        if (a > b || a != std::floor(a) || b != std::floor(b)) bad(std::string(what) + " is not [least, most]");
        return {int(a), int(b)};
    }
};

Enemies readEnemies(const Json& j, Reader& r) {
    Enemies e;
    if (j.type != Json::Type::Object) { r.bad("not an object"); return e; }
    r.onlyFields(j, {"id", "regions", "list", "creatures", "perCell", "group", "hours", "weather", "clear", "returnsAfterDays"}, "");
    e.id = r.text(j["id"], "id");
    if (e.id.find_first_of("\t\n") != std::string::npos) r.bad("id has a tab or a line break");
    e.regions = r.texts(j["regions"], "regions");
    if (j["list"].isNull() == j["creatures"].isNull()) r.bad("needs either list or creatures");
    if (!j["list"].isNull()) e.list = r.text(j["list"], "list");
    if (!j["creatures"].isNull()) {
        if (j["creatures"].type != Json::Type::Array || j["creatures"].items.empty()) r.bad("creatures is not a list");
        for (const Json& c : j["creatures"].items) {
            if (c.type == Json::Type::String) { e.creatures.emplace_back(r.text(c, "creatures"), 1); continue; }
            if (c.type != Json::Type::Array || c.items.size() != 2) { r.bad("creatures has something that is neither an id nor [id, share]"); continue; }
            const std::string id = r.text(c.items[0], "creatures");  // in this order: the first problem is the one told
            e.creatures.emplace_back(id, int(r.number(c.items[1], 1, 1000, "a share")));
        }
    }
    e.perCell = r.range(j["perCell"], 0, kMostPerCell, "perCell");
    e.group = r.range(j["group"], 1, kMostInGroup, "group");
    if (!j["hours"].isNull()) std::tie(e.from, e.to) = r.two(j["hours"], 0, 24, "hours");
    if (!j["weather"].isNull())
        for (const std::string& w : r.texts(j["weather"], "weather")) {
            if (w == "any") { e.weather.clear(); break; }
            if (std::find(std::begin(kWeathers), std::end(kWeathers), w) == std::end(kWeathers)) r.bad("unknown weather \"" + w + "\"");
            e.weather.push_back(w);
        }
    if (const Json& c = j["clear"]; !c.isNull()) {
        if (c.type != Json::Type::Object) r.bad("clear is not an object");
        r.onlyFields(c, {"doors", "towns", "people", "player", "quests"}, " in clear");
        const auto metres = [&](const char* what, float& to) { if (!c[what].isNull()) to = r.number(c[what], 0, 1000, what); };
        metres("doors", e.clear.doors);
        metres("towns", e.clear.towns);
        metres("people", e.clear.people);
        metres("player", e.clear.player);
        metres("quests", e.clear.quests);
    }
    if (!j["returnsAfterDays"].isNull()) e.returnsAfterDays = r.number(j["returnsAfterDays"], 0.25f, 10000, "returnsAfterDays");
    return e;
}

float away(const nav::Point& a, const nav::Point& b) { return std::hypot(a[0] - b[0], a[1] - b[1]); }
float part(items::Rng& rng) { return float(rng.below(1 << 20)) / float(1 << 20); }  // 0 to 1
int rollRange(const Range& r, items::Rng& rng) { return r.least + rng.below(r.most - r.least + 1); }
}  // namespace

bool readPlugin(std::string_view json, Plugin& out, std::string& err) {
    out = {};
    if (json.substr(0, 3) == "\xEF\xBB\xBF") json.remove_prefix(3);
    Json root;
    if (!Json::parse(json, root) || root.type != Json::Type::Object) { err = "plugin.json is not valid JSON"; return false; }
    if (root["format"].type != Json::Type::Number || root["format"].number != kPluginFormat) {
        err = "made for another version of the game (plugin format is not 1)";
        return false;
    }
    out.id = esm::toLowerAscii(root["id"].text);
    out.name = root["name"].text;
    out.version = root["version"].text;
    // The id becomes part of the keys in a save.
    if (out.id.empty() || out.id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_") != std::string::npos) {
        err = "plugin.json needs an id of letters, digits, - and _";
        return false;
    }
    for (const auto& [k, v] : root.fields)
        if (k != "format" && k != "id" && k != "name" && k != "version" && k != "licence" && k != "note" && k != "enemies" && k != "townspeople")
            out.notes.push_back("unknown field \"" + k + "\" is not used");
    if (!root["townspeople"].isNull()) out.notes.push_back("townspeople are not built yet and are left out");
    if (!root["enemies"].isNull() && root["enemies"].type != Json::Type::Array) out.notes.push_back("enemies is not a list");
    std::set<std::string> ids;
    for (const Json& j : root["enemies"].items) {
        Reader r;
        Enemies e = readEnemies(j, r);
        if (r.wrong.empty() && !ids.insert(e.id).second) r.bad("a second entry of that name");
        if (r.wrong.empty()) out.enemies.push_back(std::move(e));
        else out.notes.push_back("enemies \"" + (e.id.empty() ? "?" : e.id) + "\" left out: " + r.wrong);
    }
    return true;
}

void dropUnknown(const esm::WorldDatabase& db, Plugin& plugin) {
    const auto wrong = [&](const Enemies& e) -> std::string {
        for (const std::string& r : e.regions)
            if (!db.findRegion(r)) return "no region \"" + r + "\"";
        if (!e.list.empty())
            if (const esm::BaseObject* l = db.findBase(e.list); !l || l->type != esm::BaseType::LeveledCreature) return "no levelled creature list \"" + e.list + "\"";
        for (const auto& [id, share] : e.creatures) {
            const esm::BaseObject* c = db.findBase(id);
            if (!c || c->type != esm::BaseType::Creature) return "no creature \"" + id + "\"";
            if (!mayBeAdded(*c)) return "\"" + id + "\" may not be added (it has a script, matters to a quest, or cannot leave the water)";
        }
        return {};
    };
    std::erase_if(plugin.enemies, [&](const Enemies& e) {
        const std::string w = wrong(e);
        if (!w.empty()) plugin.notes.push_back("enemies \"" + e.id + "\" left out: " + w);
        return !w.empty();
    });
}

bool isTime(const Enemies& e, float hour, int weather) {
    if (e.from <= e.to ? hour < e.from || hour >= e.to : hour < e.from && hour >= e.to) return false;
    return e.weather.empty() || weather < 0 || weather >= int(std::size(kWeathers)) ||
           std::find(e.weather.begin(), e.weather.end(), kWeathers[weather]) != e.weather.end();
}

bool mayBeAdded(const esm::BaseObject& b) {
    if (b.type != esm::BaseType::Creature || !b.actor || !b.script.empty()) return false;
    // Creature flags (spec/esm.md §4.2): 0x80 essential; 0x10 swims, 0x20 flies, 0x40 walks.
    return !(b.actor->flags & 0x80) && (b.actor->flags & 0x70) != 0x10;
}

std::string pick(const esm::WorldDatabase& db, const Enemies& e, int level, items::Rng& rng) {
    if (e.list.empty()) {
        int all = 0;
        for (const auto& c : e.creatures) all += c.second;
        int at = rng.below(all);
        for (const auto& c : e.creatures)
            if ((at -= c.second) < 0) return c.first;
        return {};
    }
    for (int tries = 0; tries < 40; ++tries) {
        const std::string id = esm::toLowerAscii(items::pickLeveled(db, e.list, level, rng));
        if (const esm::BaseObject* b = id.empty() ? nullptr : db.findBase(id); b && mayBeAdded(*b)) return id;
    }
    return {};
}

std::vector<Circle> questPlaces(const quest::TargetFiles& files, const quest::Targets& places) {
    std::vector<Circle> out;
    std::set<std::tuple<float, float, float>> seen;
    for (const auto& [quest, entries] : files.all())
        for (const auto& [index, versions] : entries)
            for (const quest::Entry& entry : versions)
                for (const quest::Step& step : entry.steps)
                    for (const quest::Goal& goal : step.targets) {
                        if (goal.where == quest::Where::Region) continue;  // far too wide to keep free
                        const quest::Targets::Spot spot = places.spot(goal);
                        for (const quest::Place& p : spot.places)
                            if (p.cell.empty() && seen.insert({p.pos[0], p.pos[1], spot.radius}).second) out.push_back({p.pos[0], p.pos[1], spot.radius});
                    }
    return out;
}

Ground::~Ground() = default;

Ground::Ground(const esm::WorldDatabase& db, int x, int y, const Enemies& e, const std::vector<Circle>& quests)
    : x_(x), y_(y), land_(std::make_unique<esm::GroundQuery>()) {
    const esm::MergedCell* cell = db.findExterior(x, y);
    // Named cells are towns and other places of their own.
    if (!cell || !cell->header.name.empty() || std::find(e.regions.begin(), e.regions.end(), esm::toLowerAscii(cell->header.region)) == e.regions.end()) return;
    for (int cy = y - 1; cy <= y + 1; ++cy)
        for (int cx = x - 1; cx <= x + 1; ++cx)
            if (const esm::MergedLand* l = db.findLand(cx, cy)) land_->addLand(l->land);

    const float west = float(x) * kCell, south = float(y) * kCell;
    const auto near = [&](float px, float py, float r) { return px > west - r && px < west + kCell + r && py > south - r && py < south + kCell + r; };
    const auto keep = [&](float px, float py, float r) { if (near(px, py, r)) keepOff_.push_back({px, py, r}); };
    constexpr int kReach = 2;  // cells looked at each way
    for (int cy = y - kReach; cy <= y + kReach; ++cy)
        for (int cx = x - kReach; cx <= x + kReach; ++cx) {
            const esm::MergedCell* c = db.findExterior(cx, cy);
            if (!c) continue;
            if (!c->header.name.empty()) {
                const float wide = e.clear.towns * kMetre;
                towns_.push_back({float(cx) * kCell - wide, float(cy) * kCell - wide, float(cx + 1) * kCell + wide, float(cy + 1) * kCell + wide});
            }
            for (const esm::PlacedRef& p : c->refs) {
                const esm::BaseObject* b = db.findBase(p.ref.baseId);
                if (!b) continue;
                if (b->type == esm::BaseType::Door) keep(p.ref.pos[0], p.ref.pos[1], e.clear.doors * kMetre);
                if (b->type == esm::BaseType::Npc || b->type == esm::BaseType::Creature || b->type == esm::BaseType::LeveledCreature)
                    keep(p.ref.pos[0], p.ref.pos[1], e.clear.people * kMetre);
            }
        }
    for (const Circle& q : quests) keep(q.x, q.y, q.radius > 0 ? q.radius : e.clear.quests * kMetre);

    if (const nav::PathGrid* g = db.findPathGrid(x, y))
        for (const nav::Point& p : g->points)
            if (const auto z = at(p[0] + west, p[1] + south)) points_.push_back({p[0] + west, p[1] + south, *z});
    constexpr int kSide = 24;  // about every four and a half metres
    for (int i = 0; i < kSide * kSide; ++i) {
        const float px = west + (float(i % kSide) + 0.5f) * kCell / kSide, py = south + (float(i / kSide) + 0.5f) * kCell / kSide;
        if (const auto z = at(px, py)) points_.push_back({px, py, *z});
    }
}

std::optional<float> Ground::at(float x, float y) const {
    if (x < float(x_) * kCell || y < float(y_) * kCell || x >= float(x_ + 1) * kCell || y >= float(y_ + 1) * kCell) return {};
    for (const auto& t : towns_)
        if (x > t[0] && y > t[1] && x < t[2] && y < t[3]) return {};
    for (const Circle& c : keepOff_)
        if (std::hypot(x - c.x, y - c.y) < c.radius) return {};
    const auto z = land_->terrainHeight(x, y);
    if (!z || *z < 20.f) return {};  // the sea is at 0
    // No steeper than about 25 degrees over a step and a half each way.
    constexpr float kStep = 100.f, kSteep = 0.47f;
    for (const auto& [dx, dy] : {std::pair{kStep, 0.f}, {-kStep, 0.f}, {0.f, kStep}, {0.f, -kStep}})
        if (const auto n = land_->terrainHeight(x + dx, y + dy); !n || std::abs(*n - *z) > kStep * kSteep) return {};
    return z;
}

std::optional<Group> rollGroup(const esm::WorldDatabase& db, const Enemies& e, const Ground& ground, int share, int level, items::Rng& rng,
                               const Stands& stands, Rolled& into) {
    constexpr float kApart = 30.f * kMetre, kElbow = 2.f * kMetre;
    const auto& points = ground.points();
    if (points.empty()) return {};
    const auto fits = [&](nav::Point& p) { return !stands || stands(p); };
    for (int tries = 0; tries < 24; ++tries) {
        nav::Point middle = points[size_t(rng.below(int(points.size())))];
        bool room = true;
        for (const Group& g : into.groups)
            for (const Being& b : g.beings) room = room && away(b.at, middle) >= kApart;
        if (!room || !fits(middle)) continue;
        Group g;
        g.entry = e.id;
        g.share = share;
        const int many = rollRange(e.group, rng);
        for (int i = 0, more = 0; i < many && more < many * 6; ++more) {
            nav::Point p = middle;
            if (!g.beings.empty()) {
                const float turn = part(rng) * 6.2832f, far = (2.f + part(rng) * 5.f) * kMetre;
                p[0] += std::cos(turn) * far;
                p[1] += std::sin(turn) * far;
                const auto z = ground.at(p[0], p[1]);
                if (!z) continue;
                p[2] = *z;
                if (std::any_of(g.beings.begin(), g.beings.end(), [&](const Being& b) { return away(b.at, p) < kElbow; }) || !fits(p)) continue;
            }
            const std::string who = pick(db, e, level, rng);
            if (who.empty()) break;  // nobody of this list for this level
            g.beings.push_back({who, p, part(rng) * 6.2832f});
            ++i;
        }
        if (g.beings.empty()) return {};
        g.number = into.next++;
        return g;
    }
    return {};
}

void rollShare(const esm::WorldDatabase& db, const Enemies& e, const Ground& ground, int share, int level, items::Rng& rng, const Stands& stands,
               Rolled& into) {
    for (int n = rollRange(e.perCell, rng); n > 0; --n)
        if (auto g = rollGroup(db, e, ground, share, level, rng, stands, into)) into.groups.push_back(std::move(*g));
}

// ---- The text in a save: a line for the cell, one for each group and one for each being, fields parted by tabs. ----

std::string toText(const Rolled& r) {
    std::string s = "1\t" + std::to_string(r.shares) + "\t" + std::to_string(r.next) + "\n";
    char numbers[96];
    for (const Group& g : r.groups) {
        s += "g\t" + g.entry + "\t" + std::to_string(g.share) + "\t" + std::to_string(g.number) + "\n";
        for (const Being& b : g.beings) {
            std::snprintf(numbers, sizeof numbers, "\t%.1f\t%.1f\t%.1f\t%.3f\n", b.at[0], b.at[1], b.at[2], b.yaw);
            s += "b\t" + b.creature + numbers;
        }
    }
    return s;
}

bool fromText(std::string_view text, Rolled& out) {
    out = {};
    Rolled r;
    bool first = true;
    while (!text.empty()) {
        const size_t end = std::min(text.find('\n'), text.size());
        std::string_view line = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        std::vector<std::string_view> f;
        for (;;) {
            const size_t tab = line.find('\t');
            f.push_back(line.substr(0, tab));
            if (tab == line.npos) break;
            line.remove_prefix(tab + 1);
        }
        bool ok = true;
        const auto number = [&](size_t i, auto& to) {
            const auto [at, e] = std::from_chars(f[i].data(), f[i].data() + f[i].size(), to);
            ok = ok && e == std::errc() && at == f[i].data() + f[i].size();
        };
        if (first) {
            if (f.size() != 3 || f[0] != "1") return false;
            number(1, r.shares);
            number(2, r.next);
            first = false;
        } else if (f[0] == "g" && f.size() == 4) {
            Group& g = r.groups.emplace_back();
            g.entry = f[1];
            number(2, g.share);
            number(3, g.number);
        } else if (f[0] == "b" && f.size() == 6 && !r.groups.empty()) {
            Being& b = r.groups.back().beings.emplace_back();
            b.creature = f[1];
            for (size_t i = 0; i < 3; ++i) number(2 + i, b.at[i]);
            number(5, b.yaw);
        } else return false;
        if (!ok) return false;
    }
    if (first) return false;
    out = std::move(r);
    return true;
}

}  // namespace ash::lively
