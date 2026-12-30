#include "ash/scatter/Scatter.h"

#include "ash/esm/Ground.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/nif/NifScene.h"
#include "ash/pack/Json.h"
#include "ash/pack/Pack.h"
#include "ash/pack/Solid.h"
#include "ash/vfs/FileSystem.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace ash::scatter {
namespace {
using pack::Json;
constexpr float kCell = esm::kCellSize;
constexpr float kTile = kCell / esm::kLandTexTiles;  // one ground picture
constexpr float kSea = -1;                           // where the water is drawn (AshExterior.cpp, kExteriorSeaLevel)

// ---- Reading ----

// What is wrong with an entry (the first thing is enough: the entry is left out), and fields that are passed over.
struct Reader {
    std::string wrong;
    std::vector<std::string> passed;
    void bad(const std::string& what) { if (wrong.empty()) wrong = what; }

    void onlyFields(const Json& o, std::initializer_list<std::string_view> known, const char* where) {
        for (const auto& [k, v] : o.fields)
            if (k != "note" && std::find(known.begin(), known.end(), k) == known.end())
                passed.push_back(k == "near" ? "\"near\" is not supported yet and is passed over" : "unknown field \"" + k + "\"" + where + " is passed over");
    }
    std::vector<std::string> texts(const Json& v, const char* what) {
        std::vector<std::string> out;
        if (v.type != Json::Type::Array || v.items.empty()) bad(std::string(what) + " is not a list");
        for (const Json& i : v.items) {
            if (i.type != Json::Type::String || i.text.empty()) bad(std::string(what) + " has something that is not a text");
            else out.push_back(i.text);
        }
        return out;
    }
    // Keeps what is there when the field is missing.
    void number(const Json& v, float least, float most, const char* what, float& to) {
        if (v.isNull()) return;
        if (v.type != Json::Type::Number || !(v.number >= least && v.number <= most)) bad(std::string(what) + " is out of range");
        else to = float(v.number);
    }
    void two(const Json& v, float least, float most, const char* what, float& a, float& b) {
        if (v.isNull()) return;
        if (v.type != Json::Type::Array || v.items.size() != 2) { bad(std::string(what) + " is not a pair of numbers"); return; }
        number(v.items[0], least, most, what, a);
        number(v.items[1], least, most, what, b);
        if (a > b) bad(std::string(what) + " is not [least, most]");
    }
    void yes(const Json& v, const char* what, bool& to) {
        if (v.isNull()) return;
        if (v.type != Json::Type::Bool) bad(std::string(what) + " is neither true nor false");
        else to = v.number != 0;
    }
    void three(const Json& v, float least, float most, const char* what, std::array<float, 3>& to) {
        if (v.type != Json::Type::Array || v.items.size() != 3) { bad(std::string(what) + " is not three numbers"); return; }
        for (size_t k = 0; k < 3; ++k) {
            if (v.items[k].type != Json::Type::Number) bad(std::string(what) + " is not three numbers");
            number(v.items[k], least, most, what, to[k]);
        }
    }
    bool object(const Json& v, const char* what) {
        if (v.isNull()) return false;
        if (v.type != Json::Type::Object) bad(std::string(what) + " is not an object");
        return v.type == Json::Type::Object;
    }
};

Entry readEntry(const Json& j, const std::string& folder, Reader& r) {
    Entry e;
    if (j.type != Json::Type::Object) { r.bad("not an object"); return e; }
    r.onlyFields(j, {"id", "on", "regions", "models", "perSquareMetre", "patches", "scale", "sink", "followSlope", "maxSlope", "aboveWater", "depth", "float", "shadow", "beside", "clear", "fade", "tint", "wind"}, "");
    e.id = j["id"].text;
    if (j["id"].type != Json::Type::String || e.id.empty()) r.bad("no id");
    for (const std::string& t : r.texts(j["on"], "on")) {
        e.on.push_back(pack::textureKey(t));
        if (e.on.back().rfind("textures/", 0) != 0) r.bad("on names something that is not under textures/");
    }
    if (!j["regions"].isNull())
        for (const std::string& t : r.texts(j["regions"], "regions")) e.regions.push_back(esm::toLowerAscii(t));
    if (j["models"].type != Json::Type::Array || j["models"].items.empty()) r.bad("models is not a list");
    for (const Json& m : j["models"].items) {
        Model model;
        r.onlyFields(m, {"lods", "share"}, " in models");
        const std::vector<std::string> lods = r.texts(m["lods"], "lods");
        if (lods.size() > 4) r.bad("more than four lods");
        for (const std::string& l : lods) {
            std::string why;
            if (!pack::packFile(folder, l, model.lods.emplace_back(), why)) r.bad(why);
        }
        float share = 1;
        r.number(m["share"], 1, 1000, "share", share);
        model.share = int(share);
        e.models.push_back(std::move(model));
    }
    if (j["perSquareMetre"].isNull()) r.bad("no perSquareMetre");
    r.number(j["perSquareMetre"], 0.001f, 30, "perSquareMetre", e.perSquareMetre);
    if (const Json& p = j["patches"]; r.object(p, "patches")) {
        r.onlyFields(p, {"size", "cover"}, " in patches");
        r.number(p["size"], 0.5f, 100, "patches size", e.patchSize);
        r.number(p["cover"], 0, 1, "patches cover", e.cover);
    }
    r.two(j["scale"], 0.05f, 20, "scale", e.smallest, e.largest);
    r.number(j["sink"], -1, 5, "sink", e.sink);
    r.number(j["followSlope"], 0, 1, "followSlope", e.followSlope);
    r.number(j["maxSlope"], 0, 90, "maxSlope", e.maxSlope);
    r.yes(j["float"], "float", e.floats);
    r.yes(j["shadow"], "shadow", e.shadow);
    r.yes(j["beside"], "beside", e.beside);
    r.two(j["aboveWater"], -100, 2000, "aboveWater", e.lowest, e.highest);
    if (const Json& d = j["depth"]; !d.isNull()) {
        if (!j["aboveWater"].isNull()) r.bad("both depth and aboveWater");
        float least = 0, most = 0;
        r.two(d, 0, 100, "depth", least, most);
        e.lowest = -most;
        e.highest = -least;
    } else if (e.floats) r.bad("float without depth");
    if (const Json& c = j["clear"]; r.object(c, "clear")) {
        r.onlyFields(c, {"doors", "paths", "objects", "harvest"}, " in clear");
        r.number(c["doors"], 0, 50, "clear doors", e.clear.doors);
        r.number(c["paths"], 0, 50, "clear paths", e.clear.paths);
        r.number(c["objects"], 0, 3, "clear objects", e.clear.objects);
        r.number(c["harvest"], 0, 50, "clear harvest", e.clear.harvest);
    }
    r.two(j["fade"], 1, 200, "fade", e.fadeFrom, e.fadeTo);
    r.number(j["tint"], 0, 1, "tint", e.tint);
    r.number(j["wind"], 0, 1, "wind", e.wind);
    return e;
}

Piece readPiece(const Json& j, const std::string& folder, Reader& r) {
    Piece p;
    if (j.type != Json::Type::Object) { r.bad("not an object"); return p; }
    p.id = j["id"].text;
    if (j["id"].type != Json::Type::String || p.id.empty()) r.bad("no id");
    if (!j["solid"].isNull()) r.bad("\"solid\" is not possible: a placed piece is looks only, or brings a \"shape\"");
    r.onlyFields(j, {"id", "lods", "at", "shadow", "shape", "solid"}, "");
    const std::vector<std::string> lods = r.texts(j["lods"], "lods");
    if (lods.size() > 4) r.bad("more than four lods");
    for (const std::string& l : lods) {
        std::string why;
        if (!pack::packFile(folder, l, p.lods.emplace_back(), why)) r.bad(why);
    }
    r.yes(j["shadow"], "shadow", p.shadow);
    // A shape that cannot be used costs the piece only its being solid.
    if (!j["shape"].isNull()) {
        std::string why;
        pack::Solid s;
        if (j["shape"].type != Json::Type::String || !pack::packFile(folder, j["shape"].text, p.shape, why) || !pack::readSolid(p.shape, s, why)) {
            r.passed.push_back("the shape is not used, one walks through it: " + (why.empty() ? std::string("not a file name") : why));
            p.shape.clear();
        }
    }
    if (j["at"].type != Json::Type::Array || j["at"].items.empty()) r.bad("at is not a list");
    for (const Json& s : j["at"].items) {
        Spot spot;
        if (s.type != Json::Type::Object) { r.bad("at has something that is not an object"); continue; }
        if (!s["solid"].isNull()) r.bad("\"solid\" is not possible: a placed piece is looks only, or brings a \"shape\"");
        r.onlyFields(s, {"pos", "turn", "scale", "solid"}, " in at");
        r.three(s["pos"], -4e6f, 4e6f, "pos", spot.at);
        if (!s["turn"].isNull()) r.three(s["turn"], -360, 360, "turn", spot.turn);
        for (float& v : spot.turn) v *= 3.14159265f / 180;
        r.number(s["scale"], 0.05f, 20, "scale", spot.scale);
        p.spots.push_back(spot);
    }
    return p;
}

// ---- Chance that comes from the place itself ----

uint64_t mix(uint64_t v) {
    v += 0x9E3779B97F4A7C15ull;
    v = (v ^ (v >> 30)) * 0xBF58476D1CE4E5B9ull;
    v = (v ^ (v >> 27)) * 0x94D049BB133111EBull;
    return v ^ (v >> 31);
}
uint64_t mixText(std::string_view s, uint64_t v) {
    for (const char c : s) v = mix(v ^ uint8_t(c));
    return v;
}
struct Dice {
    uint64_t state;
    Dice(uint64_t seed, int64_t x, int64_t y) : state(mix(mix(seed ^ uint64_t(x)) ^ uint64_t(y))) {}
    float next() { return float(double((state = mix(state)) >> 40) / double(1 << 24)); }  // 0 to just below 1
};

// Smooth hills and hollows about one unit wide, 0 to 1.
float hills(uint64_t seed, float x, float y) {
    const auto layer = [seed](float px, float py, uint64_t which) {
        const float fx = std::floor(px), fy = std::floor(py);
        const auto at = [&](int dx, int dy) { return Dice(seed + which, int64_t(fx) + dx, int64_t(fy) + dy).next(); };
        const auto ease = [](float t) { return t * t * (3 - 2 * t); };
        const float u = ease(px - fx), v = ease(py - fy);
        return std::lerp(std::lerp(at(0, 0), at(1, 0), u), std::lerp(at(0, 1), at(1, 1), u), v);
    };
    return layer(x, y, 0) * 0.7f + layer(x * 2.3f + 7.1f, y * 2.3f + 3.7f, 1) * 0.3f;
}
// The height above which `cover` of the ground lies.
float shoreOf(float cover) {
    static const std::vector<float> heights = [] {
        std::vector<float> h;
        for (int i = 0; i < 128 * 128; ++i) h.push_back(hills(1, float(i % 128) * 0.61f, float(i / 128) * 0.61f));
        std::sort(h.begin(), h.end());
        return h;
    }();
    return heights[std::min(heights.size() - 1, size_t((1 - cover) * float(heights.size())))];
}

// ---- The ground of one cell ----

struct Land {
    std::array<float, esm::kLandVerts * esm::kLandVerts> z;
    const esm::Land& land;
    float west, south;

    Land(const esm::Land& l, int x, int y) : z(esm::accumulateHeights(l)), land(l), west(float(x) * kCell), south(float(y) * kCell) {
        for (float& h : z) h *= esm::kLandHeightScale;
    }
    struct Spot { float z; std::array<float, 3> normal; };
    // As the mesh is made: each square split from its south-west to its north-east corner.
    Spot at(float x, float y) const {
        constexpr float kStep = esm::kLandVertexSpacing;
        const float lx = std::clamp((x - west) / kStep, 0.f, 64.f), ly = std::clamp((y - south) / kStep, 0.f, 64.f);
        const int ix = std::min(int(lx), 63), iy = std::min(int(ly), 63);
        const float fx = lx - float(ix), fy = ly - float(iy);
        const auto h = [&](int dx, int dy) { return z[size_t((iy + dy) * esm::kLandVerts + ix + dx)]; };
        const float a = h(0, 0), c = h(1, 1);
        const float east = fx >= fy ? h(1, 0) - a : c - h(0, 1), north = fx >= fy ? c - h(1, 0) : h(0, 1) - a;
        const float l = std::sqrt(east * east + north * north + kStep * kStep);
        return {a + fx * east + fy * north, {-east / l, -north / l, kStep / l}};
    }
    std::array<float, 3> colour(float x, float y) const {
        if (!land.hasColors) return {1, 1, 1};
        const float lx = std::clamp((x - west) / esm::kLandVertexSpacing, 0.f, 64.f), ly = std::clamp((y - south) / esm::kLandVertexSpacing, 0.f, 64.f);
        const int ix = std::min(int(lx), 63), iy = std::min(int(ly), 63);
        const float fx = lx - float(ix), fy = ly - float(iy);
        std::array<float, 3> out{};
        for (size_t k = 0; k < 3; ++k) {
            const auto c = [&](int dx, int dy) { return float(land.colors[size_t((iy + dy) * esm::kLandVerts + ix + dx) * 3 + k]) / 255.f; };
            out[k] = std::lerp(std::lerp(c(0, 0), c(1, 0), fx), std::lerp(c(0, 1), c(1, 1), fx), fy);
        }
        return out;
    }
};

// What stands on or in the ground, on a grid of about 21 cm.
class Stood {
public:
    static constexpr int kSide = 512;
    static constexpr float kStep = kCell / kSide;

    explicit Stood(const Land& land) : land_(land), hit_(size_t(kSide) * kSide), wet_(size_t(kSide) * kSide), over_(size_t(kSide) * kSide, 1e30f), top_(size_t(kSide) * kSide) {
        ground_.reserve(hit_.size());
        for (int i = 0; i < kSide * kSide; ++i) ground_.push_back(land.at(land.west + (float(i % kSide) + 0.5f) * kStep, land.south + (float(i / kSide) + 0.5f) * kStep).z);
        highest_ = *std::max_element(ground_.begin(), ground_.end());
        lowest_ = *std::min_element(ground_.begin(), ground_.end());
    }

    void add(const esm::GroundMesh& mesh, const esm::CellRef& ref, bool plant) {
        const float reach = mesh.radius * ref.scale;
        const float px = ref.pos[0] - land_.west, py = ref.pos[1] - land_.south;
        if (px + reach < 0 || py + reach < 0 || px - reach > kCell || py - reach > kCell || ref.pos[2] + reach < lowest_ - kUnder || ref.pos[2] - reach > std::max(highest_ + kOver, kAfloat)) return;
        const auto r = esm::refRotationMatrix(ref.rot);
        std::vector<std::array<float, 3>> at;
        at.reserve(mesh.positions.size());
        for (const auto& p : mesh.positions)
            at.push_back({px + ref.scale * (r[0] * p[0] + r[1] * p[1] + r[2] * p[2]), py + ref.scale * (r[3] * p[0] + r[4] * p[1] + r[5] * p[2]),
                          ref.pos[2] + ref.scale * (r[6] * p[0] + r[7] * p[1] + r[8] * p[2])});
        for (const auto& t : mesh.triangles) triangle(at[t[0]], at[t[1]], at[t[2]], plant);
    }

    // The ground that is taken, widened by a distance in original units.
    std::vector<char> taken(float wide, bool afloat = false) const {
        std::vector<char> bare(hit_.size()), out;
        for (size_t i = 0; i < bare.size(); ++i) bare[i] = afloat ? wet_[i] : hit_[i] || (over_[i] < 1e29f && top_[i]);
        out = bare;
        const int reach = int(std::ceil(wide / kStep));
        std::vector<std::pair<int, int>> disc;
        for (int dy = -reach; dy <= reach; ++dy)
            for (int dx = -reach; dx <= reach; ++dx)
                if ((dx || dy) && std::hypot(float(dx), float(dy)) * kStep < wide + kStep * 0.7f) disc.emplace_back(dx, dy);
        if (wide <= 0) return out;
        for (int y = 0; y < kSide; ++y)
            for (int x = 0; x < kSide; ++x)
                if (bare[size_t(y) * kSide + size_t(x)])
                    for (const auto& [dx, dy] : disc)
                        if (x + dx >= 0 && y + dy >= 0 && x + dx < kSide && y + dy < kSide) out[size_t(y + dy) * kSide + size_t(x + dx)] = 1;
        return out;
    }

private:
    static constexpr float kUnder = 0.3f * kMetre, kOver = 0.7f * kMetre;  // what is this near to the ground is in the way of a tuft
    static constexpr float kAfloat = 0.15f * kMetre;                      // and this near to the water's surface, of what floats
    using P = std::array<float, 3>;

    void triangle(const P& a, const P& b, const P& c, bool plant) {
        const auto [zl, zh] = std::minmax({a[2], b[2], c[2]});
        const auto [xl, xh] = std::minmax({a[0], b[0], c[0]});
        const auto [yl, yh] = std::minmax({a[1], b[1], c[1]});
        if (xh < 0 || yh < 0 || xl > kCell || yl > kCell || zh < lowest_ - kUnder || (plant && zl > std::max(highest_ + kOver, kAfloat))) return;
        const P u{b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v{c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        const P n{u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
        const float size = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (size <= 0) return;
        const float up = n[2] / size;
        const float edge = std::max({std::hypot(u[0], u[1], u[2]), std::hypot(v[0], v[1], v[2]), std::hypot(c[0] - b[0], c[1] - b[1], c[2] - b[2])});
        const int parts = std::clamp(int(edge / (kStep * 0.7f)) + 1, 1, 1024);
        for (int i = 0; i <= parts; ++i)
            for (int k = 0; k <= parts - i; ++k) {
                const float s = float(i) / float(parts), t = float(k) / float(parts);
                const float x = a[0] + s * u[0] + t * v[0], y = a[1] + s * u[1] + t * v[1];
                if (x < 0 || y < 0 || x >= kCell || y >= kCell) continue;
                const size_t at = size_t(y / kStep) * kSide + size_t(x / kStep);
                const float high = a[2] + s * u[2] + t * v[2] - ground_[at];
                if (const float z = high + ground_[at]; std::abs(z) < kAfloat) wet_[at] = 1;
                if (high < -kUnder) continue;
                if (high < kOver) hit_[at] = 1;
                // The first surface over the ground, seen from above: the ground is inside or under something. From below, it is under a roof.
                if (!plant && std::abs(up) > 0.15f && high < over_[at]) { over_[at] = high; top_[at] = up > 0; }
            }
    }

    const Land& land_;
    std::vector<char> hit_, wet_;
    std::vector<float> over_, ground_;
    std::vector<char> top_;
    float highest_ = 0, lowest_ = 0;
};

struct Circle { float x, y, r; };
struct Line { float ax, ay, bx, by; };
float toLine(const Line& l, float x, float y) {
    const float dx = l.bx - l.ax, dy = l.by - l.ay, d = dx * dx + dy * dy;
    const float t = d > 0 ? std::clamp(((x - l.ax) * dx + (y - l.ay) * dy) / d, 0.f, 1.f) : 0.f;
    return std::hypot(l.ax + t * dx - x, l.ay + t * dy - y);
}

// An entry that has something to do in this cell.
struct Active {
    const Entry* entry;
    uint16_t list, number;
    std::set<std::string> on;
};
}  // namespace

bool readScatter(std::string_view json, const std::string& folder, List& out, std::string& err) {
    out = {};
    if (json.substr(0, 3) == "\xEF\xBB\xBF") json.remove_prefix(3);
    Json root;
    if (!Json::parse(json, root) || root.type != Json::Type::Object) { err = "pack.json is not valid JSON"; return false; }
    out.pack = root["id"].text;
    if (const Json& places = root["places"]; !places.isNull() && places.type != Json::Type::Array) out.notes.push_back("places is not a list");
    else {
        std::set<std::string> known;
        for (const Json& j : places.items) {
            Reader r;
            Piece p = readPiece(j, folder, r);
            const std::string what = "places \"" + (p.id.empty() ? "?" : p.id) + "\"";
            if (r.wrong.empty() && !known.insert(p.id).second) r.bad("a second entry of that name");
            for (const std::string& n : r.passed) out.notes.push_back(what + ": " + n);
            if (r.wrong.empty()) out.pieces.push_back(std::move(p));
            else out.notes.push_back(what + " left out: " + r.wrong);
        }
    }
    if (root["scatter"].isNull()) return true;
    if (root["scatter"].type != Json::Type::Array) { out.notes.push_back("scatter is not a list"); return true; }
    std::set<std::string> ids;
    for (const Json& j : root["scatter"].items) {
        Reader r;
        Entry e = readEntry(j, folder, r);
        const std::string what = "scatter \"" + (e.id.empty() ? "?" : e.id) + "\"";
        if (r.wrong.empty() && !ids.insert(e.id).second) r.bad("a second entry of that name");
        for (const std::string& p : r.passed) out.notes.push_back(what + ": " + p);
        if (r.wrong.empty()) out.entries.push_back(std::move(e));
        else out.notes.push_back(what + " left out: " + r.wrong);
    }
    return true;
}

std::shared_ptr<const esm::GroundMesh> shapeOf(const nif::NifFile& file) {
    nif::ExtractOptions o;
    o.ignoreRootNodeTransform = true;
    o.includeCollision = false;
    auto out = std::make_shared<esm::GroundMesh>();
    for (const nif::MeshPart& p : nif::extractMeshes(file, o)) {
        if (p.collision || p.hidden || p.editorMarker || p.skinned) continue;
        const uint32_t first = uint32_t(out->positions.size());
        for (const auto& v : p.positions) out->positions.push_back({v[0], v[1], v[2]});
        for (const auto& t : p.triangles) out->triangles.push_back({first + t[0], first + t[1], first + t[2]});
    }
    if (out->triangles.empty()) return nullptr;
    out->computeRadius();
    return out;
}

std::vector<Place> scatterCell(const esm::WorldDatabase& db, const std::vector<List>& lists, int x, int y, const Shapes& shapes, float most) {
    std::vector<Place> out;
    const esm::MergedLand* own = db.findLand(x, y);
    const esm::MergedCell* cell = db.findExterior(x, y);
    if (!own || !own->land.hasHeights || most <= 0) return out;
    const std::string region = cell ? esm::toLowerAscii(cell->header.region) : std::string();

    // For every ground picture the highest pack that names it here.
    std::vector<Active> active;
    std::map<std::string, size_t> owner;
    for (size_t l = 0; l < lists.size(); ++l)
        for (size_t i = 0; i < lists[l].entries.size(); ++i) {
            const Entry& e = lists[l].entries[i];
            if (!e.regions.empty() && std::find(e.regions.begin(), e.regions.end(), region) == e.regions.end()) continue;
            Active a{&e, uint16_t(l), uint16_t(i), {}};
            for (const std::string& t : e.on)
                if (e.beside || owner.emplace(t, l).first->second == l) a.on.insert(t);
            if (!a.on.empty() && active.size() < 64) active.push_back(std::move(a));
        }
    if (active.empty()) return out;

    // The pictures of the cell's tiles and the first of its neighbours', as the ground is drawn (AshTerrain.cpp, LandIndex).
    constexpr int kTiles = esm::kLandTexTiles, kRow = kTiles + 2;
    struct Tile { const esm::LandTexture* texture = nullptr; uint64_t grows = 0; };
    std::array<Tile, size_t(kRow) * kRow> tiles;
    uint64_t any = 0;
    std::map<const esm::LandTexture*, uint64_t> grows;
    for (int r = 0; r < kRow; ++r)
        for (int c = 0; c < kRow; ++c) {
            int tx = c - 1, ty = r - 1, cx = x, cy = y;
            if (tx < 0) { tx += kTiles; --cx; } else if (tx >= kTiles) { tx -= kTiles; ++cx; }
            if (ty < 0) { ty += kTiles; --cy; } else if (ty >= kTiles) { ty -= kTiles; ++cy; }
            const esm::MergedLand* l = db.findLand(cx, cy);
            if (!l || !l->land.hasTextures) { l = own; tx = std::clamp(c - 1, 0, kTiles - 1); ty = std::clamp(r - 1, 0, kTiles - 1); }
            Tile& t = tiles[size_t(r * kRow + c)];
            if (l->land.hasTextures) t.texture = db.findLandTexture(l->sourceFile, esm::landTextureAt(l->land, tx, ty));
            const auto [known, fresh] = grows.emplace(t.texture, 0);
            if (fresh) {
                const std::string key = pack::textureKey(t.texture ? "textures/" + t.texture->texture : "textures/_land_default.dds");
                for (size_t i = 0; i < active.size(); ++i) if (active[i].on.count(key)) known->second |= uint64_t(1) << i;
            }
            any |= t.grows = known->second;
        }
    if (!any) return out;

    // What to keep clear of, here and next door.
    const Land land(own->land, x, y);
    Stood stood(land);
    std::vector<Circle> doors, harvest;
    std::vector<Line> paths;
    const float middleX = land.west + kCell / 2, middleY = land.south + kCell / 2;
    const auto near = [&](float px, float py, float more) { return std::abs(px - middleX) < kCell / 2 + more && std::abs(py - middleY) < kCell / 2 + more; };
    constexpr float kFar = 50 * kMetre;
    for (int cy = y - 1; cy <= y + 1; ++cy)
        for (int cx = x - 1; cx <= x + 1; ++cx) {
            if (const esm::MergedCell* c = db.findExterior(cx, cy))
                for (const esm::PlacedRef& p : c->refs) {
                    const esm::BaseObject* b = db.findBase(p.ref.baseId);
                    if (!b) continue;
                    const bool isNear = near(p.ref.pos[0], p.ref.pos[1], kFar);
                    if (b->type == esm::BaseType::Door && isNear) doors.push_back({p.ref.pos[0], p.ref.pos[1], 0});
                    if (b->type == esm::BaseType::Container && b->container && (b->container->flags & esm::kContainerOrganic) && isNear) harvest.push_back({p.ref.pos[0], p.ref.pos[1], 0});
                    if (b->model.empty() || b->type == esm::BaseType::Npc || b->type == esm::BaseType::Creature || b->type == esm::BaseType::LeveledCreature) continue;
                    const std::string model = vfs::FileSystem::normalize(b->model);
                    if (model.rfind("marker_", 0) == 0) continue;
                    if (const auto shape = shapes ? shapes(b->model) : nullptr) stood.add(*shape, p.ref, model.rfind("f/", 0) == 0);
                }
            if (const nav::PathGrid* g = db.findPathGrid(cx, cy)) {
                const float ox = float(cx) * kCell, oy = float(cy) * kCell;
                for (size_t i = 0; i < g->points.size(); ++i) {
                    const float ax = g->points[i][0] + ox, ay = g->points[i][1] + oy;
                    if (near(ax, ay, kFar)) paths.push_back({ax, ay, ax, ay});
                    if (i < g->links.size())
                        for (const uint32_t to : g->links[i])
                            if (to > i && to < g->points.size()) paths.push_back({ax, ay, g->points[to][0] + ox, g->points[to][1] + oy});
                }
            }
        }

    std::map<std::pair<float, bool>, std::vector<char>> takenBy;
    for (size_t n = 0; n < active.size(); ++n) {
        if (!(any >> n & 1)) continue;
        const Entry& e = *active[n].entry;
        const uint64_t seed = mixText(e.id, mixText(lists[active[n].list].pack, 17));
        std::vector<char>& taken = takenBy[{e.clear.objects, e.floats}];
        if (taken.empty()) taken = stood.taken(e.clear.objects * kMetre, e.floats);
        int shares = 0;
        for (const Model& m : e.models) shares += m.share;
        const float shore = shoreOf(e.cover), level = std::cos(e.maxSlope * 3.14159265f / 180);
        const float apart = kMetre / std::sqrt(e.perSquareMetre);  // one try in each square of this side, the squares the same for all cells
        const int64_t gx0 = int64_t(std::floor(land.west / apart)), gx1 = int64_t(std::floor((land.west + kCell) / apart));
        const int64_t gy0 = int64_t(std::floor(land.south / apart)), gy1 = int64_t(std::floor((land.south + kCell) / apart));
        for (int64_t gy = gy0; gy <= gy1; ++gy)
            for (int64_t gx = gx0; gx <= gx1; ++gx) {
                Dice dice(seed, gx, gy);
                const float rank = dice.next();
                if (rank >= most) continue;
                Place p;
                p.rank = rank;
                const float px = (float(gx) + dice.next()) * apart, py = (float(gy) + dice.next()) * apart;
                const float lx = px - land.west, ly = py - land.south;
                if (lx < 0 || ly < 0 || lx >= kCell || ly >= kCell) continue;
                const float chance = dice.next(), ragged = dice.next(), size = dice.next(), turn = dice.next();
                float which = dice.next() * float(shares);
                if (e.cover < 1 && hills(seed, px / (e.patchSize * kMetre), py / (e.patchSize * kMetre)) + (ragged - 0.5f) * 0.12f < shore) continue;

                // The four pictures that meet here and how much there is of each, as the ground is drawn (M_AshTerrain).
                const float tx = lx / kTile - 0.5f, ty = ly / kTile - 0.5f;
                const int bx = int(std::floor(tx)), by = int(std::floor(ty));
                const auto sharp = [](float f) { return std::clamp((f - 0.5f) / 0.35f + 0.5f, 0.f, 1.f); };
                const float wx = sharp(tx - float(bx)), wy = sharp(ty - float(by));
                float share = 0, best = 0;
                for (int k = 0; k < 4; ++k) {
                    const float w = (k & 1 ? wx : 1 - wx) * (k & 2 ? wy : 1 - wy);
                    const Tile& t = tiles[size_t((by + 1 + (k >> 1)) * kRow + bx + 1 + (k & 1))];
                    if (!(t.grows >> n & 1)) continue;
                    share += w;
                    if (w > best) { best = w; p.ground = t.texture; }
                }
                if (chance >= (share - 0.5f) * 2) continue;  // none where another picture has the upper hand

                if (taken[size_t(ly / Stood::kStep) * Stood::kSide + size_t(lx / Stood::kStep)]) continue;
                const Land::Spot spot = land.at(px, py);
                if (spot.normal[2] < level || spot.z < e.lowest * kMetre || spot.z > e.highest * kMetre) continue;
                const auto inside = [&](const std::vector<Circle>& all, float metres) {
                    return std::any_of(all.begin(), all.end(), [&](const Circle& c) { return std::hypot(c.x - px, c.y - py) < metres * kMetre; });
                };
                if (inside(doors, e.clear.doors) || inside(harvest, e.clear.harvest)) continue;
                if (e.clear.paths > 0 && std::any_of(paths.begin(), paths.end(), [&](const Line& l) { return toLine(l, px, py) < e.clear.paths * kMetre; })) continue;

                p.up = {spot.normal[0] * e.followSlope, spot.normal[1] * e.followSlope, 1 - e.followSlope + spot.normal[2] * e.followSlope};
                const float l = std::sqrt(p.up[0] * p.up[0] + p.up[1] * p.up[1] + p.up[2] * p.up[2]);
                for (float& v : p.up) v /= l;
                if (e.floats) p.up = {0, 0, 1};
                p.at = {px, py, (e.floats ? kSea : spot.z) - e.sink * kMetre};
                p.shade = land.colour(px, py);
                p.yaw = turn * 6.2831853f;
                p.scale = std::lerp(e.smallest, e.largest, size);
                p.list = active[n].list;
                p.entry = active[n].number;
                while (p.model + 1u < e.models.size() && (which -= float(e.models[p.model].share)) >= 0) ++p.model;
                out.push_back(p);
            }
    }
    return out;
}

}  // namespace ash::scatter
