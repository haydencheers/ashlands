#include "ash/bsa/BsaArchive.h"

#include "ash/esm/EsmFile.h"
#include "ash/esm/EsmFile.h"
#include "ash/vfs/OpenFile.h"

#include <utility>
#include <cstring>

namespace ash::bsa {

namespace {
bool seekTo(std::FILE* f, uint64_t off) {
#if defined(_WIN32)
    return _fseeki64(f, int64_t(off), SEEK_SET) == 0;
#else
    return fseeko(f, off_t(off), SEEK_SET) == 0;
#endif
}
uint64_t fileSize(std::FILE* f) {
#if defined(_WIN32)
    _fseeki64(f, 0, SEEK_END);
    return uint64_t(_ftelli64(f));
#else
    fseeko(f, 0, SEEK_END);
    return uint64_t(ftello(f));
#endif
}
}  // namespace

BsaArchive::~BsaArchive() {
    if (file_) std::fclose(file_);
}

BsaArchive::BsaArchive(BsaArchive&& o) noexcept { *this = std::move(o); }

BsaArchive& BsaArchive::operator=(BsaArchive&& o) noexcept {
    if (this != &o) {
        if (file_) std::fclose(file_);
        path_ = std::move(o.path_);
        file_ = o.file_;
        o.file_ = nullptr;
        version_ = o.version_;
        entries_ = std::move(o.entries_);
        index_ = std::move(o.index_);
    }
    return *this;
}

std::string BsaArchive::normalize(std::string_view p) {
    std::string s(p);
    for (char& c : s) {
        if (c == '/') c = '\\';
        else if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    }
    return s;
}

bool BsaArchive::open(const std::string& path, std::string& err) {
    path_ = path;
    file_ = vfs::openFile(path, "rb");
    if (!file_) {
        err = "cannot open " + path;
        return false;
    }
    const uint64_t total = fileSize(file_);
    seekTo(file_, 0);
    uint32_t hdr[3];
    if (std::fread(hdr, 4, 3, file_) != 3) {
        err = path + ": truncated header";
        return false;
    }
    version_ = hdr[0];
    const uint32_t hashOffset = hdr[1], count = hdr[2];
    if (version_ != 0x100) {
        err = path + ": unsupported BSA version";
        return false;
    }
    const uint64_t dirEnd = 12ull + hashOffset;
    if (uint64_t(count) * 12 > hashOffset || dirEnd + uint64_t(count) * 8 > total) {
        err = path + ": directory does not fit";
        return false;
    }
    std::vector<uint8_t> dir(hashOffset);
    if (hashOffset && std::fread(dir.data(), 1, dir.size(), file_) != dir.size()) {
        err = path + ": truncated directory";
        return false;
    }
    const uint64_t dataStart = dirEnd + uint64_t(count) * 8;
    const size_t namesStart = size_t(count) * 12;
    entries_.resize(count);
    index_.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t size, off, nameOff;
        std::memcpy(&size, &dir[size_t(i) * 8], 4);
        std::memcpy(&off, &dir[size_t(i) * 8 + 4], 4);
        std::memcpy(&nameOff, &dir[size_t(count) * 8 + size_t(i) * 4], 4);
        size_t p = namesStart + nameOff;
        if (p >= dir.size()) {
            err = path + ": name offset out of range";
            return false;
        }
        size_t e = p;
        while (e < dir.size() && dir[e] != 0) ++e;
        BsaEntry& entry = entries_[i];
        entry.path = esm::gameText({reinterpret_cast<const char*>(&dir[p]), e - p});
        entry.size = size;
        entry.offset = dataStart + off;
        if (entry.offset + size > total) {
            err = path + ": file '" + entry.path + "' lies outside the archive";
            return false;
        }
        index_[normalize(entry.path)] = i;
    }
    return true;
}

const BsaEntry* BsaArchive::find(std::string_view p) const {
    auto it = index_.find(normalize(p));
    return it == index_.end() ? nullptr : &entries_[it->second];
}

bool BsaArchive::read(const BsaEntry& e, std::vector<uint8_t>& out, std::string& err) const {
    const std::lock_guard<std::mutex> lock(*turn_);
    out.resize(e.size);
    if (!seekTo(file_, e.offset) || (e.size && std::fread(out.data(), 1, e.size, file_) != e.size)) {
        err = path_ + ": failed reading '" + e.path + "'";
        return false;
    }
    return true;
}

bool ArchiveSet::add(const std::string& path, std::string& err) {
    auto a = std::make_unique<BsaArchive>();
    if (!a->open(path, err)) return false;
    archives_.push_back(std::move(a));
    return true;
}

bool ArchiveSet::read(std::string_view path, std::vector<uint8_t>& out, std::string& err) const {
    for (auto it = archives_.rbegin(); it != archives_.rend(); ++it)
        if (const BsaEntry* e = (*it)->find(path)) return (*it)->read(*e, out, err);
    err = "not found in archives: " + std::string(path);
    return false;
}

bool ArchiveSet::contains(std::string_view path) const {
    for (auto& a : archives_)
        if (a->find(path)) return true;
    return false;
}

}  // namespace ash::bsa

namespace ash::bsa {

std::string ArchiveSet::resolveTexture(std::string_view name) const {
    std::string n = BsaArchive::normalize(name);
    if (n.rfind("textures\\", 0) == 0) n = n.substr(9);
    size_t dot = n.find_last_of('.');
    if (dot != std::string::npos && n.find('\\', dot) == std::string::npos) n = n.substr(0, dot);
    // First the path as given (sub-folders such as water\\ kept), then the bare file name.
    std::string stem = n;
    if (size_t slash = stem.find_last_of('\\'); slash != std::string::npos) stem = stem.substr(slash + 1);
    for (const std::string& base : {n, stem})
        for (const char* ext : {".dds", ".tga", ".bmp"}) {
            std::string candidate = "textures\\" + base + ext;
            if (contains(candidate)) return candidate;
        }
    return {};
}

}  // namespace ash::bsa
