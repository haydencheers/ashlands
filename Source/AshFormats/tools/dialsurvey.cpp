// dialsurvey: raw statistics over DIAL/INFO records, used to write spec/dialogue.md.
//   dialsurvey subs   <file>...   subrecord tags, counts and sizes in DIAL and INFO; record flags
//   dialsurvey data   <file>...   DIAL DATA values; INFO DATA byte histograms per topic type
//   dialsurvey scvr   <file>...   SCVR condition strings broken into fields, with counts
//   dialsurvey links  <file>...   PNAM/NNAM/INAM relationships across the load order
//   dialsurvey order  <file>...   subrecord order patterns in INFO
//   dialsurvey scvr2  <file>...   per condition code: operators, values, topic types, files; slot sequences
//   dialsurvey cond   <code> <max> <file>...   INFOs using a condition code (e.g. 159, 4JX), with BNAM comments
//   dialsurvey topic  <topic> <file>...   every INFO of one topic in every file, all subrecords
//   dialsurvey chain  <topic> <file>...   merged order of one topic, marking PNAM/NNAM mismatches
//   dialsurvey merge  <file>...   merge with both override placements and check every chain
//   dialsurvey npdt   <file>...   NPC_ NPDT forms, auto-calculate flag, ANAM faction, field ranges
//   dialsurvey fact   <file>...   FACT / CLAS / GMST subrecord layouts
//   dialsurvey tokens <file>...   %Name / ^Name substitution tokens in INFO, BOOK and GMST text
#include <algorithm>
#include <cctype>
#include <optional>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "ash/dialogue/Dialogue.h"
#include "ash/esm/EsmFile.h"

using namespace ash::esm;

static bool loadAll(int argc, char** argv, std::vector<EsmFile>& files) {
    files.resize(size_t(argc));
    for (int i = 0; i < argc; ++i) {
        EsmError err;
        if (!files[size_t(i)].load(argv[i], err)) {
            std::fprintf(stderr, "%s: %s\n", argv[i], err.message.c_str());
            return false;
        }
    }
    return true;
}

int cmdTopic(std::vector<EsmFile>& files, const std::string& name);
int cmdScvr2(std::vector<EsmFile>& files);
int cmdChain(std::vector<EsmFile>& files, const std::string& topic);
int cmdMerge(std::vector<EsmFile>& files);
int cmdCond(std::vector<EsmFile>& files, const std::string& code, int maxShown);
int cmdNpdt(std::vector<EsmFile>& files);
int cmdFact(std::vector<EsmFile>& files);
int cmdTokens(std::vector<EsmFile>& files);

struct SizeStat {
    size_t count = 0, minSize = SIZE_MAX, maxSize = 0, records = 0;
};

static int cmdSubs(std::vector<EsmFile>& files) {
    for (auto& f : files) {
        std::printf("== %s\n", f.fileName().c_str());
        for (const char* type : {"DIAL", "INFO"}) {
            std::map<std::string, SizeStat> stats;
            std::map<uint32_t, size_t> flags;
            size_t n = 0;
            for (const Record& r : f.records()) {
                if (r.tag != fourcc(type == std::string("DIAL") ? "DIAL" : "INFO")) continue;
                ++n;
                flags[r.flags]++;
                std::set<std::string> seen;
                for (const Subrecord& s : r.subrecords()) {
                    auto& st = stats[fourccToString(s.tag)];
                    st.count++;
                    st.minSize = std::min(st.minSize, s.data.size());
                    st.maxSize = std::max(st.maxSize, s.data.size());
                    if (seen.insert(fourccToString(s.tag)).second) st.records++;
                }
            }
            std::printf(" %s records=%zu\n", type, n);
            for (auto& [k, v] : flags) std::printf("   flags 0x%x: %zu\n", k, v);
            for (auto& [k, v] : stats)
                std::printf("   %s count=%zu inRecords=%zu size=%zu..%zu\n", k.c_str(), v.count, v.records, v.minSize, v.maxSize);
        }
    }
    return 0;
}

static int cmdData(std::vector<EsmFile>& files) {
    for (auto& f : files) {
        std::printf("== %s\n", f.fileName().c_str());
        std::map<int, size_t> dialTypes;
        // per topic type: per byte index histogram of INFO DATA
        std::map<int, std::vector<std::map<int, size_t>>> hist;
        std::map<int, std::map<int32_t, size_t>> dispo;
        int cur = -1;
        for (const Record& r : f.records()) {
            if (r.tag == fourcc("DIAL")) {
                auto d = r.find(fourcc("DATA"));
                cur = d && !d->data.empty() ? d->data[0] : -1;
                if (d && d->data.size() != 1) std::printf("  DIAL DATA size %zu in %s\n", d->data.size(), std::string(r.id()).c_str());
                dialTypes[cur]++;
            } else if (r.tag == fourcc("INFO")) {
                auto d = r.find(fourcc("DATA"));
                if (!d) { std::printf("  INFO without DATA\n"); continue; }
                auto& h = hist[cur];
                h.resize(12);
                for (size_t i = 0; i < 12 && i < d->data.size(); ++i) h[i][d->data[i]]++;
                dispo[cur][d->get<int32_t>(4)]++;
            }
        }
        for (auto& [k, v] : dialTypes) std::printf(" DIAL type %d: %zu\n", k, v);
        for (auto& [t, h] : hist) {
            std::printf(" INFO under type %d\n", t);
            for (size_t i = 0; i < h.size(); ++i) {
                if (i >= 4 && i < 8) continue;
                std::printf("   byte %zu:", i);
                int shown = 0;
                for (auto& [val, c] : h[i]) {
                    if (shown++ > 24) { std::printf(" ..."); break; }
                    std::printf(" %02x:%zu", val, c);
                }
                std::printf("\n");
            }
            std::printf("   i32@4 distinct=%zu:", dispo[t].size());
            int shown = 0;
            for (auto& [val, c] : dispo[t]) {
                if (shown++ > 30) { std::printf(" ..."); break; }
                std::printf(" %d:%zu", val, c);
            }
            std::printf("\n");
        }
    }
    return 0;
}

static int cmdScvr(std::vector<EsmFile>& files) {
    std::map<std::string, size_t> idx, type, func, op, typeFunc, lens, valueTags;
    std::map<std::string, std::set<std::string>> examples;
    size_t total = 0, odd = 0;
    for (auto& f : files) {
        for (const Record& r : f.records()) {
            if (r.tag != fourcc("INFO")) continue;
            auto subs = r.subrecords();
            for (size_t i = 0; i < subs.size(); ++i) {
                if (subs[i].tag != fourcc("SCVR")) continue;
                ++total;
                std::string s(reinterpret_cast<const char*>(subs[i].data.data()), subs[i].data.size());
                lens[std::to_string(s.size() < 5 ? s.size() : 5) + (s.find('\0') != std::string::npos ? " hasNUL" : "")]++;
                if (s.size() < 5) { ++odd; std::printf("short SCVR '%s'\n", s.c_str()); continue; }
                idx[s.substr(0, 1)]++;
                type[s.substr(1, 1)]++;
                func[s.substr(2, 2)]++;
                op[s.substr(4, 1)]++;
                std::string tf = s.substr(1, 3);
                typeFunc[tf]++;
                if (examples[tf].size() < 4) examples[tf].insert(s.substr(5));
                std::string next = i + 1 < subs.size() ? fourccToString(subs[i + 1].tag) + "(" + std::to_string(subs[i + 1].data.size()) + ")" : "end";
                valueTags[s.substr(1, 1) + " -> " + next]++;
            }
        }
    }
    std::printf("SCVR total %zu odd %zu\n", total, odd);
    auto dump = [](const char* n, std::map<std::string, size_t>& m) {
        std::printf("%s:\n", n);
        for (auto& [k, v] : m) std::printf("  '%s' %zu\n", k.c_str(), v);
    };
    dump("lens", lens);
    dump("index", idx);
    dump("type", type);
    dump("func", func);
    dump("op", op);
    dump("value", valueTags);
    std::printf("type+func:\n");
    for (auto& [k, v] : typeFunc) {
        std::printf("  '%s' %zu  e.g.", k.c_str(), v);
        for (auto& e : examples[k]) std::printf(" [%s]", e.c_str());
        std::printf("\n");
    }
    return 0;
}

static int cmdOrder(std::vector<EsmFile>& files) {
    for (auto& f : files) {
        std::map<std::string, size_t> pat;
        for (const Record& r : f.records()) {
            if (r.tag != fourcc("INFO")) continue;
            std::string p, last;
            for (const Subrecord& s : r.subrecords()) {
                std::string t = fourccToString(s.tag);
                if (t == "INTV" || t == "FLTV") t = "VAL";
                if (t == last && (t == "SCVR" || t == "VAL")) continue;
                if (t == "SCVR" && last == "VAL") { /* repeat group */ }
                p += t + " ";
                last = t;
            }
            pat[p]++;
        }
        std::printf("== %s patterns %zu\n", f.fileName().c_str(), pat.size());
        std::vector<std::pair<size_t, std::string>> v;
        for (auto& [k, c] : pat) v.push_back({c, k});
        std::sort(v.rbegin(), v.rend());
        for (size_t i = 0; i < v.size() && i < 40; ++i) std::printf("  %6zu %s\n", v[i].first, v[i].second.c_str());
    }
    return 0;
}

struct InfoRef {
    size_t file;
    std::string topic, inam, pnam, nnam;
    uint32_t flags;
    bool deleted;
};

static int cmdLinks(std::vector<EsmFile>& files) {
    // INFO ids per file, by topic.
    std::map<std::string, std::pair<size_t, std::string>> firstSeen;  // inam -> (file, topic)
    std::map<std::string, size_t> topicFirst;                           // topic (lower) -> file
    for (size_t fi = 0; fi < files.size(); ++fi) {
        auto& f = files[fi];
        std::map<std::string, size_t> cat;
        std::string topic;
        std::vector<InfoRef> infos;
        std::map<std::string, size_t> dialFlags;
        for (const Record& r : f.records()) {
            if (r.tag == fourcc("DIAL")) {
                topic = toLowerAscii(r.id());
                if (topicFirst.count(topic)) cat["DIAL existing topic"]++;
                else { cat["DIAL new topic"]++; topicFirst[topic] = fi; }
                if (r.flags) dialFlags["dial flags " + std::to_string(r.flags)]++;
                bool hasDelete = false;
                for (auto& s : r.subrecords()) if (s.tag == fourcc("DELE")) hasDelete = true;
                if (hasDelete) std::printf("  DIAL DELE %s\n", topic.c_str());
            } else if (r.tag == fourcc("INFO")) {
                InfoRef ir{fi, topic, "", "", "", r.flags, false};
                for (auto& s : r.subrecords()) {
                    if (s.tag == fourcc("INAM")) ir.inam = std::string(s.str());
                    else if (s.tag == fourcc("PNAM")) ir.pnam = std::string(s.str());
                    else if (s.tag == fourcc("NNAM")) ir.nnam = std::string(s.str());
                    else if (s.tag == fourcc("DELE")) ir.deleted = true;
                }
                infos.push_back(ir);
            }
        }
        // Classify.
        std::set<std::string> thisFile;
        for (auto& i : infos) thisFile.insert(i.inam);
        for (auto& i : infos) {
            auto prev = firstSeen.find(i.inam);
            if (prev != firstSeen.end()) {
                cat["INFO overrides earlier"]++;
                if (prev->second.second != i.topic) cat["INFO override under different topic"]++;
            } else cat["INFO new"]++;
            if (i.deleted) cat["INFO DELE"]++;
            if (i.flags) cat["INFO flags " + std::to_string(i.flags)]++;
            auto classify = [&](const std::string& id, const char* what) {
                if (id.empty()) cat[std::string(what) + " empty"]++;
                else if (thisFile.count(id)) cat[std::string(what) + " in this file"]++;
                else if (firstSeen.count(id)) cat[std::string(what) + " in earlier file"]++;
                else cat[std::string(what) + " unresolved"]++;
            };
            classify(i.pnam, "PNAM");
            classify(i.nnam, "NNAM");
        }
        for (auto& i : infos)
            if (!firstSeen.count(i.inam)) firstSeen[i.inam] = {fi, i.topic};
        std::printf("== %s\n", f.fileName().c_str());
        for (auto& [k, v] : cat) std::printf("  %s: %zu\n", k.c_str(), v);
        for (auto& [k, v] : dialFlags) std::printf("  %s: %zu\n", k.c_str(), v);
    }
    return 0;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: dialsurvey subs|data|scvr|links|order <file>...\n");
        return 2;
    }
    std::vector<EsmFile> files;
    std::string cmd = argv[1];
    if (cmd == "cond") {
        if (argc < 5 || !loadAll(argc - 4, argv + 4, files)) return 1;
        return cmdCond(files, argv[2], std::atoi(argv[3]));
    }
    if (cmd == "chain") {
        if (argc < 4 || !loadAll(argc - 3, argv + 3, files)) return 1;
        return cmdChain(files, argv[2]);
    }
    if (cmd == "topic") {
        if (argc < 4 || !loadAll(argc - 3, argv + 3, files)) return 1;
        return cmdTopic(files, argv[2]);
    }
    if (!loadAll(argc - 2, argv + 2, files)) return 1;
    if (cmd == "subs") return cmdSubs(files);
    if (cmd == "data") return cmdData(files);
    if (cmd == "scvr") return cmdScvr(files);
    if (cmd == "scvr2") return cmdScvr2(files);
    if (cmd == "links") return cmdLinks(files);
    if (cmd == "order") return cmdOrder(files);
    if (cmd == "merge") return cmdMerge(files);
    if (cmd == "npdt") return cmdNpdt(files);
    if (cmd == "fact") return cmdFact(files);
    if (cmd == "tokens") return cmdTokens(files);
    std::fprintf(stderr, "unknown command\n");
    return 2;
}

// dialsurvey topic <name> <file>...: every INFO of one topic (exact, case-insensitive), all subrecords.
int cmdTopic(std::vector<EsmFile>& files, const std::string& name) {
    const std::string want = toLowerAscii(name);
    for (auto& f : files) {
        bool in = false;
        for (const Record& r : f.records()) {
            if (r.tag == fourcc("DIAL")) {
                in = toLowerAscii(r.id()) == want;
                if (in) std::printf("== %s DIAL '%s' type %d flags 0x%x\n", f.fileName().c_str(), std::string(r.id()).c_str(),
                                    r.find(fourcc("DATA")) ? r.find(fourcc("DATA"))->data[0] : -1, r.flags);
                continue;
            }
            if (!in || r.tag != fourcc("INFO")) continue;
            std::printf(" INFO flags 0x%x\n", r.flags);
            for (const Subrecord& s : r.subrecords()) {
                std::string t = fourccToString(s.tag);
                std::printf("   %s(%zu) ", t.c_str(), s.data.size());
                if (t == "DATA" || t == "INTV" || t == "FLTV" || t.rfind("QST", 0) == 0) {
                    for (uint8_t b : s.data) std::printf("%02x ", b);
                    if (t == "FLTV") std::printf(" = %g", s.get<float>());
                    if (t == "INTV") std::printf(" = %d", s.get<int32_t>());
                } else {
                    std::string v(reinterpret_cast<const char*>(s.data.data()), s.data.size());
                    for (char& c : v) if (c == '\0') c = '|'; else if (c == '\r' || c == '\n') c = '/';
                    std::printf("\"%s\"", v.substr(0, 160).c_str());
                }
                std::printf("\n");
            }
        }
    }
    return 0;
}

// dialsurvey scvr2 <file>...: per type+function: ops and values; index sequencing per INFO.
int cmdScvr2(std::vector<EsmFile>& files) {
    std::map<std::string, std::map<std::string, size_t>> perCode;
    std::map<std::string, size_t> seq;
    for (auto& f : files) {
        std::string topicType;
        for (const Record& r : f.records()) {
            if (r.tag == fourcc("DIAL")) { topicType = std::to_string(r.find(fourcc("DATA"))->data[0]); continue; }
            if (r.tag != fourcc("INFO")) continue;
            auto subs = r.subrecords();
            std::string idxs;
            for (size_t i = 0; i < subs.size(); ++i) {
                if (subs[i].tag != fourcc("SCVR")) continue;
                std::string s(reinterpret_cast<const char*>(subs[i].data.data()), subs[i].data.size());
                idxs += s[0];
                std::string val = "?";
                if (i + 1 < subs.size()) {
                    if (subs[i + 1].tag == fourcc("INTV")) val = std::to_string(subs[i + 1].get<int32_t>());
                    else if (subs[i + 1].tag == fourcc("FLTV")) val = "f" + std::to_string(subs[i + 1].get<float>());
                }
                std::string key = s.substr(1, 3) + (s[1] == '1' ? "" : "");
                perCode[key]["op" + s.substr(4, 1) + " " + val]++;
                perCode[key]["topicType " + topicType]++;
                perCode[key]["file " + f.fileName()]++;
            }
            seq[idxs]++;
        }
    }
    for (auto& [k, m] : perCode) {
        std::printf("%s:", k.c_str());
        int shown = 0;
        for (auto& [v, c] : m) {
            if (shown++ > 40) { std::printf(" ..."); break; }
            std::printf(" [%s]%zu", v.c_str(), c);
        }
        std::printf("\n");
    }
    std::printf("index sequences:\n");
    for (auto& [k, c] : seq) std::printf("  '%s' %zu\n", k.c_str(), c);
    return 0;
}

// dialsurvey cond <type+func, e.g. 171> <max> <file>...: INFOs using a condition code, with all their conditions.
int cmdCond(std::vector<EsmFile>& files, const std::string& code, int maxShown) {
    int shown = 0;
    for (auto& f : files) {
        std::string topic;
        for (const Record& r : f.records()) {
            if (r.tag == fourcc("DIAL")) { topic = std::string(r.id()); continue; }
            if (r.tag != fourcc("INFO")) continue;
            auto subs = r.subrecords();
            bool hit = false;
            for (auto& s : subs)
                if (s.tag == fourcc("SCVR") && s.data.size() >= 4 &&
                    std::string(reinterpret_cast<const char*>(s.data.data()) + 1, 3) == code) hit = true;
            if (!hit) continue;
            if (shown++ >= maxShown) return 0;
            std::printf("%s | %s |", f.fileName().c_str(), topic.c_str());
            for (size_t i = 0; i < subs.size(); ++i) {
                std::string t = fourccToString(subs[i].tag);
                if (t == "SCVR") std::printf(" {%.*s", int(subs[i].data.size()), reinterpret_cast<const char*>(subs[i].data.data()));
                else if (t == "INTV") std::printf(" %d}", subs[i].get<int32_t>());
                else if (t == "FLTV") std::printf(" %g}", subs[i].get<float>());
                else if (t == "ONAM" || t == "RNAM" || t == "CNAM" || t == "FNAM" || t == "ANAM" || t == "DNAM")
                    std::printf(" %s=%s", t.c_str(), std::string(subs[i].str()).c_str());
                else if (t == "DATA") {
                    std::printf(" DATA[");
                    for (uint8_t b : subs[i].data) std::printf("%02x", b);
                    std::printf("]");
                }
            }
            if (auto n = r.find(fourcc("NAME"))) std::printf("\n    \"%.*s\"", 140, std::string(n->str()).c_str());
            if (auto b = r.find(fourcc("BNAM"))) {
                std::string v(b->str());
                for (char& c : v) if (c == '\r' || c == '\n') c = '/';
                std::printf("\n    BNAM: %.*s", 140, v.c_str());
            }
            std::printf("\n");
        }
    }
    return 0;
}

// dialsurvey merge <file>...: merge with both override placements and check every topic's chain.
int cmdMerge(std::vector<EsmFile>& files) {
    using namespace ash::dialogue;
    for (auto placement : {DialogueDatabase::OverridePlacement::KeepPosition, DialogueDatabase::OverridePlacement::FollowPrevious, DialogueDatabase::OverridePlacement::Merge}) {
        DialogueDatabase db(placement);
        for (size_t i = 0; i < files.size(); ++i) {
            std::string err;
            if (!db.addFile(files[i], uint16_t(i), err)) { std::printf("error %s\n", err.c_str()); return 1; }
        }
        const MergeStats& s = db.stats();
        std::printf("== placement %s: topics %zu added %zu reopened %zu typeChanged %zu | infos added %zu replaced %zu moved %zu deleted %zu | byPrev %zu front %zu byNext %zu end %zu orphan %zu\n",
                    placement == DialogueDatabase::OverridePlacement::KeepPosition ? "keep" : placement == DialogueDatabase::OverridePlacement::Merge ? "merge" : "follow", db.topics().size(),
                    s.topicsAdded, s.topicsReopened, s.topicTypeChanged, s.infosAdded, s.infosReplaced, s.infosMoved, s.infosDeleted,
                    s.placedByPrev, s.placedAtFront, s.placedByNext, s.placedAtEnd, s.infoWithoutTopic);
        size_t total = 0, bad = 0, pm = 0, nm = 0, dang = 0, dup = 0;
        int shown = 0;
        for (const Topic& t : db.topics()) {
            total += t.responses.size();
            ChainCheck c = db.check(t);
            pm += c.prevMismatch; nm += c.nextMismatch; dang += c.dangling; dup += c.duplicates;
            if (c.prevMismatch || c.nextMismatch || c.dangling || c.duplicates) {
                ++bad;
                if (shown++ < 12) std::printf("   %s (%s, %zu responses): prev %zu next %zu dangling %zu dup %zu\n", t.id.c_str(),
                                              topicTypeName(t.type), t.responses.size(), c.prevMismatch, c.nextMismatch, c.dangling, c.duplicates);
            }
        }
        std::printf("  responses %zu, topics with mismatches %zu: prev %zu next %zu dangling %zu dup %zu\n", total, bad, pm, nm, dang, dup);
    }
    return 0;
}

// dialsurvey chain <topic> <file>...: merged order of one topic, marking link mismatches.
int cmdChain(std::vector<EsmFile>& files, const std::string& topic) {
    using namespace ash::dialogue;
    DialogueDatabase db;
    for (size_t i = 0; i < files.size(); ++i) {
        std::string err;
        if (!db.addFile(files[i], uint16_t(i), err)) return 1;
    }
    const Topic* t = db.find(topic);
    if (!t) return 1;
    for (size_t i = 0; i < t->responses.size(); ++i) {
        const Response& r = t->responses[i];
        const std::string prev = i ? t->responses[i - 1].id : "";
        const std::string next = i + 1 < t->responses.size() ? t->responses[i + 1].id : "";
        const bool bad = r.prev != prev || r.next != next;
        std::printf("%s %3zu f%u %-21s p=%-21s n=%-21s %.60s\n", bad ? "!!" : "  ", i, r.sourceFile, r.id.c_str(),
                    r.prev.c_str(), r.next.c_str(), r.text.c_str());
    }
    return 0;
}

// ---- Session surveys ---------------------------------------------------------------------------

// dialsurvey npdt <file>...: NPC_ NPDT sizes against the auto-calculate flag, ANAM (faction) use,
// and value ranges of the fields shared by both forms.
int cmdNpdt(std::vector<EsmFile>& files) {
    for (auto& f : files) {
        std::map<std::string, size_t> sizes;
        size_t npcs = 0, anam = 0, anamEmpty = 0;
        std::map<int, size_t> dispo, rank, rep, pad12, pad52;
        size_t goldNonZero = 0;
        for (const Record& r : f.records()) {
            if (r.tag != fourcc("NPC_")) continue;
            ++npcs;
            uint32_t flag = 0;
            std::optional<Subrecord> npdt;
            for (const Subrecord& s : r.subrecords()) {
                if (s.tag == fourcc("FLAG")) s.read(flag);
                if (s.tag == fourcc("NPDT")) npdt = s;
                if (s.tag == fourcc("ANAM")) { ++anam; if (s.str().empty()) ++anamEmpty; }
            }
            const size_t n = npdt ? npdt->data.size() : 0;
            sizes[std::to_string(n) + ((flag & 0x10) ? " autocalc" : " full")]++;
            if (n == 12) {
                dispo[npdt->data[2]]++; rep[npdt->data[3]]++; rank[npdt->data[4]]++;
                pad12[npdt->data[5] | (npdt->data[6] << 8) | (npdt->data[7] << 16)]++;
                if (npdt->get<int32_t>(8)) ++goldNonZero;
            } else if (n == 52) {
                dispo[npdt->data[44]]++; rep[npdt->data[45]]++; rank[npdt->data[46]]++;
                pad52[npdt->data[37] * 256 + npdt->data[47]]++;
                if (npdt->get<int32_t>(48)) ++goldNonZero;
            }
        }
        std::printf("== %s: %zu NPC_, ANAM %zu (empty %zu), gold!=0 %zu\n", f.fileName().c_str(), npcs, anam, anamEmpty, goldNonZero);
        for (auto& [k, v] : sizes) std::printf("  NPDT %s: %zu\n", k.c_str(), v);
        auto dump = [](const char* what, const std::map<int, size_t>& m) {
            std::printf("  %s:", what);
            for (auto& [k, v] : m) std::printf(" %d:%zu", k, v);
            std::printf("\n");
        };
        dump("disposition", dispo); dump("reputation", rep); dump("rank", rank);
        dump("pad12 (bytes 5-7)", pad12); dump("pad52 (byte37*256+byte47)", pad52);
    }
    return 0;
}

// dialsurvey fact <file>...: FACT and CLAS subrecord layout statistics.
int cmdFact(std::vector<EsmFile>& files) {
    for (auto& f : files) {
        for (const char* type : {"FACT", "CLAS", "GMST"}) {
            std::map<std::string, SizeStat> stats;
            size_t n = 0;
            for (const Record& r : f.records()) {
                if (r.tag != fourcc(type[0] == 'F' ? "FACT" : type[0] == 'C' ? "CLAS" : "GMST")) continue;
                ++n;
                for (const Subrecord& s : r.subrecords()) {
                    SizeStat& st = stats[fourccToString(s.tag)];
                    st.count++;
                    st.minSize = std::min(st.minSize, s.data.size());
                    st.maxSize = std::max(st.maxSize, s.data.size());
                }
            }
            std::printf("== %s %s: %zu records\n", f.fileName().c_str(), type, n);
            for (auto& [k, st] : stats) std::printf("  %s x%zu size %zu..%zu\n", k.c_str(), st.count, st.minSize, st.maxSize);
        }
    }
    return 0;
}

// dialsurvey tokens <file>...: every %Word and ^Word token in INFO text (per topic type), and in BOOK
// text, with counts; also any other use of '%' and '^'.
int cmdTokens(std::vector<EsmFile>& files) {
    std::map<std::string, std::map<std::string, size_t>> counts;  // token -> where -> count
    std::map<std::string, size_t> other;
    std::map<std::string, std::string> examples;
    auto scan = [&](std::string_view text, const std::string& where) {
        for (size_t i = 0; i < text.size(); ++i) {
            const char c = text[i];
            if (c != '%' && c != '^') continue;
            size_t j = i + 1;
            while (j < text.size() && (std::isalnum(uint8_t(text[j])) || text[j] == '_')) ++j;
            if (j == i + 1) {
                other[std::string(text.substr(i, std::min<size_t>(6, text.size() - i))) + " in " + where]++;
                continue;
            }
            std::string tok(1, c);
            for (size_t k = i + 1; k < j; ++k) tok += char(std::tolower(uint8_t(text[k])));
            if (!counts.count(tok) && (counts[tok], true)) examples[tok] = std::string(text.substr(i > 40 ? i - 40 : 0, 80));
            counts[tok][where]++;
            i = j - 1;
        }
    };
    for (auto& f : files) {
        uint8_t type = 0;
        for (const Record& r : f.records()) {
            if (r.tag == fourcc("DIAL")) {
                if (auto d = r.find(fourcc("DATA")); d && !d->data.empty()) type = d->data[0];
            } else if (r.tag == fourcc("INFO")) {
                static const char* names[] = {"topic", "voice", "greeting", "persuasion", "journal"};
                if (auto t = r.find(fourcc("NAME"))) scan(t->str(), type < 5 ? names[type] : "?");
                if (auto b = r.find(fourcc("BNAM"))) scan(b->str(), "result");
            } else if (r.tag == fourcc("BOOK")) {
                if (auto t = r.find(fourcc("TEXT"))) scan(t->str(), "book");
            } else if (r.tag == fourcc("SCPT")) {
                if (auto t = r.find(fourcc("SCTX"))) scan(t->str(), "script");
            } else if (r.tag == fourcc("GMST")) {
                if (auto t = r.find(fourcc("STRV"))) scan(t->str(), "gmst");
            }
        }
    }
    for (auto& [tok, m] : counts) {
        std::printf("%-24s", tok.c_str());
        for (auto& [w, n] : m) std::printf(" %s:%zu", w.c_str(), n);
        std::printf("\n      e.g. ...%s...", examples[tok].c_str());
        std::printf("\n");
    }
    std::printf("-- other %% / ^ uses\n");
    for (auto& [k, n] : other) std::printf("  [%s] x%zu\n", k.c_str(), n);
    return 0;
}
