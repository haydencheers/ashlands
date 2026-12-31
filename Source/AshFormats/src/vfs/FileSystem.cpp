// Layered virtual file system. Spec: spec/vfs.md.
#include "ash/vfs/FileSystem.h"

#include "ash/bsa/BsaArchive.h"
#include "ash/vfs/Ownership.h"

#include <cstdio>
#include <filesystem>
#include <system_error>

namespace ash::vfs {

namespace fs = std::filesystem;

namespace {
// UTF-8 strings to and from paths (std::filesystem::u8path is deprecated in C++20).
fs::path pathFromUtf8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
}  // namespace

std::string FileSystem::normalize(std::string_view path) {
    std::string out;
    out.reserve(path.size());
    for (char c : path) {
        if (c == '\\') c = '/';
        else if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
        if (c == '/' && (out.empty() || out.back() == '/')) continue;  // leading and repeated slashes
        out += c;
    }
    while (out.rfind("./", 0) == 0) out.erase(0, 2);
    return out;
}

// ---------------------------------------------------------------------------------------------
// Archives

ArchiveLayer::ArchiveLayer() : archive_(std::make_unique<ash::bsa::BsaArchive>()) {}
ArchiveLayer::~ArchiveLayer() = default;

bool ArchiveLayer::open(const std::string& path, std::string& err) { return archive_->open(path, err); }
const std::string& ArchiveLayer::name() const { return archive_->path(); }

bool ArchiveLayer::find(std::string_view virtualPath, FileRef& out) const {
    const ash::bsa::BsaEntry* e = archive_->find(virtualPath);  // BSA lookup treats '/' and '\\' alike
    if (!e) return false;
    out.offset = e->offset;
    out.size = e->size;
    out.index = size_t(e - archive_->entries().data());
    return true;
}

bool ArchiveLayer::read(const FileRef& ref, std::vector<uint8_t>& out, std::string& err) const {
    if (ref.index >= archive_->entries().size()) { err = "bad archive entry"; return false; }
    return archive_->read(archive_->entries()[ref.index], out, err);
}

void ArchiveLayer::forEach(const std::function<void(const std::string&, uint64_t)>& fn) const {
    for (const ash::bsa::BsaEntry& e : archive_->entries()) fn(FileSystem::normalize(e.path), e.size);
}

// ---------------------------------------------------------------------------------------------
// Loose files

bool DirectoryLayer::open(const std::string& root, std::string& err, LayerKind kind) {
    root_ = root;
    kind_ = kind;
    entries_.clear();
    index_.clear();
    std::error_code ec;
    const fs::path base = pathFromUtf8(root);
    const size_t inside = base.generic_u8string().size();
    if (!fs::is_directory(base, ec)) { err = "not a folder: " + root; return false; }
    // Only sub-folders: the top level holds the masters and archives, which are not assets (spec/vfs.md §3).
    for (fs::directory_iterator top(base, ec), end; !ec && top != end; top.increment(ec)) {
        if (!top->is_directory(ec)) continue;
        for (fs::recursive_directory_iterator it(top->path(), ec), rend; !ec && it != rend; it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            // (fs::relative asks the disk about every part of both paths: ten seconds for a mod of 54,000 files)
            const auto relU8 = it->path().generic_u8string().substr(inside);
            const auto diskU8 = it->path().u8string();
            Entry e;
            e.virtualPath = FileSystem::normalize(std::string(relU8.begin(), relU8.end()));
            e.diskPath.assign(diskU8.begin(), diskU8.end());
            e.size = uint64_t(it->file_size(ec));
            // Two files that differ only in case (possible on case-sensitive systems): the first one found wins.
            if (index_.emplace(e.virtualPath, entries_.size()).second) entries_.push_back(std::move(e));
        }
    }
    if (ec) { err = root + ": " + ec.message(); return false; }
    return true;
}

bool DirectoryLayer::find(std::string_view virtualPath, FileRef& out) const {
    auto it = index_.find(std::string(virtualPath));
    if (it == index_.end()) return false;
    out.offset = 0;
    out.size = entries_[it->second].size;
    out.index = it->second;
    return true;
}

bool DirectoryLayer::read(const FileRef& ref, std::vector<uint8_t>& out, std::string& err) const {
    if (ref.index >= entries_.size()) { err = "bad loose file"; return false; }
    const Entry& e = entries_[ref.index];
#ifdef _WIN32
    const auto wide = pathFromUtf8(e.diskPath).wstring();
    std::FILE* f = _wfopen(wide.c_str(), L"rb");
#else
    std::FILE* f = std::fopen(e.diskPath.c_str(), "rb");
#endif
    if (!f) { err = "cannot open " + e.diskPath; return false; }
    out.resize(size_t(e.size));
    const size_t n = out.empty() ? 0 : std::fread(out.data(), 1, out.size(), f);
    std::fclose(f);
    if (n != out.size()) { err = "short read in " + e.diskPath; return false; }
    return true;
}

void DirectoryLayer::forEach(const std::function<void(const std::string&, uint64_t)>& fn) const {
    for (const Entry& e : entries_) fn(e.virtualPath, e.size);
}

std::string DirectoryLayer::diskPath(const FileRef& ref) const {
    return ref.index < entries_.size() ? entries_[ref.index].diskPath : std::string();
}

// ---------------------------------------------------------------------------------------------
// The stack

void FileSystem::addLayer(std::unique_ptr<Layer> layer) { layers_.push_back(std::move(layer)); }

bool FileSystem::addArchive(const std::string& path, std::string& err) {
    auto layer = std::make_unique<ArchiveLayer>();
    if (!layer->open(path, err)) return false;
    addLayer(std::move(layer));
    return true;
}

bool FileSystem::addDirectory(const std::string& root, std::string& err, LayerKind kind) {
    auto layer = std::make_unique<DirectoryLayer>();
    if (!layer->open(root, err, kind)) return false;
    addLayer(std::move(layer));
    return true;
}

bool FileSystem::openDataFiles(const std::string& dataDir, const std::vector<std::string>& archives, std::string& err) {
    for (const std::string& a : archives)
        if (!addArchive(dataDir + "/" + a, err)) return false;
    return addDirectory(dataDir, err);
}

bool FileSystem::find(std::string_view path, Hit& out, bool originalOnly) const {
    const std::string v = normalize(path);
    for (size_t i = layers_.size(); i-- > 0;) {
        if (originalOnly && layers_[i]->kind() != LayerKind::Original) continue;
        if (layers_[i]->find(v, out.ref)) {
            out.layer = layers_[i].get();
            out.layerIndex = i;
            return true;
        }
    }
    return false;
}

bool FileSystem::replacedByMod(std::string_view path) const {
    const std::string v = normalize(path);
    const auto official = [](const Layer& l) {
        const std::string n = normalize(l.name());
        for (const std::string& a : requiredArchives()) {
            const std::string b = normalize(a);
            if (n.size() >= b.size() && n.compare(n.size() - b.size(), b.size(), b) == 0) return true;
        }
        return false;
    };
    Hit h;
    if (!find(v, h) || official(*h.layer)) return false;
    for (size_t i = h.layerIndex; i-- > 0;) {
        FileRef r;
        if (!official(*layers_[i]) || !layers_[i]->find(v, r)) continue;
        std::vector<uint8_t> a, b;
        std::string err;
        return !layers_[i]->read(r, a, err) || !h.layer->read(h.ref, b, err) || a != b;
    }
    return false;
}

bool FileSystem::exists(std::string_view path, bool originalOnly) const {
    Hit h;
    return find(path, h, originalOnly);
}

bool FileSystem::read(std::string_view path, std::vector<uint8_t>& out, std::string& err, bool originalOnly) const {
    Hit h;
    if (!find(path, h, originalOnly)) { err = "not found: " + normalize(path); return false; }
    return h.layer->read(h.ref, out, err);
}

std::string FileSystem::resolveTexture(std::string_view name, bool originalOnly) const { return resolvePicture("textures/", name, originalOnly); }
std::string FileSystem::resolveIcon(std::string_view name, bool originalOnly) const { return resolvePicture("icons/", name, originalOnly); }
std::string FileSystem::resolveBookArt(std::string_view name, int width, int height, bool originalOnly) const {
    std::string found = resolvePicture("bookart/", name, originalOnly);
    if (found.empty() && width > 0 && height > 0) {
        name = name.substr(0, name.find_last_of('.'));
        found = resolvePicture("bookart/", std::string(name) + "_" + std::to_string(width) + "_" + std::to_string(height), originalOnly);
    }
    return found;
}

std::string FileSystem::resolvePicture(const std::string& folder, std::string_view name, bool originalOnly) const {
    std::string n = normalize(name);
    if (n.rfind(folder, 0) == 0) n.erase(0, folder.size());
    if (size_t dot = n.find_last_of('.'); dot != std::string::npos && n.find('/', dot) == std::string::npos) n.resize(dot);
    std::string stem = n;
    if (size_t slash = stem.find_last_of('/'); slash != std::string::npos) stem.erase(0, slash + 1);
    for (const std::string& base : {n, stem})
        for (const char* ext : {".dds", ".tga", ".bmp"}) {
            std::string candidate = folder + base + ext;
            if (exists(candidate, originalOnly)) return candidate;
        }
    return {};
}

}  // namespace ash::vfs
