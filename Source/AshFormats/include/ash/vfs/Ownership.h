// Ownership check: the player's original files must match a known release. Spec: spec/vfs.md §5–§6.
#pragma once

#include "ash/Export.h"

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace ash::vfs {

struct KnownFile {
    const char* release;  // e.g. "Steam GOTY"
    const char* name;     // file name in Data Files
    uint64_t size;
    const char* sha256;   // lower-case hex
};

// The releases we accept (spec/vfs.md §5). Only these hashes and sizes ship; never any original data.
ASH_API std::span<const KnownFile> knownFiles();

// The files the game needs, in load order.
ASH_API const std::vector<std::string>& requiredMasters();   // Morrowind.esm, Tribunal.esm, Bloodmoon.esm
ASH_API const std::vector<std::string>& requiredArchives();  // the matching .bsa files

// Unlisted: of no release we know by its hash, but whole: a copy from CD or GOG, or one with a patch. It is played (the owner, 31 December 2026).
enum class FileStatus { Ok, Unlisted, Missing, Unreadable, Unknown };

struct FileCheck {
    std::string name;
    FileStatus status = FileStatus::Missing;
    uint64_t size = 0;
    std::string sha256;
    std::string release;  // the release it matched, if Ok
    bool fromMemo = false;
};

struct OwnershipResult {
    bool ok = false;
    std::vector<FileCheck> files;
    // A readable, multi-line explanation when !ok: which files and what is wrong.
    std::string message;
};

// Remembers each file's hash against its size and modification time, so later starts skip hashing.
class ASH_API HashMemo {
public:
    bool load(const std::string& path);
    bool save(const std::string& path) const;
    // "" if the file changed since it was hashed.
    std::string lookup(const std::string& name, uint64_t size, int64_t mtime) const;
    void store(const std::string& name, uint64_t size, int64_t mtime, const std::string& sha256);

private:
    struct Entry { uint64_t size = 0; int64_t mtime = 0; std::string sha256; };
    std::map<std::string, Entry> entries_;
};

// Whether a file is what its name says, by what is in it: a game file or an archive that can be read from end to end.
ASH_API bool isWhole(const std::string& path, const std::string& name);

// Those of requiredMasters() and requiredArchives() that a folder has: Morrowind itself, and each expansion that is there with both its files.
ASH_API std::vector<std::string> presentMasters(const std::string& dataDir);
ASH_API std::vector<std::string> presentArchives(const std::string& dataDir);

// Checks every name in `files` (in dataDir) against knownFiles(); one that is not listed must be whole. An expansion may be missing, Morrowind not.
// Asked at every start: nothing made from the originals is ever used without them. memo may be null.
ASH_API OwnershipResult checkOwnership(const std::string& dataDir, const std::vector<std::string>& files, HashMemo* memo);

// The per-user cache folder (spec/vfs.md §6), without a trailing slash; "" if the platform gives none.
ASH_API std::string userCacheDir();

}  // namespace ash::vfs
