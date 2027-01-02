#include "ash/nif/Relief.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <unordered_map>

namespace ash::nif {

namespace {

using Place = std::array<int32_t, 3>;
struct PlaceHash { size_t operator()(const Place& k) const { return size_t(uint32_t(k[0]) * 73856093u ^ uint32_t(k[1]) * 19349663u ^ uint32_t(k[2]) * 83492791u); } };
Place keyOf(const Vec3& p) { return {int32_t(std::lround(p[0] * 50)), int32_t(std::lround(p[1] * 50)), int32_t(std::lround(p[2] * 50))}; }

Vec3 sub(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec3 cross(const Vec3& a, const Vec3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
float dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 unit(Vec3 v) { const float l = std::sqrt(dot(v, v)); if (l > 1e-9f) for (float& x : v) x /= l; return v; }

// A surface while it is cut: as many corners as it needs.
struct Cut {
    std::vector<Vec3> at, normal;
    std::vector<Vec2> uv;
    std::vector<Vec4> colour;
    std::vector<std::array<uint32_t, 3>> tri;
};

void divide(Cut& c, float edge) {
    for (int round = 0; round < 12; ++round) {
        std::map<std::pair<uint32_t, uint32_t>, uint32_t> half;
        const auto middle = [&](uint32_t a, uint32_t b) -> int64_t {
            const Vec3 d = sub(c.at[a], c.at[b]);
            if (dot(d, d) <= edge * edge) return -1;
            const auto k = std::minmax(a, b);
            const auto it = half.find(k);
            if (it != half.end()) return it->second;
            const uint32_t n = uint32_t(c.at.size());
            Vec3 p, m;
            for (size_t i = 0; i < 3; ++i) { p[i] = (c.at[a][i] + c.at[b][i]) / 2; m[i] = c.normal[a][i] + c.normal[b][i]; }
            const Vec2 t = {(c.uv[a][0] + c.uv[b][0]) / 2, (c.uv[a][1] + c.uv[b][1]) / 2};
            Vec4 k4 = {1, 1, 1, 1};
            if (!c.colour.empty()) for (size_t i = 0; i < 4; ++i) k4[i] = (c.colour[a][i] + c.colour[b][i]) / 2;
            c.at.push_back(p); c.normal.push_back(unit(m)); c.uv.push_back(t);
            if (!c.colour.empty()) c.colour.push_back(k4);
            half.emplace(k, n);
            return n;
        };
        std::vector<std::array<uint32_t, 3>> next;
        next.reserve(c.tri.size() * 2);
        bool any = false;
        for (const auto& t : c.tri) {
            int64_t m[3];
            int n = 0;
            for (int i = 0; i < 3; ++i) { m[i] = middle(t[size_t(i)], t[size_t((i + 1) % 3)]); n += m[i] >= 0; }
            if (!n) { next.push_back(t); continue; }
            any = true;
            if (n == 3) {
                const uint32_t a = uint32_t(m[0]), b = uint32_t(m[1]), d = uint32_t(m[2]);
                next.push_back({t[0], a, d}); next.push_back({a, t[1], b}); next.push_back({d, b, t[2]}); next.push_back({a, b, d});
                continue;
            }
            int s = 0;  // turned so that the edge cut (or, of two, the one not cut) comes first
            while (n == 1 ? m[s] < 0 : m[s] >= 0) ++s;
            const uint32_t A = t[size_t(s)], B = t[size_t((s + 1) % 3)], C = t[size_t((s + 2) % 3)];
            if (n == 1) { const uint32_t h = uint32_t(m[s]); next.push_back({A, h, C}); next.push_back({h, B, C}); }
            else {
                const uint32_t h = uint32_t(m[(s + 1) % 3]), g = uint32_t(m[(s + 2) % 3]);
                next.push_back({h, C, g});
                const Vec3 x = sub(c.at[A], c.at[h]), y = sub(c.at[B], c.at[g]);
                if (dot(x, x) <= dot(y, y)) { next.push_back({A, B, h}); next.push_back({A, h, g}); } else { next.push_back({A, B, g}); next.push_back({B, h, g}); }
            }
        }
        c.tri = std::move(next);
        if (!any) break;
    }
}

float look(const HeightPicture& p, float u, float v) {
    const float x = (u - std::floor(u)) * float(p.width) - 0.5f, y = (v - std::floor(v)) * float(p.height) - 0.5f;
    const int i = int(std::floor(x)), j = int(std::floor(y)), w = int(p.width), h = int(p.height);
    const float a = x - float(i), b = y - float(j);
    const auto at = [&](int s, int t) { return float(p.high[size_t((t % h + h) % h) * size_t(w) + size_t((s % w + w) % w)]); };
    return (at(i, j) * (1 - a) + at(i + 1, j) * a) * (1 - b) + (at(i, j + 1) * (1 - a) + at(i + 1, j + 1) * a) * b;
}

float toLine(const Vec3& p, const Vec3& a, const Vec3& b) {
    const Vec3 d = sub(b, a), e = sub(p, a);
    const float l = dot(d, d), t = l > 1e-9f ? std::clamp(dot(e, d) / l, 0.f, 1.f) : 0.f;
    const Vec3 q = {e[0] - d[0] * t, e[1] - d[1] * t, e[2] - d[2] * t};
    return std::sqrt(dot(q, q));
}

}  // namespace

bool raiseRelief(std::vector<MeshPart>& parts, const std::function<const HeightPicture*(const std::string&)>& heights, const ReliefOptions& o) {
    std::vector<const HeightPicture*> of(parts.size(), nullptr);
    size_t with = 0;
    for (size_t i = 0; i < parts.size(); ++i) {
        const MeshPart& p = parts[i];
        if (p.skinned || p.uvSets.empty() || p.uvSets[0].size() != p.positions.size() || p.normals.size() != p.positions.size() || p.material.baseTexture.empty()) continue;
        const HeightPicture* h = heights(p.material.baseTexture);
        if (h && h->width && h->height && h->high.size() == size_t(h->width) * h->height) { of[i] = h; ++with; }
    }
    if (!with) return false;

    // Edges only one surface has stay. (By place: the two sides of a seam in the picture have corners of their own.)
    std::map<std::pair<Place, Place>, int> uses;
    for (size_t i = 0; i < parts.size(); ++i)
        if (of[i])
            for (const auto& t : parts[i].triangles)
                for (size_t e = 0; e < 3; ++e) {
                    Place a = keyOf(parts[i].positions[t[e]]), b = keyOf(parts[i].positions[t[(e + 1) % 3]]);
                    if (b < a) std::swap(a, b);
                    if (a != b) ++uses[{a, b}];
                }
    std::vector<std::pair<Vec3, Vec3>> fixed;
    for (const auto& [e, n] : uses)
        if (n == 1) fixed.push_back({{float(e.first[0]) / 50, float(e.first[1]) / 50, float(e.first[2]) / 50}, {float(e.second[0]) / 50, float(e.second[1]) / 50, float(e.second[2]) / 50}});

    std::vector<Cut> cut(parts.size());
    // One length for all of them, or edges they share would be cut differently.
    for (float edge = o.edge;; edge *= 1.3f) {
        size_t most = 0;
        for (size_t i = 0; i < parts.size(); ++i) {
            if (!of[i]) continue;
            Cut& c = cut[i];
            c = {};
            c.at = parts[i].positions; c.normal = parts[i].normals; c.uv = parts[i].uvSets[0];
            if (parts[i].colors.size() == c.at.size()) c.colour = parts[i].colors;
            for (const auto& t : parts[i].triangles) c.tri.push_back({t[0], t[1], t[2]});
            divide(c, edge);
            most = std::max(most, c.at.size());
        }
        if (most <= std::min<size_t>(o.mostCorners, 65000)) break;
    }

    // Every place once, and where the corners in it go: the mean of all of them.
    struct Sum { Vec3 at = {0, 0, 0}, way = {0, 0, 0}; float high = 0; int n = 0; };
    std::vector<Sum> sums;
    std::vector<std::vector<uint32_t>> id(parts.size());
    std::unordered_map<Place, uint32_t, PlaceHash> known;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (!of[i]) continue;
        // What is usual in this picture is the surface as it was; the twentieths at both ends are left out of the reckoning.
        std::array<size_t, 256> many{};
        for (const uint8_t h : of[i]->high) ++many[h];
        const auto at = [&](double share) { size_t n = 0; for (size_t v = 0; v < 256; ++v) if ((n += many[v]) > size_t(share * double(of[i]->high.size()))) return float(v); return 255.f; };
        const float low = at(0.05), high = at(0.95), range = std::max(high - low, 24.f);
        id[i].resize(cut[i].at.size());
        for (size_t k = 0; k < cut[i].at.size(); ++k) {
            const auto [it, fresh] = known.emplace(keyOf(cut[i].at[k]), uint32_t(sums.size()));
            if (fresh) { sums.emplace_back(); sums.back().at = cut[i].at[k]; }
            id[i][k] = it->second;
            Sum& s = sums[it->second];
            for (size_t x = 0; x < 3; ++x) s.way[x] += cut[i].normal[k][x];
            s.high += std::clamp((look(*of[i], cut[i].uv[k][0], cut[i].uv[k][1]) - low) / range, -0.1f, 1.1f) - o.surface;
            ++s.n;
        }
    }
    // Fixed edges by the cells of a grid they pass, each a little wider than they reach.
    std::unordered_map<Place, std::vector<uint32_t>, PlaceHash> cells;
    const auto cell = [&](const Vec3& p) { return Place{int32_t(std::floor(p[0] / o.keep)), int32_t(std::floor(p[1] / o.keep)), int32_t(std::floor(p[2] / o.keep))}; };
    for (uint32_t e = 0; e < fixed.size(); ++e) {
        const Vec3 d = sub(fixed[e].second, fixed[e].first);
        const int steps = 1 + int(std::sqrt(dot(d, d)) / (o.keep * 0.5f));
        for (int s = 0; s <= steps; ++s) {
            const float q = float(s) / float(steps);
            const Place c = cell({fixed[e].first[0] + d[0] * q, fixed[e].first[1] + d[1] * q, fixed[e].first[2] + d[2] * q});
            for (int32_t n = 0; n < 27; ++n) {
                auto& in = cells[{c[0] + n % 3 - 1, c[1] + n / 3 % 3 - 1, c[2] + n / 9 - 1}];
                if (in.empty() || in.back() != e) in.push_back(e);
            }
        }
    }
    for (Sum& s : sums) {
        float far = o.keep;
        if (const auto it = cells.find(cell(s.at)); it != cells.end()) for (const uint32_t e : it->second) far = std::min(far, toLine(s.at, fixed[e].first, fixed[e].second));
        s.way = unit(s.way);
        s.high = far < 0.05f ? 0.f : s.high / float(s.n) * o.depth * (far / o.keep);
    }
    const auto gone = [&](uint32_t k) { const Sum& s = sums[k]; return Vec3{s.at[0] + s.way[0] * s.high, s.at[1] + s.way[1] * s.high, s.at[2] + s.way[2] * s.high}; };
    // A triangle that would tip over shows its back, or nothing: where the heights are that steep they are made less so, until none does.
    std::vector<char> less(sums.size());
    for (int round = 0; round < 8; ++round) {
        std::fill(less.begin(), less.end(), char(0));
        bool any = false;
        for (size_t i = 0; i < parts.size(); ++i)
            if (of[i])
                for (const auto& t : cut[i].tri) {
                    const uint32_t a = id[i][t[0]], b = id[i][t[1]], c = id[i][t[2]];
                    const Vec3 was = unit(cross(sub(sums[b].at, sums[a].at), sub(sums[c].at, sums[a].at))), x = gone(a), now = unit(cross(sub(gone(b), x), sub(gone(c), x)));
                    if (dot(was, was) > 0.5f && dot(was, now) < 0.3f) less[a] = less[b] = less[c] = 1, any = true;
                }
        if (!any) break;
        for (size_t k = 0; k < sums.size(); ++k) if (less[k]) sums[k].high *= round == 7 ? 0.f : 0.6f;
    }
    for (size_t i = 0; i < parts.size(); ++i)
        if (of[i]) for (size_t k = 0; k < cut[i].at.size(); ++k) cut[i].at[k] = gone(id[i][k]);
    // The normals anew, from the shape: one for all corners in a place, but not across a hard edge of the model.
    std::vector<std::vector<Vec3>> faces(sums.size());
    for (size_t i = 0; i < parts.size(); ++i)
        if (of[i])
            for (const auto& t : cut[i].tri) {
                const Vec3 n = cross(sub(cut[i].at[t[1]], cut[i].at[t[0]]), sub(cut[i].at[t[2]], cut[i].at[t[0]]));
                for (const uint32_t v : t) faces[id[i][v]].push_back(n);
            }
    for (size_t i = 0; i < parts.size(); ++i) {
        if (!of[i]) continue;
        Cut& c = cut[i];
        // Which side is out: as the model's own normals say.
        float sense = 0;
        for (const auto& t : c.tri) sense += dot(cross(sub(c.at[t[1]], c.at[t[0]]), sub(c.at[t[2]], c.at[t[0]])), c.normal[t[0]]);
        const float out = sense < 0 ? -1.f : 1.f;
        std::vector<Vec3> normals(c.at.size());
        for (size_t k = 0; k < c.at.size(); ++k) {
            Vec3 n = {0, 0, 0};
            for (const Vec3& f : faces[id[i][k]]) {
                if (dot(unit(f), c.normal[k]) * out < 0.2f) continue;
                for (size_t x = 0; x < 3; ++x) n[x] += f[x] * out;
            }
            normals[k] = dot(n, n) > 1e-12f ? unit(n) : c.normal[k];
        }
        MeshPart& p = parts[i];
        p.positions = std::move(c.at);
        p.normals = std::move(normals);
        p.uvSets.resize(1);
        p.uvSets[0] = std::move(c.uv);
        p.colors = std::move(c.colour);
        p.tangents.clear();
        p.triangles.clear();
        for (const auto& t : c.tri) p.triangles.push_back({uint16_t(t[0]), uint16_t(t[1]), uint16_t(t[2])});
    }
    return true;
}


namespace {
constexpr uint32_t kReliefMagic = 0x31524841;  // "AHR1"
template <class T> void put(std::vector<uint8_t>& out, const T* from, size_t many) { const auto* b = reinterpret_cast<const uint8_t*>(from); out.insert(out.end(), b, b + many * sizeof(T)); }
struct Taker {
    const std::vector<uint8_t>& in;
    size_t at = 0;
    template <class T> bool take(T* to, size_t many) {
        if (many > (in.size() - at) / sizeof(T)) return false;
        if (many) std::memcpy(static_cast<void*>(to), in.data() + at, many * sizeof(T));
        at += many * sizeof(T);
        return true;
    }
};
}  // namespace

std::vector<uint8_t> packRelief(const std::vector<MeshPart>& parts, const std::vector<bool>& raised) {
    std::vector<uint8_t> out;
    const uint32_t head[2] = {kReliefMagic, uint32_t(parts.size())};
    put(out, head, 2);
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i >= raised.size() || !raised[i]) continue;
        const MeshPart& p = parts[i];
        const uint32_t n[4] = {uint32_t(i), uint32_t(p.positions.size()), uint32_t(p.triangles.size()), p.colors.size() == p.positions.size() ? 1u : 0u};
        put(out, n, 4);
        put(out, p.positions.data(), p.positions.size());
        put(out, p.normals.data(), p.normals.size());
        put(out, p.uvSets[0].data(), p.uvSets[0].size());
        if (n[3])
            for (const Vec4& c : p.colors) {
                uint8_t b[4];
                for (size_t k = 0; k < 4; ++k) b[k] = uint8_t(std::clamp(c[k], 0.f, 1.f) * 255.f + 0.5f);
                put(out, b, 4);
            }
        put(out, p.triangles.data(), p.triangles.size());
    }
    return out;
}

bool unpackRelief(const std::vector<uint8_t>& bytes, std::vector<MeshPart>& parts) {
    Taker in{bytes};
    uint32_t head[2];
    if (!in.take(head, 2) || head[0] != kReliefMagic || head[1] != parts.size()) return false;
    std::vector<std::pair<size_t, MeshPart>> got;
    while (in.at < bytes.size()) {
        uint32_t n[4];
        if (!in.take(n, 4) || n[0] >= parts.size() || n[1] > 65536 || n[2] > 1000000) return false;
        MeshPart p = parts[n[0]];
        p.positions.resize(n[1]); p.normals.resize(n[1]); p.uvSets.assign(1, std::vector<Vec2>(n[1])); p.triangles.resize(n[2]); p.colors.clear();
        if (!in.take(p.positions.data(), n[1]) || !in.take(p.normals.data(), n[1]) || !in.take(p.uvSets[0].data(), n[1])) return false;
        if (n[3]) {
            std::vector<std::array<uint8_t, 4>> c(n[1]);
            if (!in.take(c.data(), n[1])) return false;
            for (const auto& b : c) p.colors.push_back({b[0] / 255.f, b[1] / 255.f, b[2] / 255.f, b[3] / 255.f});
        }
        if (!in.take(p.triangles.data(), n[2])) return false;
        for (const auto& t : p.triangles) for (const uint16_t v : t) if (v >= n[1]) return false;
        got.emplace_back(n[0], std::move(p));
    }
    for (auto& [i, p] : got) parts[i] = std::move(p);
    return !got.empty();
}

}  // namespace ash::nif
