#include "ash/nif/Flesh.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <unordered_map>

namespace ash::nif {

namespace {

using Place = std::array<int32_t, 3>;
struct PlaceHash { size_t operator()(const Place& k) const { return size_t(uint32_t(k[0]) * 73856093u ^ uint32_t(k[1]) * 19349663u ^ uint32_t(k[2]) * 83492791u); } };
Place keyOf(const Vec3& p) { return {int32_t(std::lround(p[0] * 32)), int32_t(std::lround(p[1] * 32)), int32_t(std::lround(p[2] * 32))}; }
Vec3 add(const Vec3& a, const Vec3& b, float s = 1) { return {a[0] + b[0] * s, a[1] + b[1] * s, a[2] + b[2] * s}; }
float dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 unit(Vec3 v) { const float l = std::sqrt(dot(v, v)); if (l > 1e-9f) for (float& x : v) x /= l; return v; }

struct Side { uint32_t part; uint16_t a, b; };  // the corners of one piece at the edge's lower and upper place
struct Edge { std::array<Side, 4> side{}; int many = 0; Vec3 middle{}, light{}; bool round = false; };
// Two places by their numbers as one.
uint64_t pairOf(uint32_t a, uint32_t b) { return a < b ? (uint64_t(a) << 32) | b : (uint64_t(b) << 32) | a; }

bool isHeld(const SkinnedModel& m, int b) {
    for (; b >= 0; b = m.bones[size_t(b)].parent) {
        std::string n = m.bones[size_t(b)].name;
        for (char& c : n) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (n.find("weapon") != std::string::npos || n.find("shield") != std::string::npos) return true;
    }
    return false;
}

}  // namespace

bool roundFlesh(SkinnedModel& m, const FleshOptions& o) {
    std::vector<char> does(m.parts.size());
    size_t many = 0;
    for (size_t i = 0; i < m.parts.size(); ++i) {
        const ModelPart& p = m.parts[i];
        const MeshPart& s = p.mesh;
        does[i] = !s.triangles.empty() && s.normals.size() == s.positions.size() && p.weights.size() == s.positions.size() &&
                  s.positions.size() + s.triangles.size() * 3 < 65000 && !p.weights[0].empty() && !isHeld(m, p.weights[0][0].first);
        many += does[i];
    }
    if (!many) return false;

    // Places by number; edges by the two at their ends.
    size_t corners = 0, triangles = 0;
    for (const ModelPart& p : m.parts) { corners += p.mesh.positions.size(); triangles += p.mesh.triangles.size(); }
    std::unordered_map<Place, uint32_t, PlaceHash> places;
    places.reserve(corners);
    std::unordered_map<uint64_t, uint32_t> known;
    known.reserve(triangles * 2);
    std::vector<Edge> edges;
    edges.reserve(triangles * 2);
    std::vector<std::vector<uint32_t>> at(m.parts.size());
    for (size_t i = 0; i < m.parts.size(); ++i) {
        const MeshPart& s = m.parts[i].mesh;
        at[i].reserve(s.positions.size());
        for (const Vec3& p : s.positions) at[i].push_back(places.emplace(keyOf(p), uint32_t(places.size())).first->second);
        for (const auto& t : s.triangles)
            for (size_t e = 0; e < 3; ++e) {
                const uint16_t a = t[e], b = t[(e + 1) % 3];
                if (a >= at[i].size() || b >= at[i].size() || at[i][a] == at[i][b]) continue;
                const bool up = at[i][a] < at[i][b];
                const auto [it, fresh] = known.emplace(pairOf(at[i][a], at[i][b]), uint32_t(edges.size()));
                if (fresh) edges.emplace_back();
                Edge& to = edges[it->second];
                if (to.many < 4) to.side[size_t(to.many)] = {uint32_t(i), up ? a : b, up ? b : a};
                ++to.many;
            }
    }
    const float sharp = std::cos(o.sharp * 3.14159265f / 180.f);
    for (Edge& e : edges) {
        const MeshPart& first = m.parts[e.side[0].part].mesh;
        const Vec3 a = first.positions[e.side[0].a], b = first.positions[e.side[0].b];
        const auto sides = e.side.begin(), last = sides + std::min(e.many, 4);
        e.middle = add(a, b);
        for (float& v : e.middle) v *= 0.5f;
        // One surface round the edge: lit alike on all its sides at both ends, or just the other way (the lining of a skirt). A piece that is left as it is keeps
        // it straight.
        if (e.many > 4 || std::any_of(sides, last, [&](const Side& s) { return !does[s.part]; })) continue;
        Vec3 na{}, nb{};
        bool one = true;
        for (auto it = sides; it != last; ++it) {
            const Side& s = *it;
            const auto& n = m.parts[s.part].mesh.normals;
            const float u = dot(unit(n[s.a]), unit(first.normals[e.side[0].a])), v = dot(unit(n[s.b]), unit(first.normals[e.side[0].b]));
            const float turned = u < 0 && v < 0 ? -1.f : 1.f;
            // (Two pieces that meet were lit each by itself.)
            one = one && std::min(u * turned, v * turned) > (s.part == e.side[0].part || turned < 0 ? sharp : 0.2f);
            na = add(na, unit(n[s.a]), turned);
            nb = add(nb, unit(n[s.b]), turned);
        }
        if (!one) continue;
        na = unit(na);
        nb = unit(nb);
        const Vec3 ab = add(b, a, -1);
        const float length = std::sqrt(dot(ab, ab));
        // (The middle of the cubic edge: a and b each pull it to their own level.)
        Vec3 off{};
        off = add(off, na, -dot(ab, na) / 8);
        off = add(off, nb, dot(ab, nb) / 8);
        if (const float far = std::sqrt(dot(off, off)); far > o.most * length) for (float& v : off) v *= o.most * length / far;
        e.middle = add(e.middle, off);
        e.light = add(na, nb);
        e.light = add(e.light, ab, -1.5f * dot(ab, e.light) / (length * length) * 0.5f);
        e.light = unit(e.light);
        e.round = true;
    }

    for (size_t i = 0; i < m.parts.size(); ++i) {
        if (!does[i]) continue;
        ModelPart& p = m.parts[i];
        MeshPart& s = p.mesh;
        const size_t before = s.positions.size();
        std::unordered_map<uint64_t, uint16_t> half;
        half.reserve(s.triangles.size() * 2);
        for (auto* list : {&s.positions, &s.normals}) list->reserve(before + s.triangles.size() * 2);
        p.weights.reserve(before + s.triangles.size() * 2);
        const auto middle = [&](uint16_t a, uint16_t b) -> uint16_t {
            const auto [it, fresh] = half.emplace(pairOf(a, b), uint16_t(s.positions.size()));
            if (!fresh) return it->second;
            const auto found = at[i][a] == at[i][b] ? known.end() : known.find(pairOf(at[i][a], at[i][b]));
            const Edge* e = found == known.end() ? nullptr : &edges[found->second];
            const auto mean = [&](auto& list) {
                if (list.size() != s.positions.size()) return;
                auto v = list[a];
                for (size_t c = 0; c < v.size(); ++c) v[c] = (list[a][c] + list[b][c]) / 2;
                list.push_back(v);
            };
            mean(s.colors);
            for (auto& uv : s.uvSets) mean(uv);
            for (auto* f : {&s.talk, &s.blink}) { mean(f->moves); mean(f->normals); }
            for (auto& f : s.bends) mean(f.moves);
            if (s.tangents.size() == s.positions.size()) { mean(s.tangents); const Vec3 t = unit({s.tangents.back()[0], s.tangents.back()[1], s.tangents.back()[2]}); s.tangents.back() = {t[0], t[1], t[2], s.tangents[a][3]}; }
            const Vec3 plain = unit(add(unit(s.normals[a]), unit(s.normals[b])));
            s.normals.push_back(!e || !e->round ? plain : dot(e->light, plain) < 0 ? Vec3{-e->light[0], -e->light[1], -e->light[2]} : e->light);
            s.positions.push_back(e ? e->middle : s.positions[a]);
            VertexWeights w = p.weights[a];
            for (auto& [bone, x] : w) x /= 2;
            for (const auto& [bone, x] : p.weights[b]) {
                const auto had = std::find_if(w.begin(), w.end(), [bone = bone](const auto& h) { return h.first == bone; });
                if (had != w.end()) had->second += x / 2; else w.push_back({bone, x / 2});
            }
            p.weights.push_back(std::move(w));
            return it->second;
        };
        // (mean() looks at how many places there are: they are added last but for the weights.)
        auto old = std::move(s.triangles);
        s.triangles.clear();
        s.triangles.reserve(old.size() * 4);
        for (const auto& t : old) {
            if (t[0] >= before || t[1] >= before || t[2] >= before) continue;
            const uint16_t x = middle(t[0], t[1]), y = middle(t[1], t[2]), z = middle(t[2], t[0]);
            s.triangles.push_back({t[0], x, z});
            s.triangles.push_back({x, t[1], y});
            s.triangles.push_back({z, y, t[2]});
            s.triangles.push_back({x, y, z});
        }
    }
    return true;
}

}  // namespace ash::nif
