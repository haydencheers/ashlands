// Container-level reader for ESM/ESP data files. Spec: spec/esm.md §1-2.
// No exceptions, no UE dependency: errors are reported through EsmError.
#pragma once

#include "ash/Export.h"

#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ash::esm {

// Four-character tag packed little-endian, so it compares equal to the raw u32 read from the file.
using FourCC = uint32_t;
constexpr FourCC fourcc(const char (&s)[5]) {
    return uint32_t(uint8_t(s[0])) | (uint32_t(uint8_t(s[1])) << 8) | (uint32_t(uint8_t(s[2])) << 16) |
           (uint32_t(uint8_t(s[3])) << 24);
}
ASH_API std::string fourccToString(FourCC tag);

struct EsmError {
    std::string message;
    uint64_t offset = 0;
};

// A subrecord payload. Views point into the owning EsmFile's buffer.
struct ASH_API Subrecord {
    FourCC tag = 0;
    std::span<const uint8_t> data;
    uint64_t fileOffset = 0;  // offset of the subrecord header
    int page = 0;             // which letters its file has (EsmFile::page)

    // String payload trimmed at the first NUL, in UTF-8 (the files have Windows-1252, 1250 or 1251). It stays as long as the program runs, or the file's buffer.
    std::string_view str() const;

    template <typename T>
    bool read(T& out, size_t offset = 0) const {
        if (offset + sizeof(T) > data.size()) return false;
        std::memcpy(&out, data.data() + offset, sizeof(T));
        return true;
    }
    template <typename T>
    T get(size_t offset = 0, T fallback = T{}) const {
        T v = fallback;
        read(v, offset);
        return v;
    }
};

struct ASH_API Record {
    FourCC tag = 0;
    uint32_t headerUnknown = 0;  // u32 at header +8, always 0 in the masters
    uint32_t flags = 0;
    std::span<const uint8_t> data;
    uint64_t fileOffset = 0;  // offset of the record header
    int page = 0;

    // Subrecords, parsed lazily into a small vector (records are small; cells have many).
    std::vector<Subrecord> subrecords() const;
    // First subrecord with this tag, if any.
    std::optional<Subrecord> find(FourCC tag) const;
    // The NAME subrecord string ("" if absent).
    std::string_view id() const;
};

struct MasterRef {
    std::string name;
    uint64_t size = 0;
};

struct FileHeader {
    float version = 0.0f;
    uint32_t fileType = 0;
    std::string author;
    std::string description;
    uint32_t recordCount = 0;
    std::vector<MasterRef> masters;
};

class ASH_API EsmFile {
public:
    // Loads the whole file into memory and validates the container structure: every record and
    // subrecord must lie within bounds and the record sequence must end exactly at EOF.
    bool load(const std::string& path, EsmError& err);
    // Same, from a caller-provided buffer (used by tests). The buffer is moved in.
    bool loadFromMemory(std::vector<uint8_t> bytes, std::string name, EsmError& err);

    const std::string& path() const { return path_; }
    // File name without directories, e.g. "Morrowind.esm".
    std::string fileName() const;
    const FileHeader& header() const { return header_; }
    // All records including the leading TES3 record.
    const std::vector<Record>& records() const { return records_; }
    // The table its letters are from, as its text shows: 1250 (Polish, Czech), 1251 (Russian), 1252 (Western). 0: too little to tell.
    int page() const { return page_; }
    void setPage(int page);

private:
    bool parse(EsmError& err);

    std::string path_;
    std::vector<uint8_t> bytes_;
    std::vector<Record> records_;
    FileHeader header_;
    int page_ = 0;
};

// Text of the game's files as it is kept everywhere after: UTF-8, up to the first NUL. Plain English is handed on as it lies there; anything else is
// turned once and kept for good.
ASH_API std::string_view gameText(std::string_view raw, int page = 0);
// Windows-1252 (or 1250, 1251) → UTF-8. What comes from a record has been through this already.
ASH_API std::string toUtf8(std::string_view in, int page = 0);
// ASCII lower-casing used for case-insensitive IDs.
ASH_API std::string toLowerAscii(std::string_view s);

}  // namespace ash::esm
