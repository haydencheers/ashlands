#include "ash/pack/Solid.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <set>

#include "ash/esm/WorldDatabase.h"
#include "ash/esm/WorldRecords.h"
#include "ash/nav/PathGrid.h"
#include "ash/nif/NifFile.h"
#include "ash/nif/NifScene.h"
#include "ash/pack/Glb.h"
#include "ash/pack/Pack.h"
#include "ash/vfs/FileSystem.h"

namespace ash::pack {
namespace {
using P3 = Solid::P3;
P3 vSub(const P3& a, const P3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
P3 vAdd(const P3& a, const P3& b, float s) { return {a[0] + b[0] * s, a[1] + b[1] * s, a[2] + b[2] * s}; }
float vDot(const P3& a, const P3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
P3 vCross(const P3& a, const P3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }

// Squared distance between two line pieces.
float between(const P3& p1, const P3& q1, const P3& p2, const P3& q2) {
    const P3 d1 = vSub(q1, p1), d2 = vSub(q2, p2), r = vSub(p1, p2);
    const float a = vDot(d1, d1), e = vDot(d2, d2), f = vDot(d2, r);
    float s = 0, t = 0;
    if (a > 1e-9f && e > 1e-9f) {
        const float b = vDot(d1, d2), c = vDot(d1, r), n = a * e - b * b;
        s = n > 1e-9f ? std::clamp((b * f - c * e) / n, 0.f, 1.f) : 0.f;
        t = (b * s + f) / e;
        if (t < 0) { t = 0; s = std::clamp(-c / a, 0.f, 1.f); }
        else if (t > 1) { t = 1; s = std::clamp((b - c) / a, 0.f, 1.f); }
    } else if (a > 1e-9f) s = std::clamp(-vDot(d1, r) / a, 0.f, 1.f);
    else if (e > 1e-9f) t = std::clamp(f / e, 0.f, 1.f);
    const P3 g = vSub(vAdd(p1, d1, s), vAdd(p2, d2, t));
    return vDot(g, g);
}

// Where the line from o along d (0 to 1 of its length) meets the triangle.
std::optional<float> meets(const P3& o, const P3& d, const P3& a, const P3& b, const P3& c) {
    const P3 e1 = vSub(b, a), e2 = vSub(c, a), p = vCross(d, e2);
    const float det = vDot(e1, p);
    if (std::fabs(det) < 1e-9f) return {};
    const P3 s = vSub(o, a);
    const float u = vDot(s, p) / det;
    if (u < 0 || u > 1) return {};
    const P3 q = vCross(s, e1);
    const float v = vDot(d, q) / det;
    if (v < 0 || u + v > 1) return {};
    return vDot(e2, q) / det;
}

// Squared distance from a point to a triangle's inside; nothing if it does not stand over it.
std::optional<float> over(const P3& p, const P3& a, const P3& b, const P3& c) {
    const P3 n = vCross(vSub(b, a), vSub(c, a));
    const float nn = vDot(n, n);
    if (nn < 1e-12f) return {};
    for (const auto& [x, y] : {std::pair{a, b}, {b, c}, {c, a}})
        if (vDot(vCross(vSub(y, x), vSub(p, x)), n) < 0) return {};
    const float h = vDot(vSub(p, a), n);
    return h * h / nn;
}

bool insideOf(const Solid& s, const P3& p) {
    // Three slanted lines, so that one running along an edge does not decide.
    int in = 0;
    for (const P3& d : {P3{0.31f, 0.17f, 0.93f}, P3{-0.57f, 0.71f, 0.41f}, P3{0.13f, -0.83f, -0.54f}}) {
        int hits = 0;
        for (const auto& t : s.triangles) {
            const auto h = meets(p, d, s.points[t[0]], s.points[t[1]], s.points[t[2]]);
            if (h && *h > 0) ++hits;
        }
        in += hits & 1;
    }
    return in >= 2;
}
}  // namespace

bool isClosed(const Solid& s) {
    // Vertices are split where faces meet at an edge, so they are matched by place.
    std::map<std::array<int32_t, 3>, uint32_t> places;
    std::vector<uint32_t> at;
    for (const P3& p : s.points)
        at.push_back(places.emplace(std::array<int32_t, 3>{int32_t(std::lround(p[0] * 20)), int32_t(std::lround(p[1] * 20)), int32_t(std::lround(p[2] * 20))}, uint32_t(places.size())).first->second);
    std::map<std::pair<uint32_t, uint32_t>, int> edges;
    for (const auto& t : s.triangles)
        for (int i = 0; i < 3; ++i) {
            const uint32_t a = at[t[i]], b = at[t[(i + 1) % 3]];
            if (a != b) edges[{std::min(a, b), std::max(a, b)}] += a < b ? 1 : -1;
        }
    return !edges.empty() && std::all_of(edges.begin(), edges.end(), [](const auto& e) { return e.second == 0; });
}

bool readSolid(const std::string& file, Solid& out, std::string& err) {
    out = {};
    std::ifstream in(std::filesystem::path(std::u8string(file.begin(), file.end())), std::ios::binary);
    const std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    GlbMesh g;
    if (!readGlb(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), g, err)) return false;
    for (const GlbPart& p : g.parts) {
        const uint32_t base = uint32_t(out.points.size());
        out.points.insert(out.points.end(), p.positions.begin(), p.positions.end());
        for (const auto& t : p.triangles) out.triangles.push_back({base + t[0], base + t[1], base + t[2]});
    }
    if (out.triangles.empty()) err = "the shape is empty";
    else if (out.triangles.size() > kMaxSolidTriangles) err = "the shape has " + std::to_string(out.triangles.size()) + " triangles, more than " + std::to_string(kMaxSolidTriangles);
    else if (!isClosed(out)) err = "the shape is not closed";
    else return true;
    return false;
}

bool blocks(const Solid& s, const P3& a, const P3& b, float radius, bool closed) {
    const float rr = radius * radius;
    P3 lo, hi;
    for (int i = 0; i < 3; ++i) { lo[i] = std::min(a[i], b[i]) - radius; hi[i] = std::max(a[i], b[i]) + radius; }
    for (const auto& t : s.triangles) {
        const P3 &x = s.points[t[0]], &y = s.points[t[1]], &z = s.points[t[2]];
        bool far = false;
        for (int i = 0; i < 3 && !far; ++i) far = std::max({x[i], y[i], z[i]}) < lo[i] || std::min({x[i], y[i], z[i]}) > hi[i];
        if (far) continue;
        if (between(a, b, x, y) < rr || between(a, b, y, z) < rr || between(a, b, z, x) < rr) return true;
        for (const P3& p : {a, b}) if (const auto h = over(p, x, y, z); h && *h < rr) return true;
        if (const auto h = meets(a, vSub(b, a), x, y, z); h && *h >= 0 && *h <= 1) return true;
    }
    return closed && insideOf(s, a);
}

namespace {
// A person: what is lower than a step can be stepped over.
constexpr float kThick = 22.f, kStep = 34.f, kTall = 128.f, kCell = 8192.f;

struct Placed {
    std::array<float, 9> rot;
    P3 pos;
    float scale;
    P3 local(const P3& w) const {
        const P3 p = vSub(w, pos);
        return {(rot[0] * p[0] + rot[3] * p[1] + rot[6] * p[2]) / scale, (rot[1] * p[0] + rot[4] * p[1] + rot[7] * p[2]) / scale,
                (rot[2] * p[0] + rot[5] * p[1] + rot[8] * p[2]) / scale};
    }
    bool stops(const Solid& s, const P3& feet, bool closed) const {
        P3 a = feet, b = feet;
        a[2] += kStep + kThick;
        b[2] += kTall - kThick;
        return blocks(s, local(a), local(b), kThick / scale, closed);
    }
};

struct Probe { P3 feet; int kind; };  // 0 a way, 1 an arrival, 2 a person
const char* const kWhat[] = {"blocks a way people walk", "blocks the place a door leads to", "someone stands in it"};

void ways(const nav::PathGrid& g, float x, float y, std::vector<Probe>& out) {
    const auto at = [&](size_t i) { return P3{g.points[i][0] + x, g.points[i][1] + y, g.points[i][2]}; };
    for (size_t i = 0; i < g.points.size(); ++i) {
        out.push_back({at(i), 0});
        if (i >= g.links.size()) continue;
        for (const uint32_t j : g.links[i]) {
            if (j <= i || j >= g.points.size()) continue;
            const P3 a = at(i), d = vSub(at(j), a);
            const int n = int(std::sqrt(vDot(d, d)) / 24.f);
            for (int k = 1; k < n; ++k) out.push_back({vAdd(a, d, float(k) / float(n)), 0});
        }
    }
}

// What is walked into of the original: its own collision shape, or else what is seen. Empty if it is walked through.
Solid originalShape(const vfs::FileSystem& files, const std::string& model) {
    Solid s;
    std::vector<uint8_t> bytes;
    std::string err;
    nif::NifFile f;
    nif::NifError ne;
    if (!files.read(model, bytes, err) || !f.parse(bytes.data(), bytes.size(), ne)) return s;
    const nif::CollisionHint hint = nif::collisionHint(f);
    if (hint.noCollision) return s;
    nif::ExtractOptions o;
    o.ignoreRootNodeTransform = true;
    for (const nif::MeshPart& p : nif::extractMeshes(f, o)) {
        if (p.skinned || p.collision != hint.hasCollisionRoot || (p.hidden && !p.collision)) continue;
        const uint32_t base = uint32_t(s.points.size());
        for (const auto& v : p.positions) s.points.push_back(v);
        for (const auto& t : p.triangles) s.triangles.push_back({base + t[0], base + t[1], base + t[2]});
    }
    return s;
}
}  // namespace

SolidReport checkSolids(const esm::WorldDatabase& db, const vfs::FileSystem& files, const PackSet& packs) {
    SolidReport out;
    struct Shape { Solid own, original; bool used = false; float radius = 0; };
    std::map<std::string, Shape> shapes;
    for (const Pack& p : packs.packs())
        for (const auto& [model, m] : p.meshes) {
            const Pack* from = nullptr;
            if (!m.ownCollision || shapes.count(model) || packs.mesh(model, from) != &m) continue;
            Shape& s = shapes[model];
            std::string err;
            if (files.replacedByMod(model)) out.notes.push_back(model + ": a mod replaces this model, so its shape is used");
            else if (!readSolid(m.shape, s.own, err)) out.notes.push_back(model + ": " + err + "; the original's shape is used");
            else {
                s.used = true;
                s.original = originalShape(files, model);
                for (const P3& v : s.own.points) s.radius = std::max(s.radius, std::sqrt(vDot(v, v)));
                ++out.models;
            }
        }
    // Where doors lead, by the cell they lead to.
    std::map<std::string, std::vector<Probe>> inTo;
    std::map<std::pair<int32_t, int32_t>, std::vector<Probe>> outTo;
    const auto grid = [](float v) { return int32_t(std::floor(v / kCell)); };
    const auto lower = [](std::string s) { return esm::toLowerAscii(s); };
    const auto doors = [&](const esm::MergedCell& c) {
        for (const auto& r : c.refs)
            if (r.ref.door) {
                const auto& d = *r.ref.door;
                (d.cell.empty() ? outTo[{grid(d.pos[0]), grid(d.pos[1])}] : inTo[lower(d.cell)]).push_back({d.pos, 1});
            }
    };
    for (const auto& [k, c] : db.interiors()) doors(c);
    for (const auto& [k, c] : db.exteriors()) doors(c);

    const auto look = [&](const esm::MergedCell& c, const std::string& name, std::vector<Probe> probes) {
        std::vector<std::pair<const std::string*, const esm::CellRef*>> here;
        for (const auto& r : c.refs) {
            const esm::BaseObject* b = db.findBase(r.ref.baseId);
            if (!b || b->model.empty()) continue;
            if (b->type == esm::BaseType::Npc || b->type == esm::BaseType::Creature) continue;
            const auto s = shapes.find(vfs::FileSystem::normalize("meshes/" + b->model));
            if (s != shapes.end() && s->second.used) here.push_back({&s->first, &r.ref});
        }
        for (const auto& [model, ref] : here) {
            const Shape& s = shapes[*model];
            const Placed at{esm::refRotationMatrix(ref->rot), ref->pos, ref->scale};
            ++out.placements;
            bool told[3] = {};
            for (const Probe& p : probes) {
                const P3 d = vSub(p.feet, ref->pos);
                const float reach = s.radius * ref->scale + kTall + kThick;
                if (told[p.kind] || vDot(d, d) > reach * reach) continue;
                ++out.tried;
                if (!at.stops(s.own, p.feet, true) || at.stops(s.original, p.feet, false)) continue;
                told[p.kind] = true;
                out.findings.push_back({p.kind != 2, *model, name, kWhat[p.kind], p.feet});
            }
        }
    };
    const auto people = [&](const esm::MergedCell& c, std::vector<Probe>& to) {
        for (const auto& r : c.refs)
            if (const esm::BaseObject* b = db.findBase(r.ref.baseId); b && (b->type == esm::BaseType::Npc || b->type == esm::BaseType::Creature || b->type == esm::BaseType::LeveledCreature))
                to.push_back({r.ref.pos, 2});
    };
    for (const auto& [k, c] : db.interiors()) {
        std::vector<Probe> probes;
        if (const auto* g = db.findPathGrid(c.header.name)) ways(*g, 0, 0, probes);
        if (const auto a = inTo.find(lower(c.header.name)); a != inTo.end()) probes.insert(probes.end(), a->second.begin(), a->second.end());
        people(c, probes);
        look(c, c.header.name, std::move(probes));
    }
    for (const auto& [k, c] : db.exteriors()) {
        std::vector<Probe> probes;
        for (int32_t x = k.first - 1; x <= k.first + 1; ++x)
            for (int32_t y = k.second - 1; y <= k.second + 1; ++y) {
                if (const auto* g = db.findPathGrid(x, y)) ways(*g, float(x) * kCell, float(y) * kCell, probes);
                if (const auto a = outTo.find({x, y}); a != outTo.end()) probes.insert(probes.end(), a->second.begin(), a->second.end());
                if (const auto* n = db.findExterior(x, y)) people(*n, probes);
            }
        look(c, std::to_string(k.first) + "," + std::to_string(k.second), std::move(probes));
    }
    return out;
}

}  // namespace ash::pack
