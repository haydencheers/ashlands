// BSA archive reader. Spec: spec/bsa.md.
#pragma once

#include "ash/Export.h"

#include <cstdint>
#include <cstdio>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ash::bsa {

struct BsaEntry {
    std::string path;     // as stored, e.g. "meshes\\x\\ex_common_house_01.nif"
    uint32_t size = 0;
    uint64_t offset = 0;  // absolute offset in the archive
};

class ASH_API BsaArchive {
public:
    BsaArchive() = default;
    ~BsaArchive();
    // Owns an open file handle: movable, not copyable.
    BsaArchive(BsaArchive&& o) noexcept;
    BsaArchive& operator=(BsaArchive&& o) noexcept;
    BsaArchive(const BsaArchive&) = delete;
    BsaArchive& operator=(const BsaArchive&) = delete;
    // Reads the directory only; file data is read on demand.
    bool open(const std::string& path, std::string& err);

    const std::string& path() const { return path_; }
    const std::vector<BsaEntry>& entries() const { return entries_; }
    uint32_t version() const { return version_; }

    // Case-insensitive lookup, '/' and '\\' equivalent. Returns null if absent.
    const BsaEntry* find(std::string_view path) const;
    // Several threads may read at once.
    bool read(const BsaEntry& e, std::vector<uint8_t>& out, std::string& err) const;

    // Normalises a path for lookup: lower-case ASCII, '/' → '\\'.
    static std::string normalize(std::string_view path);

private:
    std::string path_;
    std::FILE* file_ = nullptr;
    std::unique_ptr<std::mutex> turn_ = std::make_unique<std::mutex>();  // the handle has one place in the file
    uint32_t version_ = 0;
    std::vector<BsaEntry> entries_;
    std::unordered_map<std::string, size_t> index_;
};

// Ordered set of archives: later archives override earlier ones (spec/bsa.md, I).
class ASH_API ArchiveSet {
public:
    // Move-only (owns unique_ptrs); explicit so exported (dllexport) classes compile.
    ArchiveSet() = default;
    ArchiveSet(const ArchiveSet&) = delete;
    ArchiveSet& operator=(const ArchiveSet&) = delete;
    ArchiveSet(ArchiveSet&&) = default;
    ArchiveSet& operator=(ArchiveSet&&) = default;

    bool add(const std::string& path, std::string& err);
    // Reads the newest entry for a path (searching from the last-added archive).
    bool read(std::string_view path, std::vector<uint8_t>& out, std::string& err) const;
    bool contains(std::string_view path) const;
    // Maps a texture name as referenced by NIF/ESM data to an archived path: strips any directory
    // the extension, tries textures\\<path> then textures\\<file name>, each as .dds/.tga/.bmp
    // (spec/nif.md §9). "" if none.
    std::string resolveTexture(std::string_view name) const;
    const std::vector<std::unique_ptr<BsaArchive>>& archives() const { return archives_; }

private:
    std::vector<std::unique_ptr<BsaArchive>> archives_;
};

}  // namespace ash::bsa
