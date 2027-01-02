#include "ash/dialogue/Dialogue.h"

#include <algorithm>

namespace ash::dialogue {

using esm::fourcc;
using esm::Record;
using esm::Subrecord;
using esm::toLowerAscii;

namespace {

bool equalsNoCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = char(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = char(y - 'A' + 'a');
        if (x != y) return false;
    }
    return true;
}

bool setErr(std::string* err, std::string msg) {
    if (err) *err = std::move(msg);
    return false;
}

const char* const kFunctionNames[fn::Count] = {
    "Reaction Low", "Reaction High", "Rank Requirement", "Reputation", "Health Percent", "PC Reputation",
    "PC Level", "PC Health Percent", "PC Magicka", "PC Fatigue", "PC Strength", "PC Block", "PC Armorer",
    "PC Medium Armor", "PC Heavy Armor", "PC Blunt Weapon", "PC Long Blade", "PC Axe", "PC Spear",
    "PC Athletics", "PC Enchant", "PC Destruction", "PC Alteration", "PC Illusion", "PC Conjuration",
    "PC Mysticism", "PC Restoration", "PC Alchemy", "PC Unarmored", "PC Security", "PC Sneak",
    "PC Acrobatics", "PC Light Armor", "PC Short Blade", "PC Marksman", "PC Mercantile", "PC Speechcraft",
    "PC Hand To Hand", "PC Sex", "PC Expelled", "PC Common Disease", "PC Blight Disease",
    "PC Clothing Modifier", "PC Crime Level", "Same Sex", "Same Race", "Same Faction",
    "Faction Rank Difference", "Detected", "Alarmed", "Choice", "PC Intelligence", "PC Willpower",
    "PC Agility", "PC Speed", "PC Endurance", "PC Personality", "PC Luck", "PC Corprus", "Weather",
    "PC Vampire", "Level", "Attacked", "Talked To PC", "PC Health", "Creature Target", "Friend Hit",
    "Fight", "Hello", "Alarm", "Flee", "Should Attack", "Werewolf", "PC Werewolf Kills",
};

bool validKind(char c) {
    return (c >= '1' && c <= '9') || c == 'A' || c == 'B' || c == 'C';
}

}  // namespace

const char* topicTypeName(TopicType t) {
    switch (t) {
        case TopicType::Topic: return "Topic";
        case TopicType::Voice: return "Voice";
        case TopicType::Greeting: return "Greeting";
        case TopicType::Persuasion: return "Persuasion";
        case TopicType::Journal: return "Journal";
    }
    return "?";
}

const char* compareOpSymbol(CompareOp op) {
    static const char* const s[] = {"=", "!=", ">", ">=", "<", "<="};
    return uint8_t(op) < 6 ? s[uint8_t(op)] : "?";
}

bool compare(CompareOp op, double lhs, double rhs) {
    switch (op) {
        case CompareOp::Equal: return lhs == rhs;
        case CompareOp::NotEqual: return lhs != rhs;
        case CompareOp::Greater: return lhs > rhs;
        case CompareOp::GreaterEqual: return lhs >= rhs;
        case CompareOp::Less: return lhs < rhs;
        case CompareOp::LessEqual: return lhs <= rhs;
    }
    return false;
}

const char* functionName(uint8_t code) { return code < fn::Count ? kFunctionNames[code] : ""; }

bool Condition::isNegated() const { return kind >= ConditionKind::NotId; }

bool decodeCondition(std::string_view s, Condition& out, std::string* err) {
    out = Condition{};
    if (s.size() < 5) return setErr(err, "SCVR shorter than 5 bytes");
    if (s[0] < '0' || s[0] > '5') return setErr(err, "SCVR slot not '0'..'5'");
    out.slot = uint8_t(s[0] - '0');
    if (!validKind(s[1])) return setErr(err, "SCVR unknown condition type");
    out.kind = ConditionKind(s[1]);
    if (s[4] < '0' || s[4] > '5') return setErr(err, "SCVR unknown comparison");
    out.op = CompareOp(s[4] - '0');
    // Bytes 2-3 depend on the kind (spec §4.2).
    const char a = s[2], b = s[3];
    switch (out.kind) {
        case ConditionKind::Function:
            if (a < '0' || a > '9' || b < '0' || b > '9') return setErr(err, "SCVR function code not two digits");
            out.function = uint8_t((a - '0') * 10 + (b - '0'));
            if (out.function >= fn::Count) return setErr(err, "SCVR function code out of range");
            if (s.size() != 5) return setErr(err, "SCVR function with a name");
            return true;
        case ConditionKind::Global:
        case ConditionKind::Local:
        case ConditionKind::NotLocal:
            if ((a != 's' && a != 'l' && a != 'f') || b != 'X') return setErr(err, "SCVR variable type not s/l/f + X");
            out.varType = a;
            break;
        default: {
            static const char kCode[] = {'J', 'I', 'D', 'X', 'F', 'C', 'R', 'L'};  // Journal .. NotCell
            const int i = out.kind <= ConditionKind::NotClass ? int(char(out.kind) - '4') : int(char(out.kind) - 'A' + 6);
            if (a != kCode[i] || b != 'X') return setErr(err, "SCVR code letters do not match the type");
            break;
        }
    }
    out.name.assign(s.substr(5));
    if (out.name.empty()) return setErr(err, "SCVR without a name");
    return true;
}

std::string encodeCondition(const Condition& c) {
    std::string s;
    s += char('0' + c.slot);
    s += char(c.kind);
    switch (c.kind) {
        case ConditionKind::Function:
            s += char('0' + c.function / 10);
            s += char('0' + c.function % 10);
            break;
        case ConditionKind::Global:
        case ConditionKind::Local:
        case ConditionKind::NotLocal:
            s += c.varType;
            s += 'X';
            break;
        case ConditionKind::Journal: s += "JX"; break;
        case ConditionKind::Item: s += "IX"; break;
        case ConditionKind::Dead: s += "DX"; break;
        case ConditionKind::NotId: s += "XX"; break;
        case ConditionKind::NotFaction: s += "FX"; break;
        case ConditionKind::NotClass: s += "CX"; break;
        case ConditionKind::NotRace: s += "RX"; break;
        case ConditionKind::NotCell: s += "LX"; break;
    }
    s += char('0' + uint8_t(c.op));
    if (c.kind != ConditionKind::Function) s += c.name;
    return s;
}

bool decodeResponse(const Record& r, Response& out, std::string* err) {
    out = Response{};
    out.recordFlags = r.flags;
    bool haveData = false, haveId = false;
    Condition* pending = nullptr;  // SCVR waiting for its INTV/FLTV
    for (const Subrecord& s : r.subrecords()) {
        const auto text = [&] { return std::string(s.str()); };
        switch (s.tag) {
            case fourcc("INAM"): out.id = text(); haveId = true; break;
            case fourcc("PNAM"): out.prev = text(); break;
            case fourcc("NNAM"): out.next = text(); break;
            case fourcc("DATA"):
                if (s.data.size() != 12) return setErr(err, "INFO DATA not 12 bytes");
                out.type = TopicType(s.get<uint32_t>(0));
                out.disposition = s.get<int32_t>(4);
                out.npcRank = int8_t(s.data[8]);
                out.gender = int8_t(s.data[9]);
                out.pcRank = int8_t(s.data[10]);
                out.dataUnknown = s.data[11];
                haveData = true;
                break;
            case fourcc("ONAM"): out.actor = text(); break;
            case fourcc("RNAM"): out.race = text(); break;
            case fourcc("CNAM"): out.cls = text(); break;
            case fourcc("FNAM"): out.faction = text(); break;
            case fourcc("ANAM"): out.cell = text(); break;
            case fourcc("DNAM"): out.pcFaction = text(); break;
            case fourcc("SNAM"): out.sound = text(); break;
            case fourcc("NAME"): out.text = text(); break;
            case fourcc("BNAM"): out.result = text(); break;
            case fourcc("QSTN"): out.questName = !s.data.empty() && s.data[0] != 0; break;
            case fourcc("QSTF"): out.questFinished = !s.data.empty() && s.data[0] != 0; break;
            case fourcc("QSTR"): out.questRestart = !s.data.empty() && s.data[0] != 0; break;
            case fourcc("DELE"): out.deleted = true; break;
            case fourcc("SCVR"): {
                if (pending) return setErr(err, "SCVR without a value");
                Condition c;
                std::string e;
                // The payload is not NUL-terminated in the masters; tolerate a trailing NUL anyway.
                const std::string_view raw = s.str();
                if (!decodeCondition(raw, c, &e)) return setErr(err, e + " ('" + std::string(raw) + "')");
                out.conditions.push_back(std::move(c));
                pending = &out.conditions.back();
                break;
            }
            case fourcc("INTV"):
            case fourcc("FLTV"):
                if (!pending || s.data.size() != 4) return setErr(err, "INTV/FLTV without SCVR");
                pending->isFloat = s.tag == fourcc("FLTV");
                if (pending->isFloat) pending->floatValue = s.get<float>(0);
                else pending->intValue = s.get<int32_t>(0);
                pending = nullptr;
                break;
            default:
                break;  // a part we do not know: the rest of the line is as good as ever
        }
    }
    if (pending) return setErr(err, "SCVR without a value");
    if (!haveId) return setErr(err, "INFO without INAM");
    if (!haveData && !out.deleted) return setErr(err, "INFO without DATA");
    return true;
}

const Response* Topic::questNameEntry() const {
    for (const Response& r : responses)
        if (r.questName) return &r;
    return nullptr;
}

const Response* Topic::journalEntry(int32_t index) const {
    // The quest-name entry is skipped unless it is the only entry with this index (spec §6).
    const Response* name = questNameEntry();
    for (const Response& r : responses)
        if (&r != name && r.disposition == index) return &r;
    return name && name->disposition == index ? name : nullptr;
}

// ---- Merge -----------------------------------------------------------------------------------

void DialogueDatabase::addOwn(std::string_view topic, Response r) {
    Topic& t = topicFor(topic, TopicType::Topic, uint16_t(0));
    r.type = TopicType::Topic;
    t.responses.push_back(std::move(r));
}

Topic& DialogueDatabase::topicFor(std::string_view id, TopicType type, uint16_t fileIndex) {
    const std::string key = toLowerAscii(id);
    auto it = index_.find(key);
    if (it == index_.end()) {
        index_.emplace(key, topics_.size());
        Topic t;
        t.id = std::string(id);
        t.type = type;
        t.sourceFiles.push_back(fileIndex);
        topics_.push_back(std::move(t));
        ++stats_.topicsAdded;
        return topics_.back();
    }
    Topic& t = topics_[it->second];
    if (t.type != type) {
        ++stats_.topicTypeChanged;
        t.type = type;  // later file wins (U: never happens in the masters)
    }
    if (t.sourceFiles.empty() || t.sourceFiles.back() != fileIndex) t.sourceFiles.push_back(fileIndex);
    ++stats_.topicsReopened;
    return t;
}

void DialogueDatabase::place(Topic& t, Response&& r) {
    auto& list = t.responses;
    auto findId = [&](const std::string& id) -> ptrdiff_t {
        if (id.empty()) return -1;
        for (size_t i = 0; i < list.size(); ++i)
            if (list[i].id == id) return ptrdiff_t(i);
        return -1;
    };
    // Inserts at the position given by PNAM, else NNAM, else the front/end (spec §5.2).
    auto insert = [&](Response&& x) {
        if (x.prev.empty()) {
            list.insert(list.begin(), std::move(x));
            ++stats_.placedAtFront;
            return;
        }
        if (ptrdiff_t p = findId(x.prev); p >= 0) {
            list.insert(list.begin() + p + 1, std::move(x));
            ++stats_.placedByPrev;
            return;
        }
        if (ptrdiff_t n = findId(x.next); n >= 0) {
            list.insert(list.begin() + n, std::move(x));
            ++stats_.placedByNext;
            return;
        }
        list.push_back(std::move(x));
        ++stats_.placedAtEnd;
    };

    const ptrdiff_t existing = findId(r.id);
    if (existing < 0) {
        if (r.deleted) return;  // deleting something we never saw
        ++stats_.infosAdded;
        waiting_.push_back(r.id);
        insert(std::move(r));
        return;
    }
    if (r.deleted) {
        list.erase(list.begin() + existing);
        ++stats_.infosDeleted;
        return;
    }
    ++stats_.infosReplaced;
    r.firstFile = list[size_t(existing)].firstFile;
    if (placement_ == OverridePlacement::FollowPrevious) {
        const std::string& currentPrev = existing > 0 ? list[size_t(existing) - 1].id : std::string();
        if (r.prev != currentPrev && (r.prev.empty() || findId(r.prev) >= 0)) {
            list.erase(list.begin() + existing);
            ++stats_.infosMoved;
            insert(std::move(r));
            return;
        }
    }
    waiting_.push_back(r.id);
    list[size_t(existing)] = std::move(r);
}

// Puts a line behind the one its file wants before it, if that file's author moved it. Lines of files that one knew nothing of do not count: a plugin
// made before another was there only repeats its neighbours as they were.
void DialogueDatabase::follow(Topic& t, const std::string& id) {
    auto& list = t.responses;
    const auto at = [&](const std::string& of) { return std::find_if(list.begin(), list.end(), [&](const Response& r) { return r.id == of; }) - list.begin(); };
    const ptrdiff_t now = at(id), end = ptrdiff_t(list.size());
    if (now == end) return;
    ptrdiff_t from = 0;  // where it would stand
    if (!list[size_t(now)].prev.empty()) {
        const ptrdiff_t p = at(list[size_t(now)].prev);
        if (p == end || p == now) return;  // not there: it stays
        from = p + 1;
    }
    bool moved = from > now;
    for (ptrdiff_t i = from; i < now && !moved; ++i) moved = list[size_t(i)].firstFile < known_.size() && known_[list[size_t(i)].firstFile];
    if (!moved) return;
    Response r = std::move(list[size_t(now)]);
    list.erase(list.begin() + now);
    list.insert(list.begin() + (from > now ? from - 1 : from), std::move(r));
    ++stats_.infosMoved;
}

// At the end of a topic: the file's lines find their places, each after the one it follows has.
void DialogueDatabase::settle(Topic* t) {
    const bool mixed = t && placement_ == OverridePlacement::Merge && !waiting_.empty() &&
        std::any_of(t->responses.begin(), t->responses.end(), [&](const Response& r) { return r.firstFile != t->responses.front().firstFile || r.firstFile != r.sourceFile; });
    if (mixed) {
        std::unordered_map<std::string, std::string> before;  // those still to be looked at
        for (const Response& r : t->responses) before.emplace(r.id, r.prev);
        std::unordered_map<std::string, std::string> open;
        for (const std::string& id : waiting_) if (const auto it = before.find(id); it != before.end()) open.insert(*it);
        for (const std::string& id : waiting_) {
            std::vector<std::string> chain;
            for (std::string at = id;;) {
                const auto it = open.find(at);
                if (it == open.end()) break;
                chain.push_back(at);
                at = it->second;
                open.erase(it);
            }
            for (auto it = chain.rbegin(); it != chain.rend(); ++it) follow(*t, *it);
        }
    }
    waiting_.clear();
}

bool DialogueDatabase::addFile(const esm::EsmFile& file, uint16_t fileIndex, std::string& err) {
    Topic* current = nullptr;
    size_t left = 0;
    if (names_.size() <= fileIndex) names_.resize(size_t(fileIndex) + 1);
    names_[fileIndex] = toLowerAscii(file.fileName());
    known_.assign(names_.size(), 0);
    known_[fileIndex] = 1;
    for (const esm::MasterRef& m : file.header().masters)
        for (size_t i = 0; i < names_.size(); ++i) if (names_[i] == toLowerAscii(m.name)) known_[i] = 1;
    const auto leftOut = [&](const std::string& what) {
        if (left++ == 0) err = what;
    };
    for (const Record& rec : file.records()) {
        if (rec.tag != fourcc("INFO")) settle(current);
        if (rec.tag == fourcc("DIAL")) {
            auto data = rec.find(fourcc("DATA"));
            // DATA is one byte in the masters (spec §2); a 4-byte form is tolerated.
            const bool typed = data && !data->data.empty() && data->data[0] <= uint8_t(TopicType::Journal);
            // Without a kind that makes sense: of a topic there is already, it is known; a new one is left out with its lines.
            const Topic* known = typed ? nullptr : find(rec.id());
            if (rec.find(fourcc("DELE"))) {  // nobody says any of it any more; lines that follow would be new ones
                current = nullptr;
                if (const auto it = index_.find(toLowerAscii(rec.id())); it != index_.end()) {
                    stats_.infosDeleted += topics_[it->second].responses.size();
                    topics_[it->second].responses.clear();
                    current = &topics_[it->second];
                }
                continue;
            }
            if (!typed && !known) {
                current = nullptr;
                leftOut("topic '" + std::string(rec.id()) + "': of no known kind");
                continue;
            }
            current = &topicFor(rec.id(), typed ? TopicType(data->data[0]) : known->type, fileIndex);
            continue;
        }
        if (rec.tag != fourcc("INFO")) {
            current = nullptr;  // INFOs belong to the DIAL immediately before them
            continue;
        }
        if (!current) {
            ++stats_.infoWithoutTopic;
            continue;
        }
        Response r;
        std::string e;
        if (!decodeResponse(rec, r, &e)) {
            leftOut("a line of '" + current->id + "': " + e);  // that line alone
            continue;
        }
        r.sourceFile = r.firstFile = fileIndex;
        place(*current, std::move(r));
    }
    settle(current);
    if (left) err = file.fileName() + ": " + std::to_string(left) + " left out of its talk, the first: " + err;
    return left == 0;
}

const Topic* DialogueDatabase::find(std::string_view id) const {
    auto it = index_.find(toLowerAscii(id));
    return it == index_.end() ? nullptr : &topics_[it->second];
}

ChainCheck DialogueDatabase::check(const Topic& t) const {
    ChainCheck c;
    std::unordered_map<std::string, size_t> pos;
    for (size_t i = 0; i < t.responses.size(); ++i)
        if (!pos.emplace(t.responses[i].id, i).second) ++c.duplicates;
    for (size_t i = 0; i < t.responses.size(); ++i) {
        const Response& r = t.responses[i];
        const std::string& prev = i > 0 ? t.responses[i - 1].id : std::string();
        const std::string& next = i + 1 < t.responses.size() ? t.responses[i + 1].id : std::string();
        if (i > 0) ++c.links;
        if (r.prev != prev) ++c.prevMismatch;
        if (r.next != next) ++c.nextMismatch;
        if (!r.prev.empty() && !pos.count(r.prev)) ++c.dangling;
        if (!r.next.empty() && !pos.count(r.next)) ++c.dangling;
    }
    return c;
}

// ---- Runtime filter --------------------------------------------------------------------------

bool conditionPasses(const Condition& c, const DialogueContext& ctx) {
    const double rhs = c.value();
    double v = 0;
    switch (c.kind) {
        case ConditionKind::Function:
            if (!ctx.function(c.function, v)) return false;
            return compare(c.op, v, rhs);
        case ConditionKind::Global:
            if (!ctx.global(c.name, v)) return false;
            return compare(c.op, v, rhs);
        case ConditionKind::Local:
            // A speaker without the variable fails the condition (I).
            if (!ctx.speakerLocal(c.name, v)) return false;
            return compare(c.op, v, rhs);
        case ConditionKind::Journal: return compare(c.op, ctx.journalIndex(c.name), rhs);
        case ConditionKind::Item: return compare(c.op, ctx.itemCount(c.name), rhs);
        case ConditionKind::Dead: return compare(c.op, ctx.deadCount(c.name), rhs);
        // Negated speaker filters: pass when the speaker does NOT have the property. The comparison
        // and value are ignored: the masters write both "= 0" and "= 1" for the same intent (spec §4.5).
        case ConditionKind::NotId: return !equalsNoCase(ctx.speakerId(), c.name);
        case ConditionKind::NotFaction: return !equalsNoCase(ctx.speakerFaction(), c.name);
        case ConditionKind::NotClass: return !equalsNoCase(ctx.speakerClass(), c.name);
        case ConditionKind::NotRace: return !equalsNoCase(ctx.speakerRace(), c.name);
        case ConditionKind::NotCell: {
            const std::string cell = ctx.speakerCell();
            return !(cell.size() >= c.name.size() && equalsNoCase(std::string_view(cell).substr(0, c.name.size()), c.name));
        }
        case ConditionKind::NotLocal: return !ctx.speakerLocal(c.name, v);
    }
    return false;
}

bool matches(const Response& r, const DialogueContext& ctx, Reject* why, size_t* failedCondition) {
    auto fail = [&](Reject w) {
        if (why) *why = w;
        return false;
    };
    if (why) *why = Reject::None;
    if (r.deleted) return fail(Reject::Deleted);
    if (!r.actor.empty() && !equalsNoCase(ctx.speakerId(), r.actor)) return fail(Reject::Actor);
    if (!r.race.empty() && !equalsNoCase(ctx.speakerRace(), r.race)) return fail(Reject::Race);
    if (!r.cls.empty() && !equalsNoCase(ctx.speakerClass(), r.cls)) return fail(Reject::Class);
    if (!r.faction.empty()) {
        // "FFFF" selects speakers in no faction (spec §3.2).
        if (r.faction == "FFFF") {
            if (!ctx.speakerFaction().empty()) return fail(Reject::Faction);
        } else if (!equalsNoCase(ctx.speakerFaction(), r.faction)) {
            return fail(Reject::Faction);
        }
    }
    if (r.npcRank >= 0 && ctx.speakerRank() < r.npcRank) return fail(Reject::NpcRank);
    if (!r.cell.empty()) {
        // ANAM matches the start of the cell name, so "Balmora" covers "Balmora, Guild of Mages" (I).
        const std::string cell = ctx.speakerCell();
        if (cell.size() < r.cell.size() || !equalsNoCase(std::string_view(cell).substr(0, r.cell.size()), r.cell))
            return fail(Reject::Cell);
    }
    if (!r.pcFaction.empty()) {
        if (r.pcFaction == "FFFF") {
            // U: no such value observed in DNAM.
        } else if (!ctx.playerInFaction(r.pcFaction)) {
            return fail(Reject::PcFaction);
        }
    }
    if (r.pcRank >= 0) {
        // PC rank in the DNAM faction if given, else in the speaker's faction (I).
        const std::string fac = !r.pcFaction.empty() ? r.pcFaction : ctx.speakerFaction();
        if (fac.empty() || ctx.playerRank(fac) < r.pcRank) return fail(Reject::PcRank);
    }
    if (r.gender >= 0 && (r.gender == 1) != ctx.speakerFemale()) return fail(Reject::Gender);
    if (r.type != TopicType::Journal && ctx.disposition() < r.disposition) return fail(Reject::Disposition);
    for (size_t i = 0; i < r.conditions.size(); ++i)
        if (!conditionPasses(r.conditions[i], ctx)) {
            if (failedCondition) *failedCondition = i;
            return fail(Reject::Condition);
        }
    return true;
}

const Response* selectResponse(const Topic& topic, const DialogueContext& ctx) {
    if (topic.type == TopicType::Journal) return nullptr;
    // The refusal topics read the disposition the other way round: the line is for someone liked less than that (I:
    // otherwise every shopkeeper refuses a stranger of ordinary standing).
    const std::string id = esm::toLowerAscii(topic.id);
    const bool refusal = id == "service refusal" || id == "info refusal";
    for (const Response& r : topic.responses) {
        if (refusal && r.disposition > 0) {
            if (ctx.disposition() >= r.disposition) continue;
            Response rest = r;
            rest.disposition = 0;
            if (matches(rest, ctx)) return &r;
        } else if (matches(r, ctx)) {
            return &r;
        }
    }
    return nullptr;
}

}  // namespace ash::dialogue
