#include "ash/pack/Json.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace ash::pack {
namespace {
struct Reader {
    std::string_view s;
    size_t i = 0;
    void space() { while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i; }
    bool eat(char c) { space(); if (i < s.size() && s[i] == c) { ++i; return true; } return false; }
    bool word(std::string_view w) { if (s.substr(i, w.size()) != w) return false; i += w.size(); return true; }

    bool hex4(uint32_t& v) {
        if (i + 4 > s.size()) return false;
        v = 0;
        for (int k = 0; k < 4; ++k) {
            const char c = s[i++];
            v = v * 16 + uint32_t(c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 99);
            if (v > 0xFFFF) return false;
        }
        return true;
    }
    bool string(std::string& out) {
        if (!eat('"')) return false;
        while (i < s.size() && s[i] != '"') {
            if (s[i] != '\\') { out += s[i++]; continue; }
            if (++i >= s.size()) return false;
            const char c = s[i++];
            switch (c) {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case 'r': out += '\r'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'u': {
                    uint32_t v, low;
                    if (!hex4(v)) return false;
                    if (v >= 0xD800 && v < 0xDC00 && word("\\u")) {
                        if (!hex4(low)) return false;
                        v = 0x10000 + ((v - 0xD800) << 10) + ((low - 0xDC00) & 0x3FF);
                    }
                    if (v < 0x80) out += char(v);
                    else if (v < 0x800) { out += char(0xC0 | v >> 6); out += char(0x80 | (v & 63)); }
                    else if (v < 0x10000) { out += char(0xE0 | v >> 12); out += char(0x80 | (v >> 6 & 63)); out += char(0x80 | (v & 63)); }
                    else { out += char(0xF0 | v >> 18); out += char(0x80 | (v >> 12 & 63)); out += char(0x80 | (v >> 6 & 63)); out += char(0x80 | (v & 63)); }
                    break;
                }
                default: out += c;
            }
        }
        return i++ < s.size();
    }
    bool value(Json& o, int depth) {
        space();
        if (i >= s.size() || depth > 64) return false;
        const char c = s[i];
        if (c == '"') { o.type = Json::Type::String; return string(o.text); }
        if (c == '{') {
            o.type = Json::Type::Object;
            ++i;
            if (eat('}')) return true;
            do {
                auto& f = o.fields.emplace_back();
                if (!string(f.first) || !eat(':') || !value(f.second, depth + 1)) return false;
            } while (eat(','));
            return eat('}');
        }
        if (c == '[') {
            o.type = Json::Type::Array;
            ++i;
            if (eat(']')) return true;
            do if (!value(o.items.emplace_back(), depth + 1)) return false; while (eat(','));
            return eat(']');
        }
        if (word("null")) return true;
        if (word("true")) { o.type = Json::Type::Bool; o.number = 1; return true; }
        if (word("false")) { o.type = Json::Type::Bool; return true; }
        const size_t from = i;
        while (i < s.size() && std::string_view("+-.0123456789eE").find(s[i]) != std::string_view::npos) ++i;
        if (i == from) return false;
        const std::string n(s.substr(from, i - from));
        char* end = nullptr;
        o.type = Json::Type::Number;
        o.number = std::strtod(n.c_str(), &end);
        return *end == 0;
    }
};
const Json kNull;
}  // namespace

const Json& Json::operator[](std::string_view key) const {
    for (const auto& f : fields) if (f.first == key) return f.second;
    return kNull;
}
Json::Json() = default;
Json::~Json() = default;
Json::Json(const Json&) = default;
Json::Json(Json&&) noexcept = default;
Json& Json::operator=(const Json&) = default;
Json& Json::operator=(Json&&) noexcept = default;

const Json& Json::at(size_t i) const { return i < items.size() ? items[i] : kNull; }

bool Json::parse(std::string_view s, Json& out, size_t* stoppedAt) {
    out = {};
    Reader r{s};
    if (s.substr(0, 3) == "\xEF\xBB\xBF") r.i = 3;
    bool ok = r.value(out, 0);
    if (ok) r.space();
    ok = ok && r.i == s.size();
    if (stoppedAt) *stoppedAt = r.i;
    return ok;
}

std::string jsonString(std::string_view s) {
    std::string o = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if (uint8_t(c) < 32) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o += c;
    }
    return o + "\"";
}
}  // namespace ash::pack
