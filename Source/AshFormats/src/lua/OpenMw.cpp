#include "ash/lua/OpenMw.h"

#include <algorithm>
#include <cctype>

namespace ash::lua {

namespace {
const char* const kLayer[] = {
#include "OpenMwUtil.inl"
    ,
#include "OpenMwThings.inl"
    ,
#include "OpenMwCore.inl"
};
}  // namespace

std::vector<OmwScript> parseOmwScripts(std::string_view text, std::vector<std::string>& notes) {
    static const char* const known[] = {"GLOBAL", "MENU", "PLAYER", "CUSTOM", "LOAD", "ACTIVATOR", "ARMOR", "BOOK", "CLOTHING", "CONTAINER", "CREATURE", "DOOR", "INGREDIENT", "LIGHT", "MISC_ITEM",
                                        "NPC", "POTION", "WEAPON", "APPARATUS", "LOCKPICK", "PROBE", "REPAIR"};
    std::vector<OmwScript> out;
    if (text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
    for (size_t at = 0, n = 1; at <= text.size(); ++n) {
        size_t end = text.find('\n', at);
        if (end == std::string_view::npos) end = text.size();
        std::string line(text.substr(at, end - at));
        at = end + 1;
        if (const size_t h = line.find('#'); h != std::string::npos) line.erase(h);
        const auto trim = [](std::string s) {
            while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
            size_t i = 0;
            while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
            return s.substr(i);
        };
        line = trim(line);
        if (line.empty()) continue;
        const size_t colon = line.find(':');
        OmwScript s;
        if (colon != std::string::npos) s.path = trim(line.substr(colon + 1));
        std::replace(s.path.begin(), s.path.end(), '\\', '/');
        bool good = s.path.size() > 4 && s.path.find("..") == std::string::npos;
        std::string word;
        for (const char c : line.substr(0, colon == std::string::npos ? 0 : colon) + " ") {
            if (c != ',' && !std::isspace(static_cast<unsigned char>(c))) {
                word += char(std::toupper(static_cast<unsigned char>(c)));
                continue;
            }
            if (word.empty()) continue;
            good = good && std::any_of(std::begin(known), std::end(known), [&](const char* k) { return word == k; });
            s.flags.push_back(std::move(word));
            word.clear();
        }
        if (good && !s.flags.empty()) out.push_back(std::move(s));
        else notes.push_back("line " + std::to_string(n) + " makes no sense: " + line);
    }
    return out;
}

Result openOpenMw(State& state, const std::vector<OmwScript>& scripts) {
    std::string layer;  // one text: its parts share their names
    for (const char* p : kLayer) layer += p;
    Result r = state.prepare(layer, "openmw");
    if (!r.ok) return r;
    std::string list;
    for (const OmwScript& s : scripts) {
        for (const std::string& f : s.flags) list += f + " ";
        list += "|" + s.path + "\n";
    }
    return state.call("list", {list});
}

Result callOpenMw(State& state, const std::string& name, const Values& in, Values* out) {
    Result r = state.call(name, in, out);
    if (r.stopped) state.call("cut", {r.error.substr(0, r.error.find('\n'))});
    return r;
}

}  // namespace ash::lua
