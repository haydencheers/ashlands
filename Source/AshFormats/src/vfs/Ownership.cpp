// Ownership check. Spec: spec/vfs.md §5–§6.
#include "ash/vfs/Ownership.h"

#include "ash/vfs/OpenFile.h"

#include "ash/bsa/BsaArchive.h"
#include "ash/esm/EsmFile.h"
#include "ash/vfs/Sha256.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <system_error>

namespace ash::vfs {

namespace fs = std::filesystem;

namespace {

// spec/vfs.md §5, "Known releases". Each release lists all six files.
constexpr KnownFile kKnown[] = {
    {"Steam GOTY", "Morrowind.esm", 79837557, "5c3c8c2cbd20e25901b59b3ece33d36b7ef0e3d60ad8d11828bcc61a5ead1647"},
    {"Steam GOTY", "Tribunal.esm", 4565686, "2ace511f23cc2a9ddd5f3aa59c7919789b9378cf4b17c8ae3375dd6b782f3f2b"},
    {"Steam GOTY", "Bloodmoon.esm", 9631798, "bd27090d0e6ad4c1bf1abc83f1a2dac56fcc82cae7bfe8263c413fb301801357"},
    {"Steam GOTY", "Morrowind.bsa", 310459500, "3dcd5e6bfa08245521a53374bf733ee5c920df49103898a15aa31144ad64cf48"},
    {"Steam GOTY", "Tribunal.bsa", 64986032, "3901e7a146f7a64a4ae9534c80d5974f7ab15adf5c48c4561d9313c0f7831d69"},
    {"Steam GOTY", "Bloodmoon.bsa", 118425318, "7c20956791400d958cb407f0b7c1c19ceaf46719df7eb724d0b450299360bd7c"},
};

fs::path pathFromUtf8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

bool sameName(const std::string& a, const char* b) {
    size_t i = 0;
    for (; i < a.size() && b[i]; ++i) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = char(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = char(y - 'A' + 'a');
        if (x != y) return false;
    }
    return i == a.size() && !b[i];
}

const char* statusText(FileStatus s) {
    switch (s) {
        case FileStatus::Ok: return "ok";
        case FileStatus::Unlisted: return "ok, of an edition we do not know";
        case FileStatus::Missing: return "missing";
        case FileStatus::Unreadable: return "cannot be read";
        case FileStatus::Unknown: return "is damaged, or not what its name says";
    }
    return "?";
}

}  // namespace

std::span<const KnownFile> knownFiles() { return kKnown; }

const std::vector<std::string>& requiredMasters() {
    static const std::vector<std::string> v = {"Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"};
    return v;
}

const std::vector<std::string>& requiredArchives() {
    static const std::vector<std::string> v = {"Morrowind.bsa", "Tribunal.bsa", "Bloodmoon.bsa"};
    return v;
}

bool isWhole(const std::string& path, const std::string& name) {
    std::string err;
    const bool archive = name.size() > 4 && sameName(name.substr(name.size() - 4), ".bsa");
    std::error_code ec;
    const uint64_t size = uint64_t(fs::file_size(pathFromUtf8(path), ec));
    if (archive) {
        bsa::BsaArchive a;
        if (ec || !a.open(path, err) || a.entries().size() < 100) return false;
        for (const auto& e : a.entries())
            if (uint64_t(e.offset) + e.size > size) return false;  // cut short
        return true;
    }
    esm::EsmFile f;
    esm::EsmError bad;
    if (ec || !f.load(path, bad)) return false;
    // Morrowind.esm has 48,000 records, the smallest expansion 7,000: this is only to tell a game file from an empty one.
    return f.records().size() > (sameName(name, "Morrowind.esm") ? 20000u : 2000u);
}

namespace {
std::vector<std::string> present(const std::string& dataDir, const std::vector<std::string>& of) {
    const auto there = [&](const std::string& n) { std::error_code ec; return fs::is_regular_file(pathFromUtf8(dataDir) / pathFromUtf8(n), ec); };
    std::vector<std::string> out;
    for (size_t i = 0; i < of.size(); ++i)
        if (i == 0 || (there(requiredMasters()[i]) && there(requiredArchives()[i]))) out.push_back(of[i]);
    return out;
}
}  // namespace
std::vector<std::string> presentMasters(const std::string& dataDir) { return present(dataDir, requiredMasters()); }
std::vector<std::string> presentArchives(const std::string& dataDir) { return present(dataDir, requiredArchives()); }

// ---------------------------------------------------------------------------------------------
// Memo:
// ---------------------------------------------------------------------------------------------
// Memo: one line per file, "name<TAB>size<TAB>mtime<TAB>sha256".

bool HashMemo::load(const std::string& path) {
    entries_.clear();
    std::FILE* f = vfs::openFile(path, "rb");
    if (!f) return false;
    char line[512];
    while (std::fgets(line, sizeof(line), f)) {
        char name[256], sha[80];
        unsigned long long size = 0;
        long long mtime = 0;
        if (std::sscanf(line, "%255[^\t]\t%llu\t%lld\t%79s", name, &size, &mtime, sha) == 4)
            entries_[name] = Entry{uint64_t(size), int64_t(mtime), sha};
    }
    std::fclose(f);
    return true;
}

bool HashMemo::save(const std::string& path) const {
    std::error_code ec;
    fs::create_directories(pathFromUtf8(path).parent_path(), ec);
    std::FILE* f = vfs::openFile(path, "wb");
    if (!f) return false;
    for (const auto& [name, e] : entries_)
        std::fprintf(f, "%s\t%llu\t%lld\t%s\n", name.c_str(), (unsigned long long)e.size, (long long)e.mtime, e.sha256.c_str());
    std::fclose(f);
    return true;
}

std::string HashMemo::lookup(const std::string& name, uint64_t size, int64_t mtime) const {
    auto it = entries_.find(name);
    return it != entries_.end() && it->second.size == size && it->second.mtime == mtime ? it->second.sha256 : std::string();
}

void HashMemo::store(const std::string& name, uint64_t size, int64_t mtime, const std::string& sha256) {
    entries_[name] = Entry{size, mtime, sha256};
}

// ---------------------------------------------------------------------------------------------

OwnershipResult checkOwnership(const std::string& dataDir, const std::vector<std::string>& files, HashMemo* memo) {
    OwnershipResult r;
    r.ok = true;
    for (const std::string& name : files) {
        FileCheck c;
        c.name = name;
        const fs::path p = pathFromUtf8(dataDir) / pathFromUtf8(name);
        std::error_code ec;
        if (!fs::is_regular_file(p, ec)) {
            c.status = FileStatus::Missing;
        } else {
            c.size = uint64_t(fs::file_size(p, ec));
            const int64_t mtime = int64_t(fs::last_write_time(p, ec).time_since_epoch().count());
            if (memo) c.sha256 = memo->lookup(name, c.size, mtime);
            c.fromMemo = !c.sha256.empty();
            std::string err;
            const auto u8 = p.u8string();
            if (c.sha256.empty() && !Sha256::ofFile(std::string(u8.begin(), u8.end()), c.sha256, err)) {
                c.status = FileStatus::Unreadable;
            } else {
                c.status = FileStatus::Unknown;
                for (const KnownFile& k : kKnown)
                    if (sameName(name, k.name) && k.size == c.size && c.sha256 == k.sha256) {
                        c.status = FileStatus::Ok;
                        c.release = k.release;
                        break;
                    }
                if (c.status == FileStatus::Unknown && isWhole(std::string(u8.begin(), u8.end()), name)) {
                    c.status = FileStatus::Unlisted;
                    c.release = "an edition of its own";
                }
                // Only a file that was taken is remembered, so a rejected file is hashed again next time.
                if (memo && c.status != FileStatus::Unknown && !c.fromMemo) memo->store(name, c.size, mtime, c.sha256);
            }
        }
        const bool main = sameName(name, "Morrowind.esm") || sameName(name, "Morrowind.bsa");
        if (c.status != FileStatus::Ok && c.status != FileStatus::Unlisted) {
            if (main || c.status != FileStatus::Missing) r.ok = false;
            r.message += name + ": " + statusText(c.status) + "\n";
        }
        r.files.push_back(std::move(c));
    }
    if (!r.ok)
        r.message = "Ashlands needs your own copy of The Elder Scrolls III: Morrowind.\n"
                    "Checked folder: " + dataDir + "\n" + r.message;
    return r;
}

std::string userCacheDir() {
    auto env = [](const char* n) -> std::string {
        const char* v = std::getenv(n);
        return v && *v ? std::string(v) : std::string();
    };
#if defined(_WIN32)
    const std::string base = env("LOCALAPPDATA");
    // A sub-folder: packaged Unreal games keep saves and settings in %LOCALAPPDATA%\Ashlands\Saved.
    return base.empty() ? std::string() : base + "\\Ashlands\\Cache";
#elif defined(__APPLE__)
    const std::string home = env("HOME");
    return home.empty() ? std::string() : home + "/Library/Caches/Ashlands";
#else
    if (std::string xdg = env("XDG_CACHE_HOME"); !xdg.empty()) return xdg + "/ashlands";
    const std::string home = env("HOME");
    return home.empty() ? std::string() : home + "/.cache/ashlands";
#endif
}

}  // namespace ash::vfs
