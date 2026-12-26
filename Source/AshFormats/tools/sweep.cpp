// sweep: data-wide checks on the player's own files (docs/testing.md). Reports go to stdout; they name game records, so
// keep them out of the repository.
//   sweep quests <Data Files> <Content/Ashlands/Data>   journal steps with no quest marker
//   sweep links  <Data Files>                           highlighted words a speaker's line cannot answer
#include <cstdio>
#include <fstream>
#include <iterator>
#include <set>
#include <string>

#include "ash/dialogue/Dialogue.h"
#include "ash/dialogue/Session.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/quest/Targets.h"

using namespace ash;

static std::string slurp(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    if (argc < 3 || (mode != "quests" && mode != "links") || (mode == "quests" && argc < 4)) {
        std::fprintf(stderr, "usage: sweep quests <Data Files> <data dir> | sweep links <Data Files>\n");
        return 2;
    }
    esm::WorldDatabase db;
    dialogue::DialogueDatabase dlg;
    std::string err;
    uint16_t index = 0;
    for (const char* file : {"Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"}) {
        if (!db.addFile(std::string(argv[2]) + "/" + file, err) || !dlg.addFile(*db.files().back(), index++, err)) {
            std::fprintf(stderr, "%s: %s\n", file, err.c_str());
            return 1;
        }
    }
    int checked = 0, failed = 0;
    if (mode == "quests") {
        quest::Targets targets;
        targets.build(db, dlg);
        targets.addOverrides(slurp(std::string(argv[3]) + "/quest-markers.txt"));
        std::set<std::string> done;  // "quest index" lines of our completion rules
        std::ifstream in(std::string(argv[3]) + "/quest-completions.txt");
        for (std::string q; in >> q;) {
            std::string rest;
            if (q[0] != '#') {
                int stage = 0;
                if (in >> stage) done.insert(esm::toLowerAscii(q) + " " + std::to_string(stage));
            }
            std::getline(in, rest);
        }
        for (const dialogue::Topic& t : dlg.topics()) {
            if (t.type != dialogue::TopicType::Journal) continue;
            for (const dialogue::Response& r : t.responses) {
                if (r.questName || r.questFinished || r.deleted) continue;
                if (done.count(esm::toLowerAscii(t.id) + " " + std::to_string(r.journalIndex()))) continue;
                ++checked;
                if (targets.next(t.id, r.journalIndex(), [](const std::string&) { return false; }).kind == quest::TargetKind::None) {
                    ++failed;
                    std::printf("%s %d\n", t.id.c_str(), r.journalIndex());
                }
            }
        }
        // The game also falls back to a person named in the entry, so some of these still show a marker.
        std::printf("quests: %d of %d journal steps have no target\n", failed, checked);
    } else {
        const dialogue::Session session(dlg, db);
        std::set<std::string> seen;
        for (const dialogue::Topic& from : dlg.topics()) {
            if (from.type == dialogue::TopicType::Journal) continue;
            for (const dialogue::Response& line : from.responses) {
                if (line.actor.empty() || line.deleted) continue;  // only lines whose speaker is known
                const esm::BaseObject* who = db.findBase(line.actor);
                if (!who || !who->actor) continue;
                for (const dialogue::TextSpan& link : session.findLinks(line.text)) {
                    const dialogue::Topic* to = dlg.find(link.topic);
                    if (!to || to->type != dialogue::TopicType::Topic) continue;
                    const std::string key = esm::toLowerAscii(line.actor) + " | " + esm::toLowerAscii(to->id);
                    if (!seen.insert(key).second) continue;
                    ++checked;
                    bool answers = false;
                    // Only what never changes about a speaker; state (journal, disposition) is not judged.
                    const auto same = [](const std::string& want, const std::string& is) {
                        return want.empty() || esm::toLowerAscii(want) == esm::toLowerAscii(is);
                    };
                    for (const dialogue::Response& r : to->responses)
                        if (same(r.actor, who->id) && same(r.race, who->actor->race) && same(r.cls, who->actor->cls) &&
                            same(r.faction, who->actor->faction)) {
                            answers = true;
                            break;
                        }
                    if (!answers) {
                        ++failed;
                        std::printf("%s (in %s)\n", key.c_str(), from.id.c_str());
                    }
                }
            }
        }
        std::printf("links: %d of %d speaker links have no reply\n", failed, checked);
    }
    return 0;
}
