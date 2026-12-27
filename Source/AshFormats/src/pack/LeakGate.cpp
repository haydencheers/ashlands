#include "ash/pack/LeakGate.h"

#include "ash/nif/NifScene.h"
#include "ash/pack/Json.h"
#include "ash/vfs/FileSystem.h"
#include "ash/vfs/Ownership.h"
#include "ash/vfs/Sha256.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <thread>
#include <unordered_set>

namespace fs = std::filesystem;

namespace ash::pack {
namespace {
constexpr size_t kWindow = 48;
constexpr uint64_t kBase = 0x100000001B3ull;
constexpr uint32_t kIndexVersion = 2;
constexpr size_t kMaybeBits = size_t(1) << 26;

uint64_t windowHash(const uint8_t* p) {
    uint64_t h = 0;
    for (size_t i = 0; i < kWindow; ++i) h = h * kBase + p[i] + 1;
    return h;
}
size_t maybeAt(uint64_t h) { return size_t((h * 0x9E3779B97F4A7C15ull) >> 38); }

// Worth remembering: varied enough that no unrelated file holds the same bytes by chance.
bool varied(const uint8_t* p) {
    bool seen[256] = {};
    int n = 0;
    for (size_t i = 0; i < kWindow; ++i) if (!seen[p[i]]) { seen[p[i]] = true; ++n; }
    return n >= 24;
}

// Rounded on a grid set a little off: made models have many round measures, which must not sit on the edge between two steps.
uint64_t step(double v) { return uint64_t(int64_t(std::floor(v + 0.29))); }

uint32_t mixed(uint64_t a, uint64_t b, uint64_t c) {
    uint64_t h = a * 0x9E3779B97F4A7C15ull;
    h = (h ^ (h >> 29) ^ b) * 0xBF58476D1CE4E5B9ull;
    h = (h ^ (h >> 31) ^ c) * 0x94D049BB133111EBull;
    return uint32_t(h >> 32);
}

void unique(std::vector<uint32_t>& v) {
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
}
size_t shared(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
    size_t n = 0;
    for (size_t i = 0, k = 0; i < a.size() && k < b.size();) {
        if (a[i] < b[k]) ++i;
        else if (b[k] < a[i]) ++k;
        else { ++n; ++i; ++k; }
    }
    return n;
}

using Values = std::array<float, 32 * 32>;
// Averages of one channel (0-2) or of brightness (3) on a 32 x 32 grid.
Values shrink(const image::Image& img, int channel) {
    Values sum{};
    std::array<float, 32 * 32> count{};
    const uint32_t w = std::max(32u, img.width), h = std::max(32u, img.height);
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) {
            const uint8_t* p = &img.rgba[(size_t(uint64_t(y) * img.height / h) * img.width + size_t(uint64_t(x) * img.width / w)) * 4];
            const size_t at = size_t(uint64_t(y) * 32 / h) * 32 + size_t(uint64_t(x) * 32 / w);
            sum[at] += channel < 3 ? float(p[channel]) : (float(p[0]) + float(p[1]) + float(p[2])) / 3.f;
            count[at] += 1;
        }
    for (size_t i = 0; i < sum.size(); ++i) sum[i] /= count[i];
    return sum;
}
// Average 0 and length 1; false if there is next to nothing in the picture.
bool level(Values& v, float least) {
    double mean = 0, sq = 0;
    for (const float f : v) mean += f;
    mean /= double(v.size());
    for (float& f : v) { f -= float(mean); sq += double(f) * f; }
    if (std::sqrt(sq / double(v.size())) < least) return false;
    const float k = float(1 / std::sqrt(sq));
    for (float& f : v) f *= k;
    return true;
}
// What is left without the slow changes of light and dark: the pattern itself.
Values detail(const Values& v) {
    Values o;
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 32; ++x) {
            float s = 0;
            for (int dy = -2; dy <= 2; ++dy) for (int dx = -2; dx <= 2; ++dx) s += v[size_t((y + dy) & 31) * 32 + size_t((x + dx) & 31)];
            o[size_t(y) * 32 + size_t(x)] = v[size_t(y) * 32 + size_t(x)] - s / 25;
        }
    return o;
}
Values turned(const Values& v, int way) {  // the eight ways a square can be turned or mirrored
    Values o;
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 32; ++x) {
            int a = x, b = y;
            if (way & 1) a = 31 - a;
            if (way & 2) b = 31 - b;
            if (way & 4) std::swap(a, b);
            o[size_t(b) * 32 + size_t(a)] = v[size_t(y) * 32 + size_t(x)];
        }
    return o;
}
float likeness(const Values& a, const Values& b) {
    float s[8] = {};
    for (size_t i = 0; i < a.size(); i += 8) for (size_t k = 0; k < 8; ++k) s[k] += a[i + k] * b[i + k];
    return std::fabs(s[0] + s[1] + s[2] + s[3] + s[4] + s[5] + s[6] + s[7]);
}
// The picture without what is the same along a whole row or column.
Values unbanded(const Values& v) {
    std::array<float, 32> row{}, column{};
    float all = 0;
    for (size_t i = 0; i < v.size(); ++i) { row[i / 32] += v[i] / 32; column[i % 32] += v[i] / 32; all += v[i] / 1024; }
    Values o;
    for (size_t i = 0; i < v.size(); ++i) o[i] = v[i] - row[i / 32] - column[i % 32] + all;
    return o;
}
// How alike two pictures are, 0 to 1. Bands of light and dark alone, such as rows of planks, can agree by chance and
// never count for enough to refuse, unless the two are all but the same.
// Only a picture that is nearly the same is refused; resembling one is for people to judge.
constexpr float kRefuse = 0.9f, kReview = 0.5f;
float alike(const Values& whole, const Values& fine, const Values& otherWhole, const Values& otherFine, float atLeast) {
    float s = likeness(whole, otherWhole);
    if (s <= atLeast) return 0;
    s = std::min(s, likeness(fine, otherFine));
    if (s < kRefuse || s >= 0.97f) return s;  // that near is no chance
    const Values a = unbanded(whole), b = unbanded(otherWhole);
    const float weight = std::sqrt(likeness(a, a) * likeness(b, b));
    return weight > 0.02f && likeness(a, b) >= 0.6f * weight ? s : kRefuse - 0.01f;
}
// The middle of a picture, enlarged to the whole.
Values trimmed(const Values& v, float part) {
    Values o;
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 32; ++x) {
            const float fx = 15.5f + (float(x) - 15.5f) * part, fy = 15.5f + (float(y) - 15.5f) * part;
            const int a = int(fx), b = int(fy), c = std::min(a + 1, 31), d = std::min(b + 1, 31);
            const float u = fx - float(a), w = fy - float(b);
            const auto at = [&](int i, int k) { return v[size_t(k) * 32 + size_t(i)]; };
            o[size_t(y) * 32 + size_t(x)] = (at(a, b) * (1 - u) + at(c, b) * u) * (1 - w) + (at(a, d) * (1 - u) + at(c, d) * u) * w;
        }
    return o;
}
Values shifted(const Values& v, int dx, int dy) {
    Values o;
    for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; ++x) o[size_t(y) * 32 + size_t(x)] = v[size_t((y + dy) & 31) * 32 + size_t((x + dx) & 31)];
    return o;
}
using Coarse = std::array<float, 16 * 16>;
bool coarse(const Values& v, Coarse& o) {
    const Values f = detail(v);
    double sq = 0;
    for (size_t y = 0; y < 16; ++y)
        for (size_t x = 0; x < 16; ++x) {
            const size_t i = y * 64 + x * 2;
            const float s = f[i] + f[i + 1] + f[i + 32] + f[i + 33];
            o[y * 16 + x] = s;
            sq += double(s) * s;
        }
    if (std::sqrt(sq / 256) < 4) return false;
    for (float& s : o) s *= float(1 / std::sqrt(sq));
    return true;
}

std::string percent(double v) { return std::to_string(int(std::lround(v * 100))) + "%"; }
std::string lower(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c = char(c + 32); return s; }

bool slurp(const fs::path& p, std::vector<uint8_t>& out) {
    std::ifstream in(p, std::ios::binary | std::ios::ate);
    if (!in) return false;
    out.resize(size_t(in.tellg()));
    in.seekg(0);
    return out.empty() || bool(in.read(reinterpret_cast<char*>(out.data()), std::streamsize(out.size())));
}

GlbMesh fromNif(const nif::NifFile& file) {
    nif::ExtractOptions o;
    o.includeHidden = true;
    o.ignoreRootNodeTransform = true;
    GlbMesh m;
    for (const nif::MeshPart& p : nif::extractMeshes(file, o)) {
        GlbPart g;
        for (const auto& v : p.positions) g.positions.push_back({v[0], v[1], v[2]});
        for (const auto& t : p.triangles) g.triangles.push_back({t[0], t[1], t[2]});
        m.parts.push_back(std::move(g));
    }
    return m;
}

// Which install an index was made from: the masters' and archives' sizes.
std::string stamp(const std::string& dataDir) {
    std::string s = "v" + std::to_string(kIndexVersion);
    for (const auto* list : {&vfs::requiredMasters(), &vfs::requiredArchives()})
        for (const std::string& f : *list) {
            std::error_code ec;
            s += "|" + f + ":" + std::to_string(fs::file_size(fs::path(dataDir) / f, ec));
            if (ec) return {};
        }
    return s;
}

template <class T> void putRaw(std::ofstream& o, const T& v) { o.write(reinterpret_cast<const char*>(&v), sizeof v); }
template <class T> bool getRaw(std::ifstream& i, T& v) { return bool(i.read(reinterpret_cast<char*>(&v), sizeof v)); }
void putText(std::ofstream& o, const std::string& s) { putRaw(o, uint32_t(s.size())); o.write(s.data(), std::streamsize(s.size())); }
bool getText(std::ifstream& i, std::string& s) {
    uint32_t n;
    if (!getRaw(i, n) || n > 65536) return false;
    s.resize(n);
    return bool(i.read(s.data(), n));
}
void putList(std::ofstream& o, const std::vector<uint32_t>& v) { putRaw(o, uint32_t(v.size())); o.write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size() * 4)); }
bool getList(std::ifstream& i, std::vector<uint32_t>& v) {
    uint32_t n;
    if (!getRaw(i, n) || n > 50000000) return false;
    v.resize(n);
    return bool(i.read(reinterpret_cast<char*>(v.data()), std::streamsize(n) * 4));
}
}  // namespace

uint32_t LeakIndex::nameOf(const std::string& path) {
    if (names_.empty() || names_.back() != path) names_.push_back(path);
    return uint32_t(names_.size() - 1);
}

void LeakIndex::addFile(const std::string& path, const uint8_t* data, size_t size) {
    const uint32_t file = nameOf(path);
    vfs::Sha256 sha;
    sha.update(data, size);
    if (size) hashes_.emplace(sha.finishHex(), file);
    if (size < kWindow * 4) return;
    // Eight samples from a small file, one in each 2 KB of a large one.
    const size_t step = std::clamp<size_t>(size / 9, kWindow, 2048);
    for (size_t at = step; at + kWindow <= size; at += step)
        for (size_t k = 0; k < step && at + k + kWindow <= size; k += 16)
            if (varied(data + at + k)) { windows_.emplace(windowHash(data + at + k), file); break; }
}

void LeakIndex::addTexture(const std::string& path, const image::Image& img) {
    if (img.width == 0 || img.height == 0) return;
    const Values v = shrink(img, 3);
    Thumb t;
    for (size_t i = 0; i < t.size(); ++i) t[i] = uint8_t(std::lround(v[i]));
    thumbs_.emplace_back(nameOf(path), t);
}

LeakIndex::Shape LeakIndex::shapeOf(const GlbMesh& mesh) {
    struct Tri { double s[3]; };
    std::vector<Tri> tris;
    double area = 0;
    Shape out;
    for (const GlbPart& p : mesh.parts) {
        for (const auto& t : p.triangles) {
            Tri r{};
            for (size_t k = 0; k < 3; ++k) {
                const auto &a = p.positions[t[k]], &b = p.positions[t[(k + 1) % 3]];
                r.s[k] = std::sqrt(double(a[0] - b[0]) * (a[0] - b[0]) + double(a[1] - b[1]) * (a[1] - b[1]) + double(a[2] - b[2]) * (a[2] - b[2]));
            }
            std::sort(r.s, r.s + 3);
            const double h = (r.s[0] + r.s[1] + r.s[2]) / 2, a2 = h * (h - r.s[0]) * (h - r.s[1]) * (h - r.s[2]);
            if (a2 <= 1e-9) continue;  // no surface
            area += std::sqrt(a2);
            tris.push_back(r);
        }
        for (const auto& v : p.positions)
            out.points.push_back(mixed(step(v[0] * 8.0), step(v[1] * 8.0), step(v[2] * 8.0)));
    }
    const double k = area > 0 ? 2048 / std::sqrt(area) : 0;
    // Very small triangles, for their grid, are left out: they would match others by chance.
    for (const Tri& t : tris) {
        const auto key = [&](double scale) { return mixed(step(t.s[0] * scale), step(t.s[1] * scale), step(t.s[2] * scale)); };
        if (t.s[2] >= 1.5) out.sizes.push_back(key(64));
        if (t.s[2] * k >= 48) out.ratios.push_back(key(k));
    }
    unique(out.sizes);
    unique(out.ratios);
    unique(out.points);
    return out;
}

void LeakIndex::addMesh(const std::string& path, const GlbMesh& mesh) {
    Shape s = shapeOf(mesh);
    if (s.points.empty()) return;
    s.file = nameOf(path);
    shapes_.push_back(std::move(s));
}

void LeakIndex::finish() {
    maybe_.assign(kMaybeBits / 8, 0);
    for (const auto& w : windows_) maybe_[maybeAt(w.first) >> 3] |= uint8_t(1 << (maybeAt(w.first) & 7));
    ready_.clear();
    patterns_.clear();
    for (const auto& t : thumbs_) {
        Pattern p{t.first, {}, {}, 0};
        for (size_t i = 0; i < p.thumb.size(); ++i) p.thumb[i] = float(t.second[i]);
        for (const float part : {1.f, 0.94f, 0.88f}) {
            Ready r{t.first, trimmed(p.thumb, part), {}};
            r.fine = detail(r.whole);
            if (level(r.whole, 2.f) && level(r.fine, 0.7f)) ready_.push_back(r);
        }
        if (!coarse(p.thumb, p.coarse)) continue;
        for (size_t i = 0; i < 128; ++i) p.upper += p.coarse[i] * p.coarse[i];
        patterns_.push_back(p);
    }
}

bool LeakIndex::build(const std::string& dataDir, std::string& err) {
    *this = {};
    if (stamp(dataDir).empty()) { err = "the original game was not found in " + dataDir; return false; }
    vfs::FileSystem files;
    if (!files.openDataFiles(dataDir, vfs::requiredArchives(), err)) return false;
    // Every version of every file, not only the one the game would pick.
    struct Job { std::string path; const vfs::Layer* layer; vfs::FileRef ref; std::string disk; };
    std::vector<Job> jobs;
    for (size_t i = 0; i < files.layerCount(); ++i)
        files.layer(i).forEach([&](const std::string& p, uint64_t) {
            Job j{p, &files.layer(i), {}, {}};
            if (j.layer->find(p, j.ref)) jobs.push_back(std::move(j));
        });
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(dataDir, ec))
        if (e.is_regular_file() && lower(e.path().extension().string()) != ".bsa") jobs.push_back({lower(e.path().filename().string()), nullptr, {}, e.path().string()});

    // Each thread fills an index of its own from every nth file; they are joined at the end.
    const size_t threads = std::clamp<size_t>(std::thread::hardware_concurrency() / 2, 1, 8);
    std::vector<LeakIndex> parts(threads);
    std::vector<std::string> faults(threads);
    std::vector<std::thread> pool;
    for (size_t t = 0; t < threads; ++t)
        pool.emplace_back([&, t] {
            vfs::FileSystem own;  // archives keep one read position each
            std::string e;
            if (!own.openDataFiles(dataDir, vfs::requiredArchives(), e)) { faults[t] = e; return; }
            std::unordered_map<const vfs::Layer*, const vfs::Layer*> mine;
            for (size_t i = 0; i < own.layerCount(); ++i) mine[&files.layer(i)] = &own.layer(i);
            for (size_t i = t; i < jobs.size() && faults[t].empty(); i += threads) {
                const Job& j = jobs[i];
                std::vector<uint8_t> bytes;
                if (j.layer ? !mine[j.layer]->read(j.ref, bytes, e) : !slurp(fs::path(j.disk), bytes)) { faults[t] = "cannot read " + j.path; return; }
                parts[t].addFile(j.path, bytes.data(), bytes.size());
                const std::string ext = lower(fs::path(j.path).extension().string());
                if (ext == ".dds" || ext == ".tga") {
                    image::Image img;
                    if (image::decodeTexture(j.path, bytes.data(), bytes.size(), img, e)) parts[t].addTexture(j.path, img);
                } else if (ext == ".nif") {
                    nif::NifFile n;
                    nif::NifError ne;
                    if (n.parse(bytes.data(), bytes.size(), ne)) parts[t].addMesh(j.path, fromNif(n));
                }
            }
        });
    for (std::thread& t : pool) t.join();
    for (const std::string& f : faults) if (!f.empty()) { err = f; return false; }
    for (LeakIndex& p : parts) {
        const uint32_t base = uint32_t(names_.size());
        names_.insert(names_.end(), p.names_.begin(), p.names_.end());
        for (auto& h : p.hashes_) hashes_.emplace(h.first, h.second + base);
        for (auto& w : p.windows_) windows_.emplace(w.first, w.second + base);
        for (auto& th : p.thumbs_) thumbs_.emplace_back(th.first + base, th.second);
        for (Shape& s : p.shapes_) { s.file += base; shapes_.push_back(std::move(s)); }
        p = {};
    }
    // An index that misses most of the game would pass anything.
    if (names_.size() < 10000 || thumbs_.size() < 3000 || shapes_.size() < 4000) { err = "too few originals could be read"; return false; }
    finish();
    return true;
}

bool LeakIndex::save(const std::string& path) const {
    std::ofstream o(fs::path(path), std::ios::binary);
    putRaw(o, uint32_t(names_.size()));
    for (const std::string& n : names_) putText(o, n);
    putRaw(o, uint32_t(hashes_.size()));
    for (const auto& h : hashes_) { putText(o, h.first); putRaw(o, h.second); }
    putRaw(o, uint32_t(windows_.size()));
    for (const auto& w : windows_) { putRaw(o, w.first); putRaw(o, w.second); }
    putRaw(o, uint32_t(thumbs_.size()));
    for (const auto& t : thumbs_) { putRaw(o, t.first); putRaw(o, t.second); }
    putRaw(o, uint32_t(shapes_.size()));
    for (const Shape& s : shapes_) { putRaw(o, s.file); putList(o, s.sizes); putList(o, s.ratios); putList(o, s.points); }
    putText(o, "end");
    return bool(o);
}

bool LeakIndex::load(const std::string& path, const std::string& dataDir) {
    *this = {};
    // The install it was made from is kept beside it, so a half-written index is never trusted.
    std::ifstream s(fs::path(path + ".stamp"), std::ios::binary);
    const std::string made{std::istreambuf_iterator<char>(s), {}};
    if (made.empty() || made != stamp(dataDir)) return false;
    std::ifstream i(fs::path(path), std::ios::binary);
    uint32_t n = 0, file = 0;
    std::string text;
    bool ok = getRaw(i, n);
    for (uint32_t k = 0; ok && k < n; ++k) { ok = getText(i, text); names_.push_back(text); }
    ok = ok && getRaw(i, n);
    for (uint32_t k = 0; ok && k < n; ++k) { ok = getText(i, text) && getRaw(i, file); hashes_.emplace(text, file); }
    ok = ok && getRaw(i, n);
    for (uint32_t k = 0; ok && k < n; ++k) { uint64_t w = 0; ok = getRaw(i, w) && getRaw(i, file); windows_.emplace(w, file); }
    ok = ok && getRaw(i, n);
    for (uint32_t k = 0; ok && k < n; ++k) { auto& t = thumbs_.emplace_back(); ok = getRaw(i, t.first) && getRaw(i, t.second); }
    ok = ok && getRaw(i, n);
    for (uint32_t k = 0; ok && k < n; ++k) { Shape& h = shapes_.emplace_back(); ok = getRaw(i, h.file) && getList(i, h.sizes) && getList(i, h.ratios) && getList(i, h.points); }
    ok = ok && getText(i, text) && text == "end";
    const auto bad = [&](uint32_t f) { return f >= names_.size(); };
    for (const auto& h : hashes_) ok = ok && !bad(h.second);
    for (const auto& w : windows_) ok = ok && !bad(w.second);
    for (const auto& t : thumbs_) ok = ok && !bad(t.first);
    for (const Shape& h : shapes_) ok = ok && !bad(h.file);
    if (!ok) { *this = {}; return false; }
    finish();
    return true;
}

void LeakIndex::checkBytes(const std::string& file, const uint8_t* d, size_t size, std::vector<Finding>& out, bool inside) const {
    vfs::Sha256 sha;
    sha.update(d, size);
    if (const auto it = hashes_.find(sha.finishHex()); it != hashes_.end()) {
        out.push_back({Verdict::Refuse, file, "is the original " + names_[it->second]});
        return;
    }
    if (!inside || size < kWindow || maybe_.empty()) return;
    uint64_t top = 1;
    for (size_t i = 1; i < kWindow; ++i) top *= kBase;
    uint64_t h = windowHash(d);
    std::set<uint32_t> found;
    for (size_t at = 0;; ++at) {
        const size_t m = maybeAt(h);
        if (maybe_[m >> 3] >> (m & 7) & 1)
            if (const auto it = windows_.find(h); it != windows_.end()) found.insert(it->second);
        if (at + kWindow >= size) break;
        h = (h - top * (uint64_t(d[at]) + 1)) * kBase + d[at + kWindow] + 1;
    }
    if (!found.empty())
        out.push_back({Verdict::Refuse, file, "holds bytes of the original " + names_[*found.begin()] + (found.size() > 1 ? " and " + std::to_string(found.size() - 1) + " more" : "")});
}

void LeakIndex::checkTexture(const std::string& file, const image::Image& img, std::vector<Finding>& out) const {
    if (img.width == 0 || img.height == 0) return;
    struct Look { Values whole, fine; };
    std::vector<Look> looks;
    for (int c = 0; c < 4; ++c) {
        Values v = shrink(img, c), f = detail(v);
        if (!level(v, 2.f) || !level(f, 0.7f)) continue;
        bool again = false;  // the channels of a grey picture are all the same
        for (size_t i = 0; i < looks.size(); i += 8) again |= likeness(looks[i].whole, v) > 0.999f;
        if (again) continue;
        for (int w = 0; w < 8; ++w) looks.push_back({turned(v, w), turned(f, w)});
    }
    if (looks.empty()) { out.push_back({Verdict::Note, file, "too plain to compare as a picture"}); return; }
    float best = 0;
    uint32_t which = 0;
    for (const Ready& t : ready_)
        for (const Look& l : looks) {
            const float s = alike(l.whole, l.fine, t.whole, t.fine, best);
            if (s > best) { best = s; which = t.file; }
        }
    // A pattern that repeats may have been moved along: every offset, coarsely, and what looks close again in full.
    if (best < kRefuse) {
        const Values plain = shrink(img, 3);
        for (int w = 0; w < 8; ++w) {
            const Values v = turned(plain, w);
            Coarse mine;
            if (!coarse(v, mine)) break;
            std::array<std::array<float, 32>, 16> rows;  // each row twice over, so an offset is only a different start
            for (size_t y = 0; y < 16; ++y) for (size_t x = 0; x < 32; ++x) rows[y][x] = mine[y * 16 + (x & 15)];
            std::array<float, 16> upper{};  // how much the first eight rows weigh, from each start
            for (size_t dy = 0; dy < 16; ++dy) for (size_t y = 0; y < 8; ++y) for (size_t x = 0; x < 16; ++x) upper[dy] += rows[(y + dy) & 15][x] * rows[(y + dy) & 15][x];
            for (const Pattern& p : patterns_)
                for (size_t dy = 0; dy < 16; ++dy) {
                    // The most the other eight rows can still add.
                    const float rest = std::sqrt(std::max(0.f, 1 - upper[dy]) * std::max(0.f, 1 - p.upper));
                    for (size_t dx = 0; dx < 16; ++dx) {
                        float s[8] = {};
                        const auto add = [&](size_t from) {
                            for (size_t y = from; y < from + 8; ++y) {
                                const float *a = &rows[(y + dy) & 15][dx], *b = &p.coarse[y * 16];
                            for (size_t k = 0; k < 8; ++k) s[k] += a[k] * b[k] + a[k + 8] * b[k + 8];
                            }
                            return std::fabs(s[0] + s[1] + s[2] + s[3] + s[4] + s[5] + s[6] + s[7]);
                        };
                        if (add(0) + rest < 0.6f || add(8) < 0.6f) continue;
                        Values whole = p.thumb, fine = detail(whole);
                        if (!level(whole, 2.f) || !level(fine, 0.7f)) continue;
                        for (int ey = -1; ey <= 1; ++ey)
                            for (int ex = -1; ex <= 1; ++ex) {
                                Values a = shifted(v, int(dx) * 2 + ex, int(dy) * 2 + ey), f = detail(a);
                                if (!level(a, 2.f) || !level(f, 0.7f)) continue;
                                if (const float q = alike(a, f, whole, fine, best); q > best) { best = q; which = p.file; }
                            }
                    }
                }
        }
    }
    if (best >= kRefuse) out.push_back({Verdict::Refuse, file, "looks like the original " + names_[which] + " (" + percent(best) + " alike)"});
    else if (best >= kReview) out.push_back({Verdict::Review, file, "is somewhat like the original " + names_[which] + " (" + percent(best) + " alike)"});
}

void LeakIndex::checkMesh(const std::string& file, const GlbMesh& mesh, const std::string& startedFrom, std::vector<Finding>& out) const {
    const Shape s = shapeOf(mesh);
    const bool enhanced = startedFrom == "original";
    // Boxes and planks share their few triangles with much else, so only the same corners in the same places count.
    const bool few = std::max(s.sizes.size(), s.ratios.size()) < 12;
    if (few)
        for (const Shape& o : shapes_)
            if (o.points.size() >= 8 && o.points == s.points) { out.push_back({Verdict::Review, file, "is a simple shape with the same corners as the original " + names_[o.file]}); return; }

    double same = 0, kept = 0;
    uint32_t sameAs = 0, keptFrom = 0;
    for (const Shape& o : shapes_) {
        const auto share = [](size_t n, size_t of) { return of >= 12 && n >= 12 ? double(n) / double(of) : 0.0; };
        const size_t a = shared(s.sizes, o.sizes), b = shared(s.ratios, o.ratios);
        // How much of this mesh is the original, or how much of the original is in it.
        const double t = std::max({share(a, s.sizes.size()), share(a, o.sizes.size()), share(b, s.ratios.size())});
        if (t > same) { same = t; sameAs = o.file; }
        const double p = o.points.size() >= 24 ? double(shared(s.points, o.points)) / double(o.points.size()) : 0;
        if (p > kept) { kept = p; keptFrom = o.file; }
    }
    if (same >= 0.9) out.push_back({Verdict::Refuse, file, "has the shape of the original " + names_[sameAs] + " (" + percent(same) + " of its triangles)"});
    else if (enhanced) out.push_back({Verdict::Review, file, "is an enhanced original by its own record" + (std::max(same, kept) >= 0.25 ? "; nearest " + names_[same >= kept ? sameAs : keptFrom] : std::string())});
    else if (same >= 0.5 || kept >= 0.6)
        out.push_back({Verdict::Review, file, "is not marked as started from an original, but shares " + percent(std::max(same, kept)) + " of its " + (same >= kept ? "triangles" : "points") + " with " + names_[same >= kept ? sameAs : keptFrom]});
    else if (same >= 0.2 || kept >= 0.25)
        out.push_back({Verdict::Review, file, "shares " + percent(std::max(same, kept)) + " of its " + (same >= kept ? "triangles" : "points") + " with " + names_[same >= kept ? sameAs : keptFrom]});
    else if (few) out.push_back({Verdict::Note, file, "has too few large triangles to compare as a shape"});
}

bool checkFolder(const LeakIndex& index, const std::string& folder, bool release, GateReport& out, std::string& err) {
    out = {};
    const fs::path root = fs::path(folder);
    std::error_code ec;
    if (!fs::is_directory(root, ec)) { err = "no such folder: " + folder; return false; }
    std::unordered_map<std::string, std::string> started;
    std::vector<uint8_t> bytes;
    if (slurp(root / "provenance.json", bytes)) {
        Json j;
        if (Json::parse({reinterpret_cast<const char*>(bytes.data()), bytes.size()}, j))
            for (const Json& f : j["files"].items) started[f["file"].text] = f["startedFrom"].text;
        else out.findings.push_back({Verdict::Refuse, "provenance.json", "cannot be read"});
    }
    std::vector<fs::path> files;
    fs::recursive_directory_iterator it(root, ec), end;
    for (; !ec && it != end; it.increment(ec)) if (it->is_regular_file()) files.push_back(it->path());
    if (ec) { err = "cannot list " + folder; return false; }
    std::sort(files.begin(), files.end());
    std::string unread;
    size_t unreadCount = 0;
    static const std::set<std::string> text{".json", ".txt", ".md", ".ini", ".cpp", ".h", ".cs", ".ps1", ".uproject", ".uplugin"};
    std::vector<GateReport> each(files.size());
    std::vector<char> hidden(files.size());
    const auto one = [&](size_t i) {
        const fs::path& p = files[i];
        GateReport& out = each[i];
        std::vector<uint8_t> bytes;
        const std::u8string u = p.lexically_relative(root).generic_u8string();
        const std::string name(u.begin(), u.end()), ext = lower(p.extension().string());
        if (!slurp(p, bytes)) { out.findings.push_back({Verdict::Refuse, name, "cannot be read"}); return; }
        ++out.files;
        const size_t before = out.findings.size();
        const std::string from = started.count(name) ? started.at(name) : "";
        // An enhanced original keeps its texture layout, so pieces of its file are expected; its shape decides.
        index.checkBytes(name, bytes.data(), bytes.size(), out.findings, !(ext == ".glb" && from == "original"));
        if (out.findings.size() > before) return;
        std::string e;
        if (ext == ".dds" || ext == ".tga") {
            image::Image img;
            if (!image::decodeTexture(name, bytes.data(), bytes.size(), img, e)) { out.findings.push_back({Verdict::Refuse, name, "cannot be looked into: " + e}); return; }
            ++out.textures;
            index.checkTexture(name, img, out.findings);
        } else if (ext == ".glb") {
            GlbMesh m;
            if (!readGlb(bytes.data(), bytes.size(), m, e)) { out.findings.push_back({Verdict::Refuse, name, "cannot be looked into: " + e}); return; }
            ++out.meshes;
            if (m.images) out.findings.push_back({Verdict::Refuse, name, "holds pictures, which cannot be looked into"});
            index.checkMesh(name, m, from, out.findings);
        } else if (ext == ".nif" || ext == ".kf" || ext == ".esm" || ext == ".bsa") {
            out.findings.push_back({Verdict::Refuse, name, "is in one of the original game's formats"});
        } else if (!text.count(ext)) {
            if (!release) out.findings.push_back({Verdict::Refuse, name, "is of a kind that cannot be looked into"});
            else hidden[i] = 1;
        }
    };
    std::atomic<size_t> next{0};
    std::vector<std::thread> pool;
    for (size_t t = 0; t < std::clamp<size_t>(std::thread::hardware_concurrency() / 2, 1, 8); ++t)
        pool.emplace_back([&] { for (size_t i; (i = next++) < files.size();) one(i); });
    for (std::thread& t : pool) t.join();
    for (size_t i = 0; i < files.size(); ++i) {
        out.findings.insert(out.findings.end(), each[i].findings.begin(), each[i].findings.end());
        out.files += each[i].files;
        out.textures += each[i].textures;
        out.meshes += each[i].meshes;
        if (hidden[i]) { ++unreadCount; unread = lower(files[i].extension().string()); }
    }
    if (unreadCount) out.findings.push_back({Verdict::Review, "", std::to_string(unreadCount) + " files (such as " + unread + ") were only searched for bytes of the originals; compressed ones hide them"});
    out.passed = out.files > 0;
    for (const Finding& f : out.findings) out.passed = out.passed && f.verdict != Verdict::Refuse;
    return true;
}

bool buildOrLoad(LeakIndex& index, const std::string& dataDir, const std::string& path, bool& built, std::string& err) {
    built = false;
    if (index.load(path, dataDir)) return true;
    built = true;
    if (!index.build(dataDir, err)) return false;
    std::error_code ec;
    fs::remove(fs::path(path + ".stamp"), ec);
    if (fs::path(path).has_parent_path()) fs::create_directories(fs::path(path).parent_path(), ec);
    if (index.save(path)) std::ofstream(fs::path(path + ".stamp"), std::ios::binary) << stamp(dataDir);
    return true;  // an index that cannot be kept still serves this run
}
}  // namespace ash::pack
