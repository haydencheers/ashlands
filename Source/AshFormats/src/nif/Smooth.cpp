#include "ash/nif/Smooth.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <numeric>
#include <unordered_map>

namespace ash::nif {

namespace {

struct V {
    float x = 0, y = 0, z = 0;
    V operator+(V o) const { return {x + o.x, y + o.y, z + o.z}; }
    V operator-(V o) const { return {x - o.x, y - o.y, z - o.z}; }
    V operator*(float s) const { return {x * s, y * s, z * s}; }
};
float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float length(V a) { return std::sqrt(dot(a, a)); }
V unit(V a) { const float l = length(a); return l > 1e-12f ? a * (1.f / l) : V{}; }
V of(const Vec3& a) { return {a[0], a[1], a[2]}; }

constexpr float kDegrees = 3.14159265f / 180.f;
constexpr int kParts = 4;  // an edge is cut into at most this many

struct Face {
    uint32_t part = 0;
    std::array<uint16_t, 3> index{};
    std::array<int, 3> at{};  // welded corners
    std::array<int, 3> edge{};  // edge k runs from corner k to the next
    V normal;                 // its length is twice the area
};

struct Edge {
    int a = 0, b = 0;  // welded corners, a < b
    std::array<int, 2> face{-1, -1};
    int count = 0;
    bool twice = false;  // both faces run along it the same way: back to back, not side by side
    bool smooth = false, hard = false;
    V nearA, nearB;  // the curve's inner points
    int level = 0;   // how often it is halved: 0, 1 or 2
};

int find(std::vector<int>& of, int i) {
    while (of[size_t(i)] != i) i = of[size_t(i)] = of[size_t(of[size_t(i)])];
    return i;
}

V along(V a, V na, V nb, V b, float t) {
    const float s = 1 - t;
    return a * (s * s * s) + na * (3 * s * s * t) + nb * (3 * s * t * t) + b * (t * t * t);
}

// A see-through skin drawn close about a body, face for face: the glow of a kwama egg. It is rounded as the body is, or the body comes out through it.
bool isSkin(const MeshPart& skin, const std::vector<MeshPart>& parts) {
    const auto box = [](const MeshPart& p) {
        std::array<float, 6> b{1e9f, 1e9f, 1e9f, 1e9f, 1e9f, 1e9f};  // the least, and the greatest with its sign turned
        for (const Vec3& v : p.positions)
            for (size_t k = 0; k < 3; ++k) { b[k] = std::min(b[k], v[k]); b[k + 3] = std::min(b[k + 3], -v[k]); }
        return b;
    };
    if (skin.triangles.size() < 12) return false;
    const auto own = box(skin);
    for (const MeshPart& p : parts) {
        if (p.material.hasAlphaProperty || p.triangles.size() != skin.triangles.size()) continue;
        const auto body = box(p);
        bool close = true;
        for (size_t k = 0; k < 6; ++k) close = close && std::abs(own[k] - body[k]) < 1.5f;
        if (close) return true;
    }
    return false;
}

}  // namespace

bool smoothModel(std::vector<MeshPart>& parts, const SmoothOptions& options) {
    // Corners in the same place are one corner, whichever shape or side of an edge they belong to.
    std::vector<V> corner;
    std::vector<Face> faces;
    {
        std::unordered_map<uint64_t, int> welded;
        const auto weld = [&](const Vec3& p) {
            uint64_t key = 1469598103934665603ull;
            for (int i = 0; i < 3; ++i) key = (key ^ uint64_t(uint32_t(int32_t(std::lround(p[size_t(i)] * 32.f))))) * 1099511628211ull;
            const auto [it, fresh] = welded.emplace(key, int(corner.size()));
            if (fresh) corner.push_back(of(p));
            return it->second;
        };
        for (uint32_t part = 0; part < parts.size(); ++part) {
            const MeshPart& p = parts[part];
            if (p.material.hasAlphaProperty && !isSkin(p, parts)) continue;  // leaves, webs, glass: cards, not bodies
            for (const auto& t : p.triangles) {
                if (t[0] >= p.positions.size() || t[1] >= p.positions.size() || t[2] >= p.positions.size()) continue;
                Face f;
                f.part = part;
                f.index = {t[0], t[1], t[2]};
                for (size_t k = 0; k < 3; ++k) f.at[k] = weld(p.positions[t[k]]);
                if (f.at[0] == f.at[1] || f.at[1] == f.at[2] || f.at[0] == f.at[2]) continue;
                f.normal = cross(corner[size_t(f.at[1])] - corner[size_t(f.at[0])], corner[size_t(f.at[2])] - corner[size_t(f.at[0])]);
                if (length(f.normal) < 1e-6f) return false;  // a sliver would tear
                faces.push_back(f);
            }
        }
    }
    if (faces.empty()) return false;

    std::vector<Edge> edges;
    std::vector<int> group(faces.size() * 3);  // corners of faces joined over smooth edges
    std::iota(group.begin(), group.end(), 0);
    {
        std::map<std::pair<int, int>, int> known;
        std::vector<bool> forward;
        for (size_t i = 0; i < faces.size(); ++i)
            for (size_t k = 0; k < 3; ++k) {
                const int a = faces[i].at[k], b = faces[i].at[(k + 1) % 3];
                const auto [it, fresh] = known.emplace(std::minmax(a, b), int(edges.size()));
                if (fresh) {
                    Edge e;
                    e.a = std::min(a, b);
                    e.b = std::max(a, b);
                    edges.push_back(e);
                    forward.push_back(a < b);
                }
                Edge& e = edges[size_t(it->second)];
                if (e.count == 1) e.twice = forward[size_t(it->second)] == (a < b);
                if (e.count < 2) e.face[size_t(e.count)] = int(i);
                ++e.count;
                faces[i].edge[k] = it->second;
            }
    }
    const auto cornerOf = [&](const Face& f, int at) { return size_t(f.at[0] == at ? 0 : f.at[1] == at ? 1 : 2); };
    const float hard = std::cos(options.hardAngle * kDegrees), split = std::cos(20.f * kDegrees);
    for (Edge& e : edges) {
        if (e.count != 2 || e.twice) continue;  // a border, or more than two meet: stays straight
        const Face &f = faces[size_t(e.face[0])], &g = faces[size_t(e.face[1])];
        e.hard = dot(unit(f.normal), unit(g.normal)) < hard;
        // Shaded as an edge by whoever made it.
        const auto &nf = parts[f.part].normals, &ng = parts[g.part].normals;
        for (const int at : {e.a, e.b}) {
            const size_t i = f.index[cornerOf(f, at)], j = g.index[cornerOf(g, at)];
            if (i < nf.size() && j < ng.size() && dot(unit(of(nf[i])), unit(of(ng[j]))) < split) e.hard = true;
        }
        e.smooth = !e.hard;
        if (e.smooth)
            for (const int at : {e.a, e.b})
                group[size_t(find(group, e.face[0] * 3 + int(cornerOf(f, at))))] = find(group, e.face[1] * 3 + int(cornerOf(g, at)));
    }
    std::vector<V> normal(group.size());  // the surface's own, by group
    for (size_t i = 0; i < faces.size(); ++i)
        for (size_t k = 0; k < 3; ++k) {
            V& n = normal[size_t(find(group, int(i * 3 + k)))];
            const V p = corner[size_t(faces[i].at[k])];
            const V u = unit(corner[size_t(faces[i].at[(k + 1) % 3])] - p), w = unit(corner[size_t(faces[i].at[(k + 2) % 3])] - p);
            n = n + faces[i].normal * std::acos(std::clamp(dot(u, w), -1.f, 1.f));  // large faces count for more, and stay flat
        }
    for (V& n : normal) n = unit(n);

    // Which edges belong to something round: a line of pieces of much the same length that turns the same way at each
    // corner, by no more than a round thing drawn with few corners would, and far enough altogether. The surface along
    // it must be shaded as one: an eight-sided tower with hard corners is meant to have them.
    std::vector<std::vector<int>> meeting(corner.size());
    for (size_t i = 0; i < edges.size(); ++i) { meeting[size_t(edges[i].a)].push_back(int(i)); meeting[size_t(edges[i].b)].push_back(int(i)); }
    const auto lengthOf = [&](int e) { return length(corner[size_t(edges[size_t(e)].b)] - corner[size_t(edges[size_t(e)].a)]); };
    const auto shaded = [&](int e, int f, int through, float turn) {
        // The two edges' faces on one side: bent against each other, yet lit as one surface where they meet.
        for (const int i : edges[size_t(e)].face)
            for (const int j : edges[size_t(f)].face) {
                const Face &p = faces[size_t(i)], &q = faces[size_t(j)];
                if (i == j || p.part != q.part || dot(unit(p.normal), unit(q.normal)) > std::cos(turn * 0.5f)) continue;
                const auto& n = parts[p.part].normals;
                const size_t u = p.index[cornerOf(p, through)], v = q.index[cornerOf(q, through)];
                if (u < n.size() && v < n.size() && dot(unit(of(n[u])), unit(of(n[v]))) > split) return true;
            }
        return false;
    };
    struct Turn { int next = -1; float angle = 0; V axis; };
    const auto turnAt = [&](int e, int through) {
        const Edge& from = edges[size_t(e)];
        const V in = unit(corner[size_t(through)] - corner[size_t(from.a == through ? from.b : from.a)]);
        Turn best;
        float straightest = std::cos(options.roundLine * kDegrees);
        for (const int f : meeting[size_t(through)]) {
            const Edge& to = edges[size_t(f)];
            if (f == e || to.count != 2 || to.twice || (from.hard && !to.hard)) continue;
            const V out = unit(corner[size_t(to.a == through ? to.b : to.a)] - corner[size_t(through)]);
            if (const float d = dot(in, out); d > straightest) { straightest = d; best.next = f; best.axis = unit(cross(in, out)); }
        }
        if (best.next < 0) return best;
        best.angle = std::acos(std::clamp(straightest, -1.f, 1.f));
        if (best.angle < options.leastTurn * kDegrees || !shaded(e, best.next, through, best.angle)) best.next = -1;
        return best;
    };
    struct Round { bool is = false; V aimA, aimB; };  // directions along the curve at both ends, from a to b
    std::vector<Round> round(edges.size());
    for (size_t i = 0; i < edges.size(); ++i) {
        const Edge& e = edges[i];
        if (e.count != 2 || e.twice) continue;
        const float len = lengthOf(int(i));
        const V dir = unit(corner[size_t(e.b)] - corner[size_t(e.a)]);
        float total = 0;
        int turns = 0;
        V axis;
        std::array<V, 2> aim{};
        for (const int side : {0, 1}) {
            int here = int(i), through = side ? e.b : e.a;
            float before = 0;
            for (int step = 0; step < 12; ++step) {
                const Turn t = turnAt(here, through);
                if (t.next < 0 || t.next == int(i)) break;
                const V way = side ? t.axis : t.axis * -1.f;  // as if always walked from a to b
                if (turns > 0 && dot(way, axis) < 0.75f) break;
                if (before > 0 && (t.angle > before * 1.8f || t.angle < before / 1.8f)) break;
                before = t.angle;
                axis = turns ? unit(axis + way) : way;
                total += t.angle;
                ++turns;
                const float next = lengthOf(t.next), mine = lengthOf(here);
                if (next > mine * 2.2f || mine > next * 2.2f) {
                    if (step == 0 && len > next * 2.2f) turns = -100;  // the long straight piece beside a round corner
                    break;
                }
                const Edge& n = edges[size_t(t.next)];
                const int far = n.a == through ? n.b : n.a;
                if (step == 0) {
                    const V on = unit(corner[size_t(far)] - corner[size_t(through)]) * (side ? 1.f : -1.f);
                    aim[size_t(side)] = unit(dir * next + on * len);  // as on a circle through the three
                }
                here = t.next;
                through = far;
            }
        }
        if (turns < options.leastTurns || total < options.leastArc * kDegrees) continue;
        // An end where the round part stops: bent as much as the other end is.
        const auto mirrored = [&](V v) { return dir * (2 * dot(v, dir)) - v; };
        const bool a = length(aim[0]) > 0.5f, b = length(aim[1]) > 0.5f;
        if (!a && !b) continue;
        round[i] = {true, a ? aim[0] : mirrored(aim[1]), b ? aim[1] : mirrored(aim[0])};
    }

    bool any = false;
    const auto offLine = [&](const Edge& e) {
        const V a = corner[size_t(e.a)], b = corner[size_t(e.b)];
        float off = 0;
        for (const float t : {0.25f, 0.5f, 0.75f}) off = std::max(off, length(along(a, e.nearA, e.nearB, b, t) - (a + (b - a) * t)));
        return off;
    };
    std::vector<float> bent(edges.size());
    const auto bend = [&](size_t i, float most) {
        Edge& e = edges[i];
        const V a = corner[size_t(e.a)], b = corner[size_t(e.b)], ab = b - a, thirdA = a + ab * (1.f / 3), thirdB = b - ab * (1.f / 3);
        const float len = length(ab);
        // Not so far that a narrow face beside it would fold.
        for (const int f : e.face) most = std::min(most, 0.3f * length(faces[size_t(f)].normal) / len);
        float off = offLine(e);
        if (off > most) {
            const float s = most / off;
            e.nearA = thirdA * (1 - s) + e.nearA * s;
            e.nearB = thirdB * (1 - s) + e.nearB * s;
            off = most;
        }
        e.level = off < std::max(0.12f, 0.006f * len) ? 0 : off > 0.055f * len && off > 0.6f ? 2 : 1;
        if (!e.level) { e.nearA = thirdA; e.nearB = thirdB; return; }
        bent[i] = off;
        any = true;
    };
    for (size_t i = 0; i < edges.size(); ++i) {
        Edge& e = edges[i];
        const V a = corner[size_t(e.a)], b = corner[size_t(e.b)], ab = b - a;
        e.nearA = a + ab * (1.f / 3);
        e.nearB = b - ab * (1.f / 3);
        if (!round[i].is) continue;
        e.nearA = a + round[i].aimA * (length(ab) / 3);
        e.nearB = b - round[i].aimB * (length(ab) / 3);
        bend(i, options.furthest * length(ab));
    }
    if (!any) return false;
    // The line that cuts a four-sided piece of something round in two follows the surface between the round edges.
    const std::vector<float> first = bent;
    for (size_t i = 0; i < edges.size(); ++i) {
        Edge& e = edges[i];
        if (round[i].is || !e.smooth) continue;
        float most = 1e9f;
        for (const int f : e.face) {
            float side = 0;
            for (const int k : faces[size_t(f)].edge) side = std::max(side, first[size_t(k)]);
            most = std::min(most, side);
        }
        if (most <= 0.f) continue;
        const Face& f = faces[size_t(e.face[0])];
        const V na = normal[size_t(find(group, e.face[0] * 3 + int(cornerOf(f, e.a))))], nb = normal[size_t(find(group, e.face[0] * 3 + int(cornerOf(f, e.b))))];
        const V ab = corner[size_t(e.b)] - corner[size_t(e.a)];
        e.nearA = e.nearA - na * (dot(ab, na) / 3);
        e.nearB = e.nearB + nb * (dot(ab, nb) / 3);
        bend(i, most);
    }

    std::vector<MeshPart> made = parts;
    std::vector<bool> touched(parts.size());
    for (const Face& f : faces)
        if (!touched[f.part]) touched[f.part] = true, made[f.part].triangles.clear();
    std::vector<std::map<std::array<int, 3>, uint32_t>> onEdge(parts.size());  // new corners of a part on its edges: from, to, how far
    using Bary = std::array<int, 3>;  // of kParts
    struct Piece { std::array<Bary, 3> at; std::array<int, 3> level; };
    for (const Face& f : faces) {
        MeshPart& out = made[f.part];
        const MeshPart& in = parts[f.part];
        const std::array<V, 3> p{corner[size_t(f.at[0])], corner[size_t(f.at[1])], corner[size_t(f.at[2])]};
        std::array<std::array<V, 2>, 3> inner;  // of edge k, from corner k on
        V sum;
        for (size_t k = 0; k < 3; ++k) {
            const Edge& e = edges[size_t(f.edge[k])];
            inner[k] = f.at[k] == e.a ? std::array<V, 2>{e.nearA, e.nearB} : std::array<V, 2>{e.nearB, e.nearA};
            sum = sum + inner[k][0] + inner[k][1];
        }
        const V mid = sum * (1.f / 6), centre = mid + (mid - (p[0] + p[1] + p[2]) * (1.f / 3)) * 0.5f;
        std::map<Bary, uint32_t> own;
        const auto place = [&](const Bary& b) -> uint32_t {
            for (size_t k = 0; k < 3; ++k)
                if (b[k] == kParts) return f.index[k];
            int side = -1;  // the edge it lies on
            for (int k = 0; k < 3; ++k)
                if (b[size_t((k + 2) % 3)] == 0) side = k;
            std::array<int, 3> key{};
            if (side >= 0) {
                const int i = f.index[size_t(side)], j = f.index[size_t((side + 1) % 3)], far = b[size_t((side + 1) % 3)];
                key = i < j ? std::array<int, 3>{i, j, far} : std::array<int, 3>{j, i, kParts - far};
                if (const auto it = onEdge[f.part].find(key); it != onEdge[f.part].end()) return it->second;
            } else if (const auto it = own.find(b); it != own.end()) return it->second;

            const std::array<float, 3> w{float(b[0]) / kParts, float(b[1]) / kParts, float(b[2]) / kParts};
            V at;
            if (side >= 0) {
                // Always from the same end, so both faces get exactly the same place.
                const Edge& e = edges[size_t(f.edge[size_t(side)])];
                const bool same = f.at[size_t(side)] == e.a;
                const float t = float(same ? b[size_t((side + 1) % 3)] : b[size_t(side)]) / kParts;
                at = along(corner[size_t(e.a)], e.nearA, e.nearB, corner[size_t(e.b)], t);
            } else {
                at = p[0] * (w[0] * w[0] * w[0]) + p[1] * (w[1] * w[1] * w[1]) + p[2] * (w[2] * w[2] * w[2]) + centre * (6 * w[0] * w[1] * w[2]);
                for (size_t k = 0; k < 3; ++k) {
                    const float s = w[k], t = w[(k + 1) % 3];
                    at = at + inner[k][0] * (3 * s * s * t) + inner[k][1] * (3 * s * t * t);
                }
            }
            const uint32_t made_ = uint32_t(out.positions.size());
            const auto blend = [&](auto& list, const auto& from) {
                if (from.size() != in.positions.size()) return;
                auto v = from[f.index[0]];
                for (size_t c = 0; c < v.size(); ++c) v[c] = decltype(+v[c])(from[f.index[0]][c] * w[0] + from[f.index[1]][c] * w[1] + from[f.index[2]][c] * w[2]);
                list.push_back(v);
            };
            out.positions.push_back({at.x, at.y, at.z});
            blend(out.normals, in.normals);
            if (out.normals.size() == out.positions.size()) {
                const V n = unit(of(out.normals.back()));
                out.normals.back() = {n.x, n.y, n.z};
            }
            blend(out.colors, in.colors);
            for (size_t u = 0; u < out.uvSets.size(); ++u) blend(out.uvSets[u], in.uvSets[u]);
            (side >= 0 ? onEdge[f.part][key] : own[b]) = made_;
            return made_;
        };
        std::vector<Piece> todo{{{Bary{kParts, 0, 0}, Bary{0, kParts, 0}, Bary{0, 0, kParts}},
                                 {edges[size_t(f.edge[0])].level, edges[size_t(f.edge[1])].level, edges[size_t(f.edge[2])].level}}};
        while (!todo.empty()) {
            const Piece piece = todo.back();
            todo.pop_back();
            const auto& [at, level] = piece;
            const int deepest = std::max({level[0], level[1], level[2]});
            if (deepest == 0) {
                std::array<uint32_t, 3> t{place(at[0]), place(at[1]), place(at[2])};
                if (out.positions.size() > 65535) return false;
                out.triangles.push_back({uint16_t(t[0]), uint16_t(t[1]), uint16_t(t[2])});
                continue;
            }
            std::array<Bary, 3> half;
            for (size_t k = 0; k < 3; ++k)
                for (size_t c = 0; c < 3; ++c) half[k][c] = (at[k][c] + at[(k + 1) % 3][c]) / 2;
            const int in_ = deepest - 1;  // the edges this makes inside
            const int cut = (level[0] > 0) + (level[1] > 0) + (level[2] > 0);
            if (cut == 3) {
                for (size_t k = 0; k < 3; ++k) todo.push_back({{at[k], half[k], half[(k + 2) % 3]}, {level[k] - 1, in_, level[(k + 2) % 3] - 1}});
                todo.push_back({{half[0], half[1], half[2]}, {in_, in_, in_}});
            } else if (cut == 1) {
                const size_t k = level[0] > 0 ? 0 : level[1] > 0 ? 1 : 2, n = (k + 1) % 3, o = (k + 2) % 3;
                todo.push_back({{at[k], half[k], at[o]}, {level[k] - 1, in_, level[o]}});
                todo.push_back({{half[k], at[n], at[o]}, {level[k] - 1, level[n], in_}});
            } else {
                // Two cut: k is the edge that is not.
                const size_t k = level[0] == 0 ? 0 : level[1] == 0 ? 1 : 2, n = (k + 1) % 3, o = (k + 2) % 3;
                todo.push_back({{half[n], at[o], half[o]}, {level[n] - 1, level[o] - 1, in_}});
                todo.push_back({{at[k], at[n], half[n]}, {0, level[n] - 1, in_}});
                todo.push_back({{at[k], half[n], half[o]}, {in_, in_, level[o] - 1}});
            }
        }
    }
    parts = std::move(made);
    return true;
}

}  // namespace ash::nif
