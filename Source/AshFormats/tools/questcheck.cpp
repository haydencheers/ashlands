// questcheck: writes, checks and lists quest targets (docs/quest-targets.md). Works on the player's own files.
//   questcheck survey <Data Files>                    quests and entries by family
//   questcheck sheet  <Data Files> <quest>...         work sheet: entries, what leads to and from each. SHOWS GAME TEXT:
//                                                     keep the output out of the repository
//   questcheck brief  <Data Files> <quest or prefix*>...  the same, short: entries, who writes each, and where every
//                                                     person, thing and place that is named stands. Game text too
//   questcheck goals  <Data Files> <file.json> [prefix]  the line shown on the screen for every entry and step
//   questcheck where  <Data Files> <id or place>... where objects stand, who carries or spawns them; where a place is
//   questcheck script <Data Files> <name>...          a script's source (game text too)
//   questcheck check  <Data Files> <file.json>... [only=<prefix>,...] [show]
//                                                     tests target files, lowest priority first: IDs, places, routes, ends.
//                                                     With only=, also lists the entries of those quests that no file covers.
//                                                     show prints them as read. Exit code 1 when something is wrong
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "ash/dialogue/Dialogue.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/quest/Targets.h"
#include "ash/quest/Wording.h"

using namespace ash;
using esm::toLowerAscii;

namespace {

esm::WorldDatabase db;
dialogue::DialogueDatabase dlg;
std::map<std::string, std::set<int>> written;  // quest -> every index some dialogue or script sets

void indexWriters() {
    const auto take = [](const std::string& source) {
        for (const auto& [quest, index] : quest::journalCalls(source)) written[quest].insert(index);
    };
    for (const auto& t : dlg.topics())
        for (const auto& r : t.responses) take(r.result);
    for (const auto& [id, s] : db.scripts()) take(s.source);
}

bool mentions(const std::string& lowerText, const std::string& lowerId) {
    const auto word = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
    for (size_t at = lowerText.find(lowerId); at != std::string::npos; at = lowerText.find(lowerId, at + 1)) {
        const size_t end = at + lowerId.size();
        if ((at == 0 || !word(lowerText[at - 1])) && (end >= lowerText.size() || !word(lowerText[end]))) return true;
    }
    return false;
}

std::string gridName(const esm::MergedCell& c) {
    char b[160];
    std::snprintf(b, sizeof b, "outdoors %d,%d %s%s%s", c.header.gridX, c.header.gridY, c.header.name.c_str(),
                  c.header.name.empty() ? "" : " / ", c.header.region.c_str());
    return b;
}

struct Stand { std::string cell; esm::CellRef ref; };
std::map<std::string, std::vector<Stand>> standing;  // lower base id -> where

void indexPlaces() {
    for (const auto& [name, c] : db.interiors())
        for (const auto& p : c.refs) standing[toLowerAscii(p.ref.baseId)].push_back({c.header.name, p.ref});
    for (const auto& [grid, c] : db.exteriors())
        for (const auto& p : c.refs) standing[toLowerAscii(p.ref.baseId)].push_back({gridName(c), p.ref});
}

std::string whereShort(const std::string& id, size_t max = 3) {
    const auto it = standing.find(toLowerAscii(id));
    if (it == standing.end()) return "NOT PLACED";
    std::string out;
    for (size_t i = 0; i < it->second.size() && i < max; ++i) out += (i ? "; " : "") + it->second[i].cell;
    if (it->second.size() > max) out += "; +" + std::to_string(it->second.size() - max);
    return out;
}

std::string conditionText(const dialogue::Condition& c) {
    static const char* const kinds[] = {"fn", "global", "local", "journal", "item", "dead", "notId", "notFaction", "notClass",
                                        "notRace", "notCell", "notLocal"};
    const char k = static_cast<char>(c.kind);
    const int i = k >= 'A' ? k - 'A' + 9 : k - '1';
    char v[32];
    std::snprintf(v, sizeof v, "%g", double(c.value()));
    std::string name = c.kind == dialogue::ConditionKind::Function ? dialogue::functionName(c.function) : c.name;
    return std::string(i >= 0 && i < 12 ? kinds[i] : "?") + " " + name + " " + dialogue::compareOpSymbol(c.op) + " " + v;
}

void printResponse(const dialogue::Topic& t, const dialogue::Response& r) {
    std::printf("  <%s: %s>", dialogue::topicTypeName(t.type), t.id.c_str());
    if (!r.actor.empty()) std::printf(" WHO %s @ %s", r.actor.c_str(), whereShort(r.actor).c_str());
    if (!r.race.empty()) std::printf(" race=%s", r.race.c_str());
    if (!r.cls.empty()) std::printf(" class=%s", r.cls.c_str());
    if (!r.faction.empty()) std::printf(" faction=%s", r.faction.c_str());
    if (!r.cell.empty()) std::printf(" cell=%s", r.cell.c_str());
    if (!r.pcFaction.empty()) std::printf(" pcFaction=%s", r.pcFaction.c_str());
    if (r.disposition) std::printf(" disp>=%d", r.disposition);
    if (r.pcRank >= 0) std::printf(" pcRank>=%d", r.pcRank);
    std::printf("\n     IF ");
    for (const auto& c : r.conditions) std::printf("[%s] ", conditionText(c).c_str());
    std::printf("\n     SAYS %s\n", r.text.c_str());
    if (!r.result.empty()) {
        std::printf("     DOES ");
        for (char c : r.result)
            if (c == '\n') std::printf(" | ");
            else if (c != '\r') std::putchar(c);
        std::printf("\n");
    }
}

std::vector<const esm::BaseObject*> usersOf(const std::string& script) {
    std::vector<const esm::BaseObject*> out;
    for (const auto& [k, b] : db.baseObjects())
        if (toLowerAscii(b.script) == script) out.push_back(&b);
    return out;
}

// Every reply to a topic, "topic@who" only one person's, "*@who" everything they alone say, whether a quest hangs on it or not.
void topicLines(const std::string& asked) {
    const size_t at = asked.find('@');
    const std::string topic = toLowerAscii(asked.substr(0, at)), who = at == std::string::npos ? "" : toLowerAscii(asked.substr(at + 1));
    for (const auto& t : dlg.topics()) {
        if (t.type == dialogue::TopicType::Journal || (topic != "*" && toLowerAscii(t.id) != topic)) continue;
        for (const auto& r : t.responses)
            if (who.empty() || toLowerAscii(r.actor) == who) printResponse(t, r);
    }
}

void sheet(const std::string& quest) {
    const std::string key = toLowerAscii(quest);
    const dialogue::Topic* q = dlg.find(quest);
    if (!q || q->type != dialogue::TopicType::Journal) {
        std::printf("no such quest: %s\n", quest.c_str());
        return;
    }
    const auto* name = q->questNameEntry();
    std::printf("######## %s \"%s\"\n", q->id.c_str(), name ? name->text.c_str() : "");
    std::vector<const dialogue::Response*> entries;
    for (const auto& r : q->responses)
        if (!r.questName && !r.deleted) entries.push_back(&r);
    std::stable_sort(entries.begin(), entries.end(), [](auto* a, auto* b) { return a->journalIndex() < b->journalIndex(); });
    for (const auto* r : entries)
        std::printf("ENTRY %d%s%s  %s\n", r->journalIndex(), r->questFinished ? " FINISHED" : "", r->questRestart ? " RESTART" : "",
                    (std::string(written[key].count(r->journalIndex()) ? "" : "(never written) ") + r->text).c_str());
    for (int index : written[key])
        if (std::none_of(entries.begin(), entries.end(), [&](auto* r) { return r->journalIndex() == index; }))
            std::printf("ENTRY %d  (no text, but it is set)\n", index);
    std::printf("---- dialogue that writes it or asks about it\n");
    for (const auto& t : dlg.topics()) {
        if (t.type == dialogue::TopicType::Journal) continue;
        for (const auto& r : t.responses) {
            bool use = mentions(toLowerAscii(r.result), key);
            for (const auto& c : r.conditions)
                use |= c.kind == dialogue::ConditionKind::Journal && toLowerAscii(c.name) == key;
            if (use) printResponse(t, r);
        }
    }
    std::printf("---- scripts\n");
    for (const auto& [id, s] : db.scripts()) {
        const std::string low = toLowerAscii(s.source);
        if (!mentions(low, key)) continue;
        std::printf("  SCRIPT %s on:", s.id.c_str());
        for (const auto* b : usersOf(id)) std::printf(" %s @ %s,", b->id.c_str(), whereShort(b->id, 2).c_str());
        std::printf("\n");
        size_t from = 0;
        while (from < s.source.size()) {
            size_t end = s.source.find('\n', from);
            if (end == std::string::npos) end = s.source.size();
            std::string line = s.source.substr(from, end - from);
            line.erase(std::remove(line.begin(), line.end(), '\r'), line.end());
            if (mentions(toLowerAscii(line), key)) std::printf("      %s\n", line.c_str());
            from = end + 1;
        }
    }
}

// Display names worth looking for in the game's text -> base ids that stand somewhere or are held.
std::map<std::string, std::vector<std::string>> named;
std::set<std::string> cellNames;

void indexNames() {
    for (const auto& [k, b] : db.baseObjects())
        if (b.name.size() > 3 && (b.actor || standing.count(k) || esm::baseTypeName(b.type) != nullptr)) named[b.name].push_back(k);
    const auto cell = [](const std::string& name) {
        if (name.size() < 3) return;
        cellNames.insert(name);
        if (const size_t comma = name.find(','); comma != std::string::npos) cellNames.insert(name.substr(0, comma));
    };
    for (const auto& [k, c] : db.interiors()) cell(c.header.name);
    for (const auto& [k, c] : db.exteriors()) cell(c.header.name);
}

std::string cut(std::string s, size_t n) {
    for (char& c : s) if (c == '\n' || c == '\r') c = ' ';
    return s.size() > n ? s.substr(0, n) + "~" : s;
}

void brief(const std::string& quest) {
    const std::string key = toLowerAscii(quest);
    const dialogue::Topic* q = dlg.find(quest);
    if (!q || q->type != dialogue::TopicType::Journal) return;
    std::string all;           // every text shown below, for the names
    std::set<std::string> use;  // ids that conditions and commands name
    const auto* name = q->questNameEntry();
    std::printf("## %s \"%s\"\n", q->id.c_str(), name ? name->text.c_str() : "");
    std::map<int, const dialogue::Response*> entries;
    for (int index : written[key]) entries[index] = nullptr;
    for (const auto& r : q->responses) if (!r.questName && !r.deleted) entries[r.journalIndex()] = &r;
    std::map<int, std::vector<std::string>> by;
    const auto commands = [&](const std::string& source) {
        std::string out, line;
        for (char c : source + "\n") {
            if (c != '\n') { if (c != '\r' && c != '\t') line += c; continue; }
            const std::string low = toLowerAscii(line);
            if (line.size() > 2 && line[0] != ';' && low.find("journal") == std::string::npos && low.find("moddisp") == std::string::npos &&
                low.find("facrep") == std::string::npos && low.find("goodbye") == std::string::npos && low.find("modrep") == std::string::npos &&
                low.find("addtopic") == std::string::npos && low.find("gold_") == std::string::npos) out += (out.empty() ? "" : " | ") + line;
            line.clear();
        }
        all += out + "\n";
        return cut(out, 200);
    };
    for (const auto& t : dlg.topics())
        for (const auto& r : t.responses)
            for (const auto& [id, index] : quest::journalCalls(r.result)) {
                if (id != key) continue;
                std::string s = r.actor.empty() ? "anyone" : r.actor + "@" + whereShort(r.actor, 1);
                for (const std::string* f : {&r.race, &r.cls, &r.faction, &r.cell}) if (!f->empty()) s += " /" + *f;
                s += " <" + t.id + ">";
                for (const auto& c : r.conditions) {
                    std::string n = conditionText(c);
                    if (n.rfind("journal ", 0) == 0) n = n.substr(8);
                    if (toLowerAscii(n).rfind(key + " ", 0) == 0) n = "this" + n.substr(key.size());
                    s += "[" + n + "]";
                    if (c.kind == dialogue::ConditionKind::Dead || c.kind == dialogue::ConditionKind::Item) use.insert(toLowerAscii(c.name));
                }
                if (const auto* e = entries[index]; !e || !e->questFinished) s += " \"" + cut(r.text, 150) + "\"", all += r.text + "\n";
                if (const std::string does = commands(r.result); !does.empty()) s += " {" + does + "}";
                by[index].push_back(s);
            }
    for (const auto& [id, script] : db.scripts()) {
        const auto calls = quest::journalCalls(script.source);
        if (std::none_of(calls.begin(), calls.end(), [&](const auto& c) { return c.first == key; })) continue;
        std::string on;
        for (const auto* b : usersOf(id)) on += " " + b->id + "@" + whereShort(b->id, 1);
        std::string line, ifs;
        for (char c : script.source + "\n") {
            if (c != '\n') { if (c != '\r' && c != '\t') line += c; continue; }
            const std::string low = toLowerAscii(line);
            const size_t at = low.find_first_not_of(' ');
            if (at != std::string::npos && (low.compare(at, 2, "if") == 0 || low.compare(at, 6, "elseif") == 0)) {
                ifs += line.substr(at) + "; ";
                if (ifs.size() > 170) ifs = "~" + ifs.substr(ifs.size() - 170);
            }
            for (const auto& [i, index] : quest::journalCalls(line)) if (i == key) by[index].push_back("SCRIPT " + id + " on" + cut(on, 160) + ": " + ifs), all += ifs;
            line.clear();
        }
    }
    for (const auto& [index, r] : entries) {
        const bool ended = r && r->questFinished, never = by[index].empty();
        std::printf("%d%s%s %s\n", index, ended ? "F" : "", never ? " NEVER" : "", r ? cut(r->text, never ? 60 : ended ? 260 : 900).c_str() : "(no text)");
        if (r) all += r->text + "\n";
        size_t n = 0;
        for (const std::string& s : by[index]) {
            if (n++ < 5) std::printf("  > %s\n", s.c_str());
        }
        if (n > 5) std::printf("  > and %d more\n", int(n) - 5);
    }
    const auto id = [&](const std::string& k) {
        std::string s = k + "@" + whereShort(k, 2);
        if (!standing.count(k)) {
            s = k + "@";
            int n = 0;
            for (const auto& [h, o] : db.baseObjects()) {
                const auto* list = o.actor ? &o.actor->inventory : o.container ? &o.container->contents : nullptr;
                if (list && standing.count(h))
                    for (const auto& [c, item] : *list) if (toLowerAscii(item) == k && n++ < 2) s += "held by " + h + " (" + whereShort(h, 1) + ") ";
            }
            if (!n) s += "nowhere";
        }
        return s;
    };
    std::printf("NAMES");
    for (const auto& [n, ids] : named) {
        if (all.find(n) == std::string::npos || !mentions(all, n)) continue;
        if (ids.size() > 6) continue;
        for (const auto& k : ids) if (!use.count(k)) std::printf(" | %s", id(k).c_str());
    }
    const std::string low = toLowerAscii(all);
    for (const auto& k : use) std::printf(" | *%s", id(k).c_str());
    for (const auto& n : cellNames) if (all.find(n) != std::string::npos && mentions(all, n)) std::printf(" | [%s]", n.c_str());
    std::printf("\n");
}

void where(const std::string& id) {
    const std::string key = toLowerAscii(id);
    quest::Goal place;
    place.where = quest::Where::Place;
    place.id = key;
    static quest::Targets targets;
    static const bool built = (targets.build(db, dlg), true);
    if (const auto spot = targets.spot(place); built && !spot.places.empty()) {
        std::printf("== place %s: ", id.c_str());
        if (spot.radius > 0) std::printf("outdoors around %.0f %.0f, radius %.0f\n", spot.places[0].pos[0], spot.places[0].pos[1], spot.radius);
        else if (const auto way = targets.route("", spot.places[0])) std::printf("indoors, by the outdoor door at %.0f %.0f\n", way->pos[0], way->pos[1]);
        else std::printf("indoors, no way in from outdoors\n");
        return;
    }
    const esm::BaseObject* b = db.findBase(id);
    std::printf("== %s: %s \"%s\" script=%s\n", id.c_str(), b ? esm::baseTypeName(b->type) : "UNKNOWN", b ? b->name.c_str() : "",
                b ? b->script.c_str() : "");
    if (const auto it = standing.find(key); it != standing.end())
        for (size_t i = 0; i < it->second.size() && i < 12; ++i) {
            const auto& s = it->second[i];
            std::printf("   at %s (%.0f %.0f %.0f)%s%s\n", s.cell.c_str(), s.ref.pos[0], s.ref.pos[1], s.ref.pos[2],
                        s.ref.owner.empty() ? "" : " owner=", s.ref.owner.c_str());
        }
    for (const auto& [k, o] : db.baseObjects()) {
        const auto* list = o.actor ? &o.actor->inventory : o.container ? &o.container->contents : nullptr;
        if (list)
            for (const auto& [n, item] : *list)
                if (toLowerAscii(item) == key) std::printf("   held by %s @ %s\n", o.id.c_str(), whereShort(o.id).c_str());
    }
    for (const auto& [k, s] : db.scripts())
        if (mentions(toLowerAscii(s.source), key)) std::printf("   named in script %s\n", s.id.c_str());
    for (const auto& t : dlg.topics())
        for (const auto& r : t.responses)
            if (mentions(toLowerAscii(r.result), key))
                std::printf("   named in result <%s> by %s\n", t.id.c_str(), r.actor.empty() ? "?" : r.actor.c_str());
}

void survey() {
    struct Count { int quests = 0, entries = 0, finished = 0; };
    std::map<uint16_t, std::map<std::string, Count>> by;
    std::map<uint16_t, Count> total;
    for (const auto& t : dlg.topics()) {
        if (t.type != dialogue::TopicType::Journal) continue;
        const uint16_t file = t.sourceFiles.empty() ? 0 : t.sourceFiles.front();
        const size_t cut = t.id.find('_');
        const std::string family = cut == std::string::npos ? "(none)" : toLowerAscii(t.id.substr(0, cut));
        for (Count* c : {&by[file][family], &total[file]}) {
            ++c->quests;
            for (const auto& r : t.responses)
                if (!r.questName && !r.deleted) ++c->entries, c->finished += r.questFinished;
        }
    }
    for (const auto& [file, families] : by) {
        std::printf("%s: %d quests, %d entries, %d of them finish the quest\n", db.files()[file]->fileName().c_str(), total[file].quests,
                    total[file].entries, total[file].finished);
        for (const auto& [f, c] : families) std::printf("  %-14s %3d quests %4d entries\n", f.c_str(), c.quests, c.entries);
    }
}

// ---- What the quests ask for, judged by the conditions and commands of whatever moves each one on ----

void shapes() {
    std::map<std::string, std::set<std::string>> who, has;  // quest -> speakers; quest -> shapes
    std::set<std::string> handedWithoutJournal;
    const auto contains = [](const std::string& s, const char* w) { return s.find(w) != std::string::npos; };
    std::map<std::string, std::set<std::string>> dead;
    for (const auto& t : dlg.topics())
        for (const auto& r : t.responses) {
            const auto calls = quest::journalCalls(r.result);
            const std::string does = toLowerAscii(r.result);
            if (calls.empty() && contains(does, "player->removeitem") && !contains(does, "gold_001") && !contains(does, "choice"))
                for (const auto& c : r.conditions)
                    if (c.kind == dialogue::ConditionKind::Journal) handedWithoutJournal.insert(toLowerAscii(c.name));
            for (const auto& [quest, index] : calls) {
                auto& h = has[quest];
                if (r.actor.empty()) h.insert("told by anyone in a place, class or faction (ask around)");
                else who[quest].insert(toLowerAscii(r.actor));
                for (const auto& c : r.conditions) {
                    const std::string name = toLowerAscii(c.name);
                    if (c.kind == dialogue::ConditionKind::Dead && c.value() + (c.op == dialogue::CompareOp::Greater) > 0) dead[quest].insert(name);
                    if (c.kind == dialogue::ConditionKind::Item && name != "gold_001" && c.value() + (c.op == dialogue::CompareOp::Greater) > 0)
                        h.insert("bring an item");
                    if (c.kind == dialogue::ConditionKind::Item && name == "gold_001") h.insert("pay gold");
                    if (c.kind == dialogue::ConditionKind::Journal && name != quest) h.insert("waits for another quest");
                    if (c.kind == dialogue::ConditionKind::Function && c.function == dialogue::fn::Choice) h.insert("choice in a conversation");
                    if (contains(name, "day")) h.insert("wait some days");
                }
                if (contains(does, "aifollow") || contains(does, "aiescort")) h.insert("escort or travel together");
            }
        }
    for (const auto& [id, s] : db.scripts()) {
        const std::string text = toLowerAscii(s.source);
        for (const auto& [quest, index] : quest::journalCalls(s.source)) {
            auto& h = has[quest];
            h.insert("moved on by a script");
            if (contains(text, "getpccell") || contains(text, "getdistance")) h.insert("script: reach a place or come near");
            if (contains(text, "ondeath") || contains(text, "getdeadcount")) h.insert("script: a death");
            if (contains(text, "onactivate")) h.insert("script: use or take a thing");
            if (contains(text, "dayspassed") || contains(text, "gamehour")) h.insert("script: time");
        }
    }
    std::map<std::string, int> n;
    int quests = 0;
    for (const auto& t : dlg.topics()) {
        if (t.type != dialogue::TopicType::Journal) continue;
        ++quests;
        const std::string key = toLowerAscii(t.id);
        int entries = 0, ends = 0, orphans = 0;
        for (const auto& r : t.responses) {
            if (r.questName || r.deleted) continue;
            ++entries;
            ends += r.questFinished;
            orphans += !written[key].count(r.journalIndex());
        }
        if (who[key].size() == 1) ++n["one speaker moves it on"];
        if (who[key].size() > 1) ++n["several speakers move it on"];
        if (dead[key].size() == 1) ++n["kill one"];
        if (dead[key].size() > 1) ++n["kill several"];
        for (const auto& h : has[key]) ++n[h];
        if (ends > 1) ++n["several finishing entries"];
        if (!ends) ++n["no finishing entry"];
        if (entries == 1) ++n["a single entry"];
        if (orphans) ++n["has entries nothing writes"];
        n["entries nothing writes (entries, not quests)"] += orphans;
        if (written[key].empty()) ++n["never started by anything"];
        if (handedWithoutJournal.count(key)) ++n["an item is handed over without a journal entry"];
    }
    std::printf("shapes in %d quests (a quest can have several):\n", quests);
    for (const auto& [what, count] : n) std::printf("  %4d  %s\n", count, what.c_str());
}

// ---- Checking target files ---------------------------------------------------------------------------------

// Some script or dialogue result puts it into the world, or (items) into someone's hands.
bool madeByScript(const std::string& id, bool hands = false) {
    const auto makes = [&](const std::string& source) {
        const std::string low = toLowerAscii(source);
        if (low.find(id) == std::string::npos) return false;
        size_t from = 0;
        while (from < low.size()) {
            size_t end = low.find('\n', from);
            if (end == std::string::npos) end = low.size();
            std::string line = low.substr(from, end - from);
            line = line.substr(0, line.find(';'));
            if (mentions(line, id) && (line.find("placeatpc") != std::string::npos || line.find("placeitem") != std::string::npos ||
                                       line.find("placeatme") != std::string::npos || (hands && line.find("additem") != std::string::npos))) return true;
            from = end + 1;
        }
        return false;
    };
    for (const auto& [k, s] : db.scripts()) if (makes(s.source)) return true;
    for (const auto& t : dlg.topics())
        for (const auto& r : t.responses) if (makes(r.result)) return true;
    return false;
}

bool heldBySomeone(const std::string& id) {
    for (const auto& [k, o] : db.baseObjects()) {
        const auto* list = o.actor ? &o.actor->inventory : o.container ? &o.container->contents : nullptr;
        if (list && standing.count(k))
            for (const auto& [n, item] : *list) if (toLowerAscii(item) == id) return true;
    }
    return false;
}

std::string goalText(const quest::Goal& g) {
    static const char* const kinds[] = {"actor", "object", "place", "region", "circle"};
    static const char* const tests[] = {"spoken", "dead", "carried", "given", "entered", "journal", "read"};
    std::string s = std::string(kinds[int(g.where)]) + " " + g.id;
    for (const auto& c : g.done)
        s += " [" + std::string(tests[int(c.test)]) + (c.id == g.id ? "" : " " + c.id) + (c.number == 1 && c.test != quest::Test::Journal ? "" : " " + std::to_string(c.number)) + "]";
    return s;
}

// Cells that a script or an answer takes the player to: no door leads to Mournhold.
std::set<std::string> carriedTo() {
    std::set<std::string> cells;
    const auto take = [&](const std::string& source) {
        std::istringstream in(toLowerAscii(source));
        for (std::string line; std::getline(in, line);) {
            line = line.substr(0, line.find(';'));
            const size_t call = line.find("player->positioncell"), open = line.find('"', call == std::string::npos ? call : call + 1);
            if (call != std::string::npos && open != std::string::npos) cells.insert(line.substr(open + 1, line.find('"', open + 1) - open - 1));
        }
    };
    for (const auto& [id, s] : db.scripts()) take(s.source);
    for (const auto& t : dlg.topics())
        for (const auto& r : t.responses) take(r.result);
    return cells;
}

int checkFiles(const std::vector<std::string>& paths, const std::vector<std::string>& only, bool show) {
    quest::TargetFiles files;
    quest::TargetFiles::Report report;
    for (const std::string& path : paths) {
        std::ifstream in(path, std::ios::binary);
        if (!in) { std::printf("cannot read %s\n", path.c_str()); return 1; }
        const std::string text{std::istreambuf_iterator<char>(in), {}};
        files.add(text, path.substr(path.find_last_of("/\\") + 1), report);
    }
    const int covered = files.dropUnknown(db, dlg, report);
    for (const std::string& r : report) std::printf("FILE  %s\n", r.c_str());
    int wrong = int(report.size()), unsure = 0, empty = 0, uncovered = 0, orphans = 0, total = 0;
    quest::Targets targets;
    targets.build(db, dlg);
    std::set<std::string> starts = carriedTo();  // (as route() does, but any script counts)
    starts.insert("");
    const auto bad = [&](const std::string& q, int index, const std::string& what) {
        ++wrong;
        std::printf("WRONG %s %d: %s\n", q.c_str(), index, what.c_str());
    };
    for (const auto& t : dlg.topics()) {
        if (t.type != dialogue::TopicType::Journal) continue;
        const std::string key = toLowerAscii(t.id);
        const bool wanted = std::any_of(only.begin(), only.end(), [&](const std::string& p) { return key.rfind(p, 0) == 0; });
        std::map<int, const dialogue::Response*> entries;
        for (int index : written[key]) entries[index] = nullptr;
        for (const auto& r : t.responses) if (!r.questName && !r.deleted) entries[r.journalIndex()] = &r;
        for (const auto& [index, r] : entries) {
            const bool never = !written[key].count(index), ended = r && r->questFinished;
            if (never && !ended && wanted) std::printf("NEVER %s %d: nothing writes it\n", t.id.c_str(), index);
            ++total;
            orphans += never;
            const quest::Entry* e = files.find(key, index);
            if (!e) {
                if (ended) continue;  // the game itself calls the quest finished
                if (never) continue;  // cannot occur
                ++uncovered;
                if (wanted) std::printf("OPEN  %s %d: no file covers it\n", t.id.c_str(), index), ++wrong;
                continue;
            }
            if (!e->unsure.empty()) ++unsure, std::printf("UNSURE %s %d: %s\n", t.id.c_str(), index, e->unsure.c_str());
            if (e->steps.empty()) { ++empty; continue; }
            if (show && wanted) {
                std::printf("      %s %d:", t.id.c_str(), index);
                for (const auto& s : e->steps) {
                    std::printf(" %s", &s == &e->steps.front() ? "" : "THEN ");
                    for (const auto& g : s.targets) std::printf("%s%s", &g == &s.targets.front() ? "" : s.any ? " OR " : " AND ", goalText(g).c_str());
                }
                std::printf("%s%s\n", e->finishes ? " -> finished" : "", never ? " (never written)" : "");
            }
            for (const auto& s : e->steps)
                for (const auto& g : s.targets) {
                    const auto spot = targets.spot(g);
                    if (spot.places.empty()) {
                        if (madeByScript(g.id)) std::printf("NOTE  %s %d: %s only appears through a script\n", t.id.c_str(), index, g.id.c_str());
                        else bad(t.id, index, g.id + " stands nowhere" + (heldBySomeone(g.id) ? " (someone holds it: point at them)" : ""));
                    } else if (std::none_of(spot.places.begin(), spot.places.end(), [&](const auto& p) { return std::any_of(starts.begin(), starts.end(), [&](const std::string& from) { return targets.route(from, p).has_value(); });
                               })) {
                        bad(t.id, index, "no way to " + g.id);
                    }
                    for (const auto& c : g.done) {
                        const size_t stand = standing.count(c.id) ? standing[c.id].size() : 0;
                        if (c.test == quest::Test::Dead && size_t(c.number) > stand && !madeByScript(c.id)) bad(t.id, index, "too few of " + c.id + " to kill");
                        if (c.test == quest::Test::Spoken && !stand && !madeByScript(c.id)) bad(t.id, index, c.id + " stands nowhere");
                        if ((c.test == quest::Test::Carried || c.test == quest::Test::Given) && !stand && !heldBySomeone(c.id) && !madeByScript(c.id, true))
                            bad(t.id, index, c.id + " cannot be had");
                        if (const auto at = written[c.id].lower_bound(c.number);
                            c.test == quest::Test::Journal && (at == written[c.id].end() || (c.below && *at >= c.below)))
                            bad(t.id, index, "nothing brings " + c.id + " to " + std::to_string(c.number));
                    }
                    if (ended && g.done.empty()) bad(t.id, index, "the game calls this quest finished here, so its targets need a \"done\"");
                }
            const auto& last = e->steps.back();
            const bool ends = last.any ? std::any_of(last.targets.begin(), last.targets.end(), [](const auto& g) { return !g.done.empty(); })
                                       : std::all_of(last.targets.begin(), last.targets.end(), [](const auto& g) { return !g.done.empty(); });
            if (!ends && !ended && (written[key].empty() || *written[key].rbegin() <= index)) {
                if (never) std::printf("NOTE  %s %d: never written, and nothing follows it\n", t.id.c_str(), index);
                else bad(t.id, index, "never ends: no \"done\", and no later journal entry");
            }
        }
        // Indexes the files name but the game does not know.
        if (const auto q = files.all().find(key); q != files.all().end())
            for (const auto& [index, list] : q->second)
                if (!entries.count(index)) bad(t.id, index, "the quest has no such entry");
    }
    std::printf("%d entries: %d covered (%d of them with nothing to show, %d unsure), %d not covered; %d wrong. %d entries are written by nothing.\n",
                total, covered, empty, unsure, uncovered, wrong, orphans);
    return wrong ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    // +<file>: a plugin laid over the game, in the order given. They may stand anywhere.
    std::vector<std::string> plugins;
    int kept = 0;
    for (int i = 0; i < argc; ++i)
        if (argv[i][0] == '+') plugins.push_back(argv[i] + 1);
        else argv[kept++] = argv[i];
    argc = kept;
    if (argc < 3) {
        std::fprintf(stderr, "usage: questcheck survey|sheet|brief|topic|where|script|check|quests <Data Files> [+<plugin> ...] ...\n");
        return 2;
    }
    std::string err;
    uint16_t index = 0;
    for (const char* file : {"Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"})
        if (!db.addFile(std::string(argv[2]) + "/" + file, err) || !dlg.addFile(*db.files().back(), index++, err)) {
            std::fprintf(stderr, "%s: %s\n", file, err.c_str());
            return 2;
        }
    for (const std::string& p : plugins)
        if (!db.addFile(p, err) || !dlg.addFile(*db.files().back(), index++, err)) std::fprintf(stderr, "%s: %s\n", p.c_str(), err.c_str());
    indexPlaces();
    indexWriters();
    if (mode == "quests") {
        // quests <Data> [prefix]: every quest with how many entries it has, how many of them end it, and its name.
        const std::string prefix = argc > 3 ? toLowerAscii(argv[3]) : "";
        for (const auto& t : dlg.topics()) {
            if (t.type != dialogue::TopicType::Journal || toLowerAscii(t.id).rfind(prefix, 0) != 0) continue;
            int ends = 0, all = 0;
            for (const auto& e : t.responses) if (!e.questName) ++all, ends += e.questFinished ? 1 : 0;
            const dialogue::Response* n = t.questNameEntry();
            std::printf("%s\t%d\t%d\t%s\n", t.id.c_str(), all, ends, n ? n->text.c_str() : "");
        }
        return 0;
    }
    if (mode == "brief") indexNames();
    if (mode == "survey") survey(), shapes();
    if (mode == "goals") {
        std::ifstream in(argv[3], std::ios::binary);
        const std::string json((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        quest::TargetFiles files;
        quest::TargetFiles::Report report;
        files.add(json, argv[3], report);
        quest::Targets places;
        places.build(db, dlg);
        const std::string prefix = argc > 4 ? toLowerAscii(argv[4]) : "";
        for (const auto& [quest, entries] : files.all())
            for (const auto& [index, all] : entries) {
                if (quest.rfind(prefix, 0) != 0) continue;
                for (const quest::Step& s : all.back().steps) {
                    std::vector<const quest::Goal*> open;
                    for (const quest::Goal& g : s.targets) open.push_back(&g);
                    if (!open.empty()) std::printf("%s %d\t%s\n", quest.c_str(), index, quest::goalLine(all.back(), s, open, db, places, "", quest, index).c_str());
                }
            }
        return 0;
    }
    if (mode == "ends") {
        // Everything the player sees as one quest (one title) that can say more than once that it is finished.
        std::ifstream in(argv[3], std::ios::binary);
        const std::string json((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        quest::TargetFiles files;
        quest::TargetFiles::Report report;
        files.add(json, argv[3], report);
        std::map<std::string, std::vector<std::string>> titles;
        for (const auto& t : dlg.topics()) {
            if (t.type != dialogue::TopicType::Journal) continue;
            const dialogue::Response* n = t.questNameEntry();
            std::string title = n ? n->text : toLowerAscii(t.id);
            if (!n) while (!title.empty() && title.back() >= '0' && title.back() <= '9') title.pop_back();
            const auto mine = files.all().find(toLowerAscii(t.id));
            for (const auto& e : t.responses) {
                if (e.questName) continue;
                const int at = e.journalIndex();
                bool ours = false;
                if (mine != files.all().end())
                    if (const auto it = mine->second.find(at); it != mine->second.end()) ours = it->second.back().finishes;
                titles[title].push_back(t.id + "\t" + std::to_string(at) + (e.questFinished ? " [END data] " : ours ? " [END ours] " : " ") + e.text.substr(0, 110));
            }
        }
        for (const auto& [title, list] : titles) {
            std::map<std::string, int> ids;
            int ends = 0;
            for (const auto& l : list) {
                ++ids[l.substr(0, l.find('\t'))];
                ends += l.find("[END") != std::string::npos;
            }
            if (ids.size() < 2 || !ends) continue;
            std::printf("== %s\n", title.c_str());
            for (const auto& l : list) std::printf("   %s\n", l.c_str());
        }
        return 0;
    }
    if (mode == "check") {
        std::vector<std::string> paths, only;
        bool show = false;
        for (int i = 3; i < argc; ++i) {
            std::string a = argv[i];
            if (a == "show") show = true;
            else if (a.rfind("only=", 0) == 0) {
                a = toLowerAscii(a.substr(5)) + ",";
                for (size_t from = 0, to; (to = a.find(',', from)) != std::string::npos; from = to + 1)
                    if (to > from) only.push_back(a.substr(from, to - from));
            } else paths.push_back(a);
        }
        return checkFiles(paths, only, show);
    }
    for (int i = 3; i < argc; ++i) {
        if (mode == "sheet" || mode == "brief") {
            const auto print = mode == "sheet" ? sheet : brief;
            const std::string want = toLowerAscii(argv[i]);
            if (!want.empty() && want.back() == '*') {
                for (const auto& t : dlg.topics())
                    if (t.type == dialogue::TopicType::Journal && toLowerAscii(t.id).rfind(want.substr(0, want.size() - 1), 0) == 0) print(t.id);
            } else print(argv[i]);
        } else if (mode == "where") where(argv[i]);
        else if (mode == "topic") topicLines(argv[i]);
        else if (mode == "script") {
            const auto* s = db.findScript(argv[i]);
            std::printf("======== %s\n%s\n", argv[i], s ? s->source.c_str() : "no such script");
        }
    }
    return 0;
}
