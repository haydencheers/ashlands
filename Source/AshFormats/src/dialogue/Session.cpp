#include "ash/dialogue/Session.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace ash::dialogue {

using esm::toLowerAscii;
using esm::toUtf8;

namespace {

char lowerAscii(char c) { return (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c; }

bool isAsciiAlnum(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); }

// Letters for link boundaries: ASCII letters and digits, and every non-ASCII byte (UTF-8 letters).
bool isWordByte(char c) { return isAsciiAlnum(c) || (uint8_t(c) & 0x80) != 0; }

// Characters of a substitution token name.
bool isTokenChar(char c) { return isAsciiAlnum(c) || c == '_'; }

}  // namespace

// ---- MapTextVariables -------------------------------------------------------------------------

void MapTextVariables::set(std::string_view name, std::string value) { values_[toLowerAscii(name)] = std::move(value); }

std::string MapTextVariables::formatGlobal(float v) {
    char buf[64];
    if (std::isfinite(v) && v == std::floor(v) && std::fabs(v) < 2147483648.0f)
        std::snprintf(buf, sizeof buf, "%d", int(v));
    else
        std::snprintf(buf, sizeof buf, "%g", double(v));
    return buf;
}

bool MapTextVariables::value(std::string_view name, std::string& out) const {
    const std::string key = toLowerAscii(name);
    if (auto it = values_.find(key); it != values_.end()) {
        out = it->second;
        return true;
    }
    if (world_) {
        const auto& g = world_->globals();
        if (auto it = g.find(key); it != g.end()) {
            out = formatGlobal(it->second);
            return true;
        }
    }
    return false;
}

// ---- Choice -----------------------------------------------------------------------------------

bool ChoiceContext::function(uint8_t code, double& value) const {
    if (code == fn::Choice) {
        value = choice_;
        return true;
    }
    return base_.function(code, value);
}

std::vector<ChoiceOption> parseChoices(std::string_view src) {
    std::vector<ChoiceOption> out;
    size_t pos = 0;
    while (pos < src.size()) {
        size_t eol = src.find_first_of("\r\n", pos);
        if (eol == std::string_view::npos) eol = src.size();
        const std::string_view line = src.substr(pos, eol - pos);
        pos = eol + 1;
        // Find the word "choice" outside quotes and comments.
        size_t i = 0;
        bool found = false;
        while (i < line.size()) {
            const char c = line[i];
            if (c == ';') break;
            if (c == '"') {
                const size_t q = line.find('"', i + 1);
                i = q == std::string_view::npos ? line.size() : q + 1;
                continue;
            }
            if (isTokenChar(c)) {
                size_t j = i;
                while (j < line.size() && isTokenChar(line[j])) ++j;
                if (j - i == 6 && toLowerAscii(line.substr(i, 6)) == "choice") {
                    i = j;
                    found = true;
                    break;
                }
                i = j;
                continue;
            }
            ++i;
        }
        if (!found) continue;
        // Arguments: text then number, repeated. Separators: blanks, commas, a colon.
        std::vector<ChoiceOption> opts;
        bool wantText = true;
        while (i < line.size()) {
            const char c = line[i];
            if (c == ' ' || c == '\t' || c == ',' || c == ':') { ++i; continue; }
            if (c == ';') break;
            std::string tok;
            if (c == '"') {
                const size_t q = line.find('"', i + 1);
                const size_t e = q == std::string_view::npos ? line.size() : q;
                tok = std::string(line.substr(i + 1, e - i - 1));
                i = q == std::string_view::npos ? line.size() : q + 1;
            } else {
                size_t j = i;
                while (j < line.size() && line[j] != ' ' && line[j] != '\t' && line[j] != ',') ++j;
                tok = std::string(line.substr(i, j - i));
                i = j;
            }
            if (wantText) {
                opts.push_back({tok, 0});
            } else {
                opts.back().value = std::atoi(tok.c_str());
            }
            wantText = !wantText;
        }
        if (!wantText) opts.pop_back();  // text without a number
        out = std::move(opts);
    }
    return out;
}

// ---- Session ----------------------------------------------------------------------------------

Session::Session(const DialogueDatabase& db, const esm::WorldDatabase& world) : db_(db), world_(world) {
    for (const Topic& t : db_.topics()) {
        if (t.type != TopicType::Topic || t.id.empty()) continue;
        std::string lower = toLowerAscii(toUtf8(t.id));
        linkTopics_[uint8_t(lower[0])].push_back({std::move(lower), &t});
    }
    for (auto& bucket : linkTopics_)
        std::stable_sort(bucket.begin(), bucket.end(), [](const LinkTopic& a, const LinkTopic& b) { return a.lower.size() > b.lower.size(); });
}

Line Session::makeLine(const Topic* topic, const Response* r, const TextVariables* vars) const {
    Line line;
    if (topic) line.topic = topic->id;
    if (!r) return line;
    line.response = r;
    line.text = toUtf8(r->text);
    if (vars) line.text = substitute(line.text, *vars);
    line.links = takeMarks(line.text);
    line.result = r->result;
    return line;
}

Line Session::greeting(const DialogueContext& ctx, const TextVariables* vars) const {
    for (int i = 0; i <= 9; ++i) {
        const std::string id = "Greeting " + std::to_string(i);
        const Topic* t = db_.find(id);
        if (!t) continue;
        if (const Response* r = selectResponse(*t, ctx)) return makeLine(t, r, vars);
    }
    return {};
}

// A line the speaker would give if they liked the player better: asking gets an "Info Refusal".
static bool heldBack(const Topic& topic, const DialogueContext& ctx) {
    if (topic.type != TopicType::Topic || selectResponse(topic, ctx)) return false;
    for (const Response& r : topic.responses) {
        if (ctx.disposition() >= r.disposition) continue;
        Response rest = r;
        rest.disposition = 0;
        if (matches(rest, ctx)) return true;
    }
    return false;
}

std::vector<std::string> Session::availableTopics(const std::vector<std::string>& known, const DialogueContext& ctx) const {
    std::vector<const Topic*> found;
    for (const std::string& k : known) {
        const Topic* t = db_.find(k);
        if (!t || t->type != TopicType::Topic) continue;
        if (std::find(found.begin(), found.end(), t) != found.end()) continue;
        if (selectResponse(*t, ctx) || heldBack(*t, ctx)) found.push_back(t);
    }
    std::sort(found.begin(), found.end(), [](const Topic* a, const Topic* b) {
        const std::string la = toLowerAscii(a->id), lb = toLowerAscii(b->id);
        return la != lb ? la < lb : a->id < b->id;
    });
    std::vector<std::string> out;
    out.reserve(found.size());
    for (const Topic* t : found) out.push_back(t->id);
    return out;
}

Line Session::respond(std::string_view topic, const DialogueContext& ctx, const TextVariables* vars) const {
    const Topic* t = db_.find(topic);
    if (!t) return {};
    if (heldBack(*t, ctx))
        if (const Topic* no = db_.find("info refusal"))
            if (const Response* r = selectResponse(*no, ctx)) return makeLine(t, r, vars);
    return makeLine(t, selectResponse(*t, ctx), vars);
}

Line Session::special(std::string_view topicId, const DialogueContext& ctx, const TextVariables* vars) const {
    return respond(topicId, ctx, vars);
}

Line Session::choose(std::string_view topic, int choice, const DialogueContext& ctx, const TextVariables* vars) const {
    const ChoiceContext withChoice(ctx, choice);
    // First among the lines that wait for an answer: one for everybody that stands before them would swallow it (Milyn Faram's scrolls).
    if (const Topic* t = db_.find(topic); t && t->type != TopicType::Journal)
        for (const Response& r : t->responses)
            if (std::any_of(r.conditions.begin(), r.conditions.end(), [](const Condition& c) { return c.kind == ConditionKind::Function && c.function == fn::Choice; }) &&
                matches(r, withChoice))
                return makeLine(t, &r, vars);
    return respond(topic, withChoice, vars);
}

std::string Session::substitute(std::string_view text, const TextVariables& vars) const {
    std::string out;
    out.reserve(text.size() + 32);
    size_t i = 0;
    while (i < text.size()) {
        const char c = text[i];
        if (c != '%' && c != '^') {
            out += c;
            ++i;
            continue;
        }
        size_t j = i + 1;
        while (j < text.size() && isTokenChar(text[j])) ++j;
        bool replaced = false;
        if (j > i + 1) {
            const std::string word = toLowerAscii(text.substr(i + 1, j - i - 1));
            std::string value;
            for (size_t len = word.size(); len > 0 && !replaced; --len) {
                if (vars.value(std::string_view(word).substr(0, len), value)) {
                    out += value;
                    out.append(text.substr(i + 1 + len, j - i - 1 - len));
                    replaced = true;
                }
            }
        }
        if (!replaced) out.append(text.substr(i, j - i));
        i = j;
    }
    return out;
}

std::vector<TextSpan> Session::findLinks(std::string_view text) const {
    std::vector<TextSpan> out;
    size_t i = 0;
    while (i < text.size()) {
        if (i > 0 && isWordByte(text[i - 1]) && isWordByte(text[i])) {
            ++i;
            continue;
        }
        const auto& bucket = linkTopics_[uint8_t(lowerAscii(text[i]))];
        size_t matched = 0;
        for (const LinkTopic& lt : bucket) {
            const size_t n = lt.lower.size();
            if (i + n > text.size()) continue;
            bool eq = true;
            for (size_t k = 0; k < n && eq; ++k) eq = lowerAscii(text[i + k]) == lt.lower[k];
            if (!eq) continue;
            // Whole words: no letter may continue the match on either side.
            // A topic of several words may be said in the plural: "cave rats" is the topic "cave rat".
            const bool bPlural = i + n < text.size() && lowerAscii(text[i + n]) == 's' && lt.lower.find(' ') != std::string::npos
                && (i + n + 1 == text.size() || !isWordByte(text[i + n + 1]));
            if (i + n < text.size() && isWordByte(lt.lower[n - 1]) && isWordByte(text[i + n]) && !bPlural) continue;
            out.push_back({i, i + n, lt.topic->id});
            matched = n;
            break;
        }
        i += matched ? matched : 1;
    }
    return out;
}

std::vector<TextSpan> Session::takeMarks(std::string& text) const {
    if (text.find('@') == std::string::npos) return findLinks(text);
    std::vector<TextSpan> marked;
    std::string plain;
    size_t i = 0;
    while (i < text.size()) {
        if (text[i] == '@') {
            const size_t end = text.find_first_of("@#\r\n", i + 1);
            if (end != std::string::npos && text[end] == '#' && end > i + 1) {
                const std::string name = text.substr(i + 1, end - i - 1);
                const Topic* t = db_.find(name);
                if (t && t->type == TopicType::Topic) marked.push_back({plain.size(), plain.size() + name.size(), t->id});
                plain += name;
                i = end + 1;
                continue;
            }
        }
        plain += text[i++];
    }
    text = std::move(plain);
    std::vector<TextSpan> out = marked;
    for (TextSpan& s : findLinks(text)) {
        const bool taken = std::any_of(marked.begin(), marked.end(), [&s](const TextSpan& m) { return s.begin < m.end && m.begin < s.end; });
        if (!taken) out.push_back(std::move(s));
    }
    std::sort(out.begin(), out.end(), [](const TextSpan& a, const TextSpan& b) { return a.begin < b.begin; });
    return out;
}

std::string Session::journalText(std::string_view quest, int index, const TextVariables& vars) const {
    return substitute(journalText(quest, index), vars);
}

std::string Session::journalText(std::string_view quest, int index) const {
    const Topic* t = db_.find(quest);
    if (!t || t->type != TopicType::Journal) return {};
    const Response* r = t->journalEntry(index);
    return r ? toUtf8(r->text) : std::string();
}

std::string Session::questName(std::string_view quest) const {
    const Topic* t = db_.find(quest);
    if (!t || t->type != TopicType::Journal) return {};
    const Response* r = t->questNameEntry();
    return r ? toUtf8(r->text) : std::string();
}

bool Session::questFinished(std::string_view quest, int index) const {
    const Topic* t = db_.find(quest);
    if (!t || t->type != TopicType::Journal) return false;
    const Response* r = t->journalEntry(index);
    return r && r->questFinished;
}

std::string Session::rankName(std::string_view faction, int rank) const {
    const esm::FactionData* f = world_.findFaction(faction);
    return f ? toUtf8(f->rankName(rank)) : std::string();
}

}  // namespace ash::dialogue
