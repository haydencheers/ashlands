#include "ash/vfs/Install.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace ash::vfs {
namespace {
namespace fs = std::filesystem;
fs::path fromUtf8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string toUtf8(const fs::path& p) { const auto u = p.generic_u8string(); return std::string(u.begin(), u.end()); }
}  // namespace

std::vector<std::string> steamLibraries(const std::string& text) {
    // "key" "value" pairs and braces. Only the values of "path" matter.
    std::vector<std::string> out;
    std::string before;
    bool key = true;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '{' || text[i] == '}') key = true;
        if (text[i] != '"') continue;
        std::string word;
        for (++i; i < text.size() && text[i] != '"'; ++i) {
            if (text[i] == '\\' && i + 1 < text.size()) ++i;
            word += text[i];
        }
        if (key) before = word;
        else if (before == "path" && !word.empty()) out.push_back(word);
        // A name before a brace is a key without a value.
        const size_t next = text.find_first_not_of(" \t\r\n", i + 1);
        key = key ? next != std::string::npos && text[next] == '{' : true;
    }
    return out;
}

std::string dataFilesOf(const std::string& folder) {
    if (folder.empty()) return {};
    std::error_code ec;
    for (const fs::path& p : {fromUtf8(folder), fromUtf8(folder) / "Data Files"})
        if (fs::is_regular_file(p / "Morrowind.esm", ec)) return toUtf8(p);
    return {};
}

std::vector<std::string> findInSteam(const std::string& steamRoot) {
    std::vector<std::string> out;
    if (steamRoot.empty()) return out;
    std::ifstream f(fromUtf8(steamRoot) / "steamapps" / "libraryfolders.vdf", std::ios::binary);
    std::vector<std::string> libraries = steamLibraries(std::string(std::istreambuf_iterator<char>(f), {}));
    libraries.insert(libraries.begin(), steamRoot);
    for (const std::string& l : libraries)
        if (const std::string d = dataFilesOf(l + "/steamapps/common/Morrowind"); !d.empty() && std::find(out.begin(), out.end(), d) == out.end()) out.push_back(d);
    return out;
}

std::vector<std::string> findInUsualPlaces() {
    const auto env = [](const char* n) { const char* v = std::getenv(n); return std::string(v ? v : ""); };
    std::vector<std::string> out;
    std::vector<std::string> roots;
    if (const std::string p = env("ProgramFiles(x86)"); !p.empty()) roots.push_back(p + "/Steam");
    if (const std::string h = env("HOME"); !h.empty())
        for (const char* r : {"/Library/Application Support/Steam", "/.local/share/Steam", "/.steam/steam",
                              "/snap/steam/common/.local/share/Steam", "/.var/app/com.valvesoftware.Steam/.local/share/Steam"}) roots.push_back(h + r);
    for (const std::string& r : roots)
        for (std::string& d : findInSteam(r))
            if (std::find(out.begin(), out.end(), d) == out.end()) out.push_back(std::move(d));
    return out;
}
}  // namespace ash::vfs
