#include "ash/esm/EsmFile.h"

#include "ash/vfs/OpenFile.h"

#include <cstdio>
#include <mutex>
#include <unordered_set>

namespace ash::esm {

std::string fourccToString(FourCC tag) {
    std::string s(4, '?');
    for (int i = 0; i < 4; ++i) {
        char c = char((tag >> (8 * i)) & 0xff);
        s[i] = (c >= 32 && c < 127) ? c : '?';
    }
    return s;
}

std::string_view Subrecord::str() const {
    return gameText({reinterpret_cast<const char*>(data.data()), data.size()});
}

std::string_view gameText(std::string_view raw) {
    size_t n = 0;
    bool plain = true;
    for (; n < raw.size() && raw[n] != '\0'; ++n) plain = plain && uint8_t(raw[n]) < 0x80;
    raw = raw.substr(0, n);
    if (plain) return raw;
    static std::mutex lock;
    static std::unordered_set<std::string> kept;  // a string in it never moves
    const std::lock_guard<std::mutex> hold(lock);
    return *kept.insert(toUtf8(raw)).first;
}

namespace {
template <typename T>
T loadLE(const uint8_t* p) {
    T v;
    std::memcpy(&v, p, sizeof(T));
    return v;
}
}  // namespace

std::vector<Subrecord> Record::subrecords() const {
    std::vector<Subrecord> out;
    size_t q = 0;
    // Bounds were validated at load time.
    while (q + 8 <= data.size()) {
        Subrecord s;
        s.tag = loadLE<uint32_t>(data.data() + q);
        uint32_t size = loadLE<uint32_t>(data.data() + q + 4);
        s.data = data.subspan(q + 8, size);
        s.fileOffset = fileOffset + 16 + q;
        out.push_back(s);
        q += 8 + size_t(size);
    }
    return out;
}

std::optional<Subrecord> Record::find(FourCC want) const {
    size_t q = 0;
    while (q + 8 <= data.size()) {
        uint32_t subTag = loadLE<uint32_t>(data.data() + q);
        uint32_t size = loadLE<uint32_t>(data.data() + q + 4);
        if (subTag == want) {
            Subrecord s;
            s.tag = subTag;
            s.data = data.subspan(q + 8, size);
            s.fileOffset = fileOffset + 16 + q;
            return s;
        }
        q += 8 + size_t(size);
    }
    return std::nullopt;
}

std::string_view Record::id() const {
    auto n = find(fourcc("NAME"));
    return n ? n->str() : std::string_view{};
}

bool EsmFile::load(const std::string& path, EsmError& err) {
    std::FILE* f = vfs::openFile(path, "rb");
    if (!f) {
        err = {"cannot open " + path, 0};
        return false;
    }
    std::vector<uint8_t> bytes;
    std::fseek(f, 0, SEEK_END);
    long len = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (len < 0) {
        std::fclose(f);
        err = {"cannot size " + path, 0};
        return false;
    }
    bytes.resize(size_t(len));
    size_t got = len ? std::fread(bytes.data(), 1, bytes.size(), f) : 0;
    std::fclose(f);
    if (got != bytes.size()) {
        err = {"short read on " + path, got};
        return false;
    }
    return loadFromMemory(std::move(bytes), path, err);
}

bool EsmFile::loadFromMemory(std::vector<uint8_t> bytes, std::string name, EsmError& err) {
    path_ = std::move(name);
    bytes_ = std::move(bytes);
    records_.clear();
    header_ = {};
    return parse(err);
}

std::string EsmFile::fileName() const {
    size_t slash = path_.find_last_of("/\\");
    return slash == std::string::npos ? path_ : path_.substr(slash + 1);
}

bool EsmFile::parse(EsmError& err) {
    const size_t n = bytes_.size();
    size_t p = 0;
    std::span<const uint8_t> all(bytes_);
    while (p < n) {
        if (p + 16 > n) {
            err = {"truncated record header", p};
            return false;
        }
        Record r;
        r.tag = loadLE<uint32_t>(&bytes_[p]);
        uint32_t size = loadLE<uint32_t>(&bytes_[p + 4]);
        r.headerUnknown = loadLE<uint32_t>(&bytes_[p + 8]);
        r.flags = loadLE<uint32_t>(&bytes_[p + 12]);
        r.fileOffset = p;
        if (size_t(size) > n - p - 16) {
            err = {"record " + fourccToString(r.tag) + " overruns end of file", p};
            return false;
        }
        r.data = all.subspan(p + 16, size);
        // Validate subrecord framing: must end exactly at the record end (spec §1).
        size_t q = 0;
        while (q < size) {
            if (q + 8 > size) {
                err = {"truncated subrecord header in " + fourccToString(r.tag), p + 16 + q};
                return false;
            }
            uint32_t ss = loadLE<uint32_t>(r.data.data() + q + 4);
            if (size_t(ss) > size - q - 8) {
                err = {"subrecord overruns record " + fourccToString(r.tag), p + 16 + q};
                return false;
            }
            q += 8 + size_t(ss);
        }
        records_.push_back(r);
        p += 16 + size_t(size);
    }

    if (records_.empty() || records_[0].tag != fourcc("TES3")) {
        err = {"file does not start with a TES3 record", 0};
        return false;
    }
    // Header (spec §2).
    const Record& h = records_[0];
    MasterRef* lastMaster = nullptr;
    for (const Subrecord& s : h.subrecords()) {
        if (s.tag == fourcc("HEDR")) {
            if (s.data.size() < 300) {
                err = {"HEDR too small", s.fileOffset};
                return false;
            }
            s.read(header_.version, 0);
            s.read(header_.fileType, 4);
            Subrecord author = s;
            author.data = s.data.subspan(8, 32);
            header_.author = std::string(author.str());
            Subrecord desc = s;
            desc.data = s.data.subspan(40, 256);
            header_.description = std::string(desc.str());
            s.read(header_.recordCount, 296);
        } else if (s.tag == fourcc("MAST")) {
            header_.masters.push_back({std::string(s.str()), 0});
            lastMaster = &header_.masters.back();
        } else if (s.tag == fourcc("DATA") && lastMaster) {
            s.read(lastMaster->size);
            lastMaster = nullptr;
        }
    }
    return true;
}

std::string toLowerAscii(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return out;
}

std::string toUtf8(std::string_view in) {
    // Code points for 0x80-0x9F in Windows-1252; 0 marks undefined bytes (mapped to U+FFFD).
    static const uint16_t k80[32] = {0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
                                     0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0,      0x017D, 0,
                                     0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
                                     0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178};
    std::string out;
    out.reserve(in.size());
    for (unsigned char c : in) {
        uint32_t cp = c;
        if (c >= 0x80 && c < 0xA0) cp = k80[c - 0x80] ? k80[c - 0x80] : 0xFFFD;
        if (cp < 0x80) {
            out.push_back(char(cp));
        } else if (cp < 0x800) {
            out.push_back(char(0xC0 | (cp >> 6)));
            out.push_back(char(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(char(0xE0 | (cp >> 12)));
            out.push_back(char(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(char(0x80 | (cp & 0x3F)));
        }
    }
    return out;
}

}  // namespace ash::esm
