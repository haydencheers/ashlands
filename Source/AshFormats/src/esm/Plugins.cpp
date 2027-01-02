#include "ash/esm/Plugins.h"

#include "ash/esm/EsmFile.h"
#include "ash/vfs/Ownership.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <sstream>

namespace ash::esm {

namespace fs = std::filesystem;

namespace {

fs::path wide(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string text(const std::u8string& s) { return std::string(s.begin(), s.end()); }
std::string narrow(const fs::path& p) { return text(p.generic_u8string()); }

bool ours(const std::string& name) {
    for (const std::string& m : vfs::requiredMasters())
        if (toLowerAscii(m) == toLowerAscii(name)) return true;
    return false;
}

bool isPlugin(const fs::path& p) {
    const std::string e = toLowerAscii(text(p.extension().u8string()));
    return e == ".esm" || e == ".esp" || e == ".omwaddon";
}

}  // namespace

bool readPluginHeader(const std::string& path, PluginFile& out) {
    out = {};
    const fs::path p = wide(path);
    out.name = text(p.filename().u8string());
    out.path = path;
    out.isMaster = toLowerAscii(text(p.extension().u8string())) == ".esm";
    std::error_code ec;
    out.size = fs::file_size(p, ec);
    std::ifstream in(p, std::ios::binary);
    std::vector<uint8_t> head(16);
    if (!in || !in.read(reinterpret_cast<char*>(head.data()), 16) || std::string(head.begin(), head.begin() + 4) != "TES3") {
        out.error = "it is no plugin of this game";
        return false;
    }
    const uint32_t body = uint32_t(head[4]) | uint32_t(head[5]) << 8 | uint32_t(head[6]) << 16 | uint32_t(head[7]) << 24;
    if (body > (1u << 20)) {
        out.error = "it is damaged";
        return false;
    }
    head.resize(16 + size_t(body));
    EsmFile f;
    EsmError e;
    if (!in.read(reinterpret_cast<char*>(head.data()) + 16, std::streamsize(body)) || !f.loadFromMemory(std::move(head), out.name, e)) {
        out.error = "it is damaged";
        return false;
    }
    out.author = f.header().author;
    out.description = f.header().description;
    for (const MasterRef& m : f.header().masters) out.masters.push_back(m.name);
    return true;
}

std::vector<PluginFile> findPlugins(const std::string& folder, int below) {
    std::vector<PluginFile> out;
    std::function<void(const fs::path&, int)> look = [&](const fs::path& at, int deeper) {
        std::error_code ec;
        std::vector<fs::path> here, under;
        for (fs::directory_iterator it(at, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            if (it->is_directory(ec)) under.push_back(it->path());
            else if (isPlugin(it->path()) && !ours(text(it->path().filename().u8string()))) here.push_back(it->path());
        }
        std::sort(here.begin(), here.end());
        std::sort(under.begin(), under.end());
        for (const fs::path& p : here) {
            PluginFile f;
            readPluginHeader(narrow(p), f);
            f.folder = narrow(at);
            out.push_back(std::move(f));
        }
        if (here.empty() && deeper > 0)
            for (const fs::path& b : under) look(b, deeper - 1);
    };
    look(wide(folder), below);
    return out;
}

std::vector<PluginFile> findLooks(const std::string& folder, int below) {
    static const std::set<std::string> kinds{"meshes", "textures", "icons", "bookart", "sound", "music", "video"};
    std::vector<PluginFile> out;
    std::function<void(const fs::path&, const std::string&, int)> look = [&](const fs::path& at, const std::string& name, int deeper) {
        std::error_code ec;
        std::vector<fs::path> under;
        bool plugin = false, holds = false;
        for (fs::directory_iterator it(at, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            const bool dir = it->is_directory(ec);
            if (dir && kinds.count(toLowerAscii(text(it->path().filename().u8string())))) holds = true;
            else if (dir) under.push_back(it->path());
            else if (isPlugin(it->path())) plugin = true;
            else if (toLowerAscii(text(it->path().extension().u8string())) == ".bsa" || toLowerAscii(text(it->path().extension().u8string())) == ".omwscripts") holds = true;
        }
        if (!name.empty() && holds && !plugin) {
            PluginFile f;
            f.name = name;
            f.path = f.folder = narrow(at);
            f.isLook = true;
            out.push_back(std::move(f));
        }
        if (!name.empty() && (holds || plugin)) return;  // what lies beside a mod's files is its own affair
        std::sort(under.begin(), under.end());
        if (deeper > 0)
            for (const fs::path& b : under) look(b, (name.empty() ? "" : name + "/") + text(b.filename().u8string()), deeper - 1);
    };
    look(wide(folder), "", below);
    return out;
}

std::vector<PluginChoice> parseChoices(const std::string& text) {
    std::vector<PluginChoice> out;
    std::set<int> used;
    std::set<std::string> names;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        std::istringstream row(line);
        PluginChoice c;
        std::string on;
        if (!(row >> c.slot >> on) || (on != "on" && on != "off")) continue;
        std::getline(row >> std::ws, c.name);
        c.on = on == "on";
        if (c.name.empty() || c.slot < 0 || c.slot > 126 || (c.slot && !used.insert(c.slot).second) || !names.insert(toLowerAscii(c.name)).second) continue;
        out.push_back(std::move(c));
    }
    return out;
}

std::string writeChoices(const std::vector<PluginChoice>& choices) {
    std::string out;
    for (const PluginChoice& c : choices) out += std::to_string(c.slot) + (c.on ? " on " : " off ") + c.name + "\n";
    return out;
}

void addFound(std::vector<PluginChoice>& choices, const std::vector<PluginFile>& found) {
    std::set<int> used;
    std::set<std::string> names;
    for (const PluginChoice& c : choices) used.insert(c.slot), names.insert(toLowerAscii(c.name));
    for (const PluginFile& f : found) {
        if (!f.error.empty() || !names.insert(toLowerAscii(f.name)).second) continue;
        if (f.isLook) {
            choices.push_back({f.name, 0, false});
            continue;
        }
        int slot = 1;
        while (used.count(slot)) ++slot;
        if (slot > 126) {
            // None left: that of one that is off and no longer there, the longest known first. Saves made with that one say so and are not loaded.
            const auto gone = std::find_if(choices.begin(), choices.end(), [&](const PluginChoice& c) {
                return c.slot && !c.on && std::none_of(found.begin(), found.end(), [&](const PluginFile& p) { return toLowerAscii(p.name) == toLowerAscii(c.name); });
            });
            if (gone == choices.end()) continue;
            slot = gone->slot;
            choices.erase(gone);
        }
        used.insert(slot);
        choices.push_back({f.name, slot, false});
    }
}

PluginOrder orderPlugins(const std::vector<PluginChoice>& choices, const std::vector<PluginFile>& found, const std::vector<std::string>& ownMasters) {
    PluginOrder out;
    std::vector<size_t> wanted;
    const auto indexOf = [&](const std::string& name) {
        for (size_t i = 0; i < found.size(); ++i)
            if (toLowerAscii(found[i].name) == toLowerAscii(name)) return i;
        return found.size();
    };
    for (const bool first : {true, false})
        for (const PluginChoice& c : choices)
            if (const size_t i = indexOf(c.name); c.on && i < found.size() && found[i].isMaster == first) wanted.push_back(i);
    std::set<std::string> own;
    for (const std::string& m : ownMasters) own.insert(toLowerAscii(m));
    std::vector<char> state(found.size(), 0);  // 1 being looked at, 2 in, 3 left out
    std::function<bool(size_t)> put = [&](size_t i) -> bool {
        if (state[i]) return state[i] == 2;
        state[i] = 1;
        std::string why = found[i].error;
        for (const std::string& m : found[i].masters) {
            if (!why.empty()) break;
            if (own.count(toLowerAscii(m))) continue;
            const size_t n = indexOf(m);
            if (n == found.size()) why = "needs " + m + ", which is not there";
            else if (std::find(wanted.begin(), wanted.end(), n) == wanted.end()) why = "needs " + m + ", which is switched off";
            else if (!put(n)) why = "needs " + m + ", which cannot be loaded";
        }
        state[i] = why.empty() ? 2 : 3;
        if (why.empty()) out.load.push_back(i);
        else out.left.push_back({i, why});
        return why.empty();
    };
    for (const size_t i : wanted) put(i);
    return out;
}

}  // namespace ash::esm
