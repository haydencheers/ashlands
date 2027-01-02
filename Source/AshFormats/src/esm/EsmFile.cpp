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
    return gameText({reinterpret_cast<const char*>(data.data()), data.size()}, page);
}

std::string_view gameText(std::string_view raw, int page) {
    size_t n = 0;
    bool plain = true;
    for (; n < raw.size() && raw[n] != '\0'; ++n) plain = plain && uint8_t(raw[n]) < 0x80;
    raw = raw.substr(0, n);
    if (plain) return raw;
    static std::mutex lock;
    static std::unordered_set<std::string> kept;  // a string in it never moves
    const std::lock_guard<std::mutex> hold(lock);
    return *kept.insert(toUtf8(raw, page)).first;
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
        s.page = page;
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
            s.page = page;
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

namespace {
// 0x80 on; 0: no letter there.
const uint16_t kEast[128] = {  // Windows-1250
    0x20AC, 0, 0x201A, 0, 0x201E, 0x2026, 0x2020, 0x2021, 0, 0x2030, 0x0160, 0x2039, 0x015A, 0x0164, 0x017D, 0x0179,
    0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0, 0x2122, 0x0161, 0x203A, 0x015B, 0x0165, 0x017E, 0x017A,
    0x00A0, 0x02C7, 0x02D8, 0x0141, 0x00A4, 0x0104, 0x00A6, 0x00A7, 0x00A8, 0x00A9, 0x015E, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x017B,
    0x00B0, 0x00B1, 0x02DB, 0x0142, 0x00B4, 0x00B5, 0x00B6, 0x00B7, 0x00B8, 0x0105, 0x015F, 0x00BB, 0x013D, 0x02DD, 0x013E, 0x017C,
    0x0154, 0x00C1, 0x00C2, 0x0102, 0x00C4, 0x0139, 0x0106, 0x00C7, 0x010C, 0x00C9, 0x0118, 0x00CB, 0x011A, 0x00CD, 0x00CE, 0x010E,
    0x0110, 0x0143, 0x0147, 0x00D3, 0x00D4, 0x0150, 0x00D6, 0x00D7, 0x0158, 0x016E, 0x00DA, 0x0170, 0x00DC, 0x00DD, 0x0162, 0x00DF,
    0x0155, 0x00E1, 0x00E2, 0x0103, 0x00E4, 0x013A, 0x0107, 0x00E7, 0x010D, 0x00E9, 0x0119, 0x00EB, 0x011B, 0x00ED, 0x00EE, 0x010F,
    0x0111, 0x0144, 0x0148, 0x00F3, 0x00F4, 0x0151, 0x00F6, 0x00F7, 0x0159, 0x016F, 0x00FA, 0x0171, 0x00FC, 0x00FD, 0x0163, 0x02D9};
const uint16_t kCyrillic[64] = {  // Windows-1251, up to 0xBF; the alphabet follows in order
    0x0402, 0x0403, 0x201A, 0x0453, 0x201E, 0x2026, 0x2020, 0x2021, 0x20AC, 0x2030, 0x0409, 0x2039, 0x040A, 0x040C, 0x040B, 0x040F,
    0x0452, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0, 0x2122, 0x0459, 0x203A, 0x045A, 0x045C, 0x045B, 0x045F,
    0x00A0, 0x040E, 0x045E, 0x0408, 0x00A4, 0x0490, 0x00A6, 0x00A7, 0x0401, 0x00A9, 0x0404, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x0407,
    0x00B0, 0x00B1, 0x0406, 0x0456, 0x0491, 0x00B5, 0x00B6, 0x00B7, 0x0451, 0x2116, 0x0454, 0x00BB, 0x0458, 0x0405, 0x0455, 0x0457};

// What the files do not say of themselves. Russian words are of such letters throughout; Polish and Czech have some within words that in the
// Western table are signs, which do not stand there.
struct Letters {
    size_t high = 0, together = 0, eastern = 0;
    void read(std::span<const uint8_t> text) {
        uint8_t last = 0;
        for (const uint8_t c : text) {
            if (!c) break;
            if (c >= 0x80) {
                ++high;
                together += c >= 0xC0 && last >= 0xC0;
                const uint8_t low = uint8_t(last | 0x20);
                const bool within = (low >= 'a' && low <= 'z') || last >= 0xC0;
                eastern += within && (c == 0xB3 || c == 0xB9 || c == 0xBF || c == 0x9F || c == 0x9A || c == 0x9E || c == 0x9D);
            }
            last = c;
        }
    }
    int page() const {
        if (high < 6) return 0;
        if (together * 2 > high) return 1251;
        return eastern >= 3 && eastern * 8 > high ? 1250 : 1252;
    }
};
}  // namespace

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
    // What people read: lines of talk, books, names.
    Letters seen;
    for (const Record& r : records_) {
        const bool talk = r.tag == fourcc("INFO"), book = r.tag == fourcc("BOOK");
        for (size_t q = 0; q + 8 <= r.data.size();) {
            const uint32_t tag = loadLE<uint32_t>(r.data.data() + q), size = loadLE<uint32_t>(r.data.data() + q + 4);
            if (tag == fourcc("FNAM") || (talk && tag == fourcc("NAME")) || (book && tag == fourcc("TEXT"))) seen.read(r.data.subspan(q + 8, size));
            q += 8 + size_t(size);
            if (r.tag == fourcc("CELL") || r.tag == fourcc("LAND")) break;  // long, and nothing there
        }
    }
    setPage(seen.page());
    return true;
}

std::string toLowerAscii(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return out;
}

void EsmFile::setPage(int page) {
    page_ = page;
    for (Record& r : records_) r.page = page;
}

std::string toUtf8(std::string_view in, int page) {
    // Code points for 0x80-0x9F in Windows-1252; 0 marks undefined bytes (mapped to U+FFFD).
    static const uint16_t k80[32] = {0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
                                     0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0,      0x017D, 0,
                                     0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
                                     0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178};
    std::string out;
    out.reserve(in.size());
    for (unsigned char c : in) {
        uint32_t cp = c;
        if (c >= 0x80 && page == 1250) cp = kEast[c - 0x80] ? kEast[c - 0x80] : 0xFFFD;
        else if (c >= 0xC0 && page == 1251) cp = 0x410u + (c - 0xC0u);
        else if (c >= 0x80 && page == 1251) cp = kCyrillic[c - 0x80] ? kCyrillic[c - 0x80] : 0xFFFD;
        else if (c >= 0x80 && c < 0xA0) cp = k80[c - 0x80] ? k80[c - 0x80] : 0xFFFD;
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
