#include "ash/world/LandEdges.h"

#include <algorithm>
#include <cmath>

#include "ash/world/SeaFloor.h"

namespace ash::world {

using esm::kCellSize;
using esm::kLandVerts;

LandEdges::LandEdges(const esm::WorldDatabase& db) {
    const auto has = [&](int x, int y) { const auto* l = db.findLand(x, y); return l && l->land.hasHeights; };
    constexpr int parts = 8, per = (kLandVerts - 1) / parts;
    const int to[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    std::vector<std::pair<int, int>> from;
    for (const auto& [at, l] : db.lands()) {
        const auto [cx, cy] = at;
        if (!l.land.hasHeights) continue;
        if (has(cx + 1, cy) && has(cx - 1, cy) && has(cx, cy + 1) && has(cx, cy - 1)) continue;
        const auto heights = esm::accumulateHeights(l.land);
        bool any = false;
        for (int out = 0; out < 4; ++out) {
            if (has(cx + to[out][0], cy + to[out][1])) continue;
            for (int p = 0; p < parts; ++p) {
                float top = -1e9f;
                for (int i = p * per; i <= (p + 1) * per; ++i) {
                    const int x = out == 0 ? kLandVerts - 1 : out == 1 ? 0 : i, y = out == 2 ? kLandVerts - 1 : out == 3 ? 0 : i;
                    top = std::max(top, heights[size_t(y) * kLandVerts + size_t(x)] * esm::kLandHeightScale);
                }
                if (top < kDryEdge) continue;
                const float a = float(p) / parts * kCellSize, b = float(p + 1) / parts * kCellSize, x0 = cx * kCellSize, y0 = cy * kCellSize;
                Cut c{x0 + a, y0 + a, x0 + b, y0 + b, out};
                if (out < 2) c.x0 = c.x1 = x0 + (out == 0 ? kCellSize : 0);
                else c.y0 = c.y1 = y0 + (out == 2 ? kCellSize : 0);
                cutsOf_[at].push_back(int(cuts_.size()));
                cuts_.push_back(c);
                any = true;
            }
        }
        if (!any) continue;
        from.push_back(at);
        std::map<int, std::pair<int, int>> kinds;  // how often, and where first
        for (int i = 0; i < 256; ++i) {
            auto& k = kinds[int(esm::landTextureAt(l.land, i % 16, i / 16))];
            if (k.first++ == 0) k.second = i;
        }
        std::vector<std::pair<int, int>> most;
        for (const auto& [kind, k] : kinds) most.push_back(k);
        std::sort(most.begin(), most.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
        const int a = most[0].second, b = most.size() > 1 && most[1].first > 25 ? most[1].second : a;
        common_[at] = {{a % 16, b % 16}, {a / 16, b / 16}};
    }
    // Each cell beyond is like the nearest one that is cut.
    std::map<std::pair<int, int>, int> away;
    for (const auto& [cx, cy] : from)
        for (int y = cy - kBeyondCells; y <= cy + kBeyondCells; ++y)
            for (int x = cx - kBeyondCells; x <= cx + kBeyondCells; ++x) {
                if (has(x, y)) continue;
                const int dx = x - cx, dy = y - cy, d = dx * dx + dy * dy;
                if (d > kBeyondCells * kBeyondCells) continue;
                const auto known = away.find({x, y});
                if (known != away.end() && known->second <= d) continue;
                away[{x, y}] = d;
                beyond_[{x, y}] = {cx, cy};
            }
}

const Beyond* LandEdges::beyond(int x, int y) const {
    const auto it = beyond_.find({x, y});
    return it == beyond_.end() ? nullptr : &it->second;
}

MadeLand::MadeLand(const esm::WorldDatabase& db, const Each& each) : edges_(db) {
    std::vector<std::pair<std::pair<int, int>, esm::MergedLand*>> todo;
    for (const auto& [at, b] : edges_.beyond()) todo.push_back({at, &lands_[at]});
    each(int(todo.size()), [&](int i) { todo[size_t(i)].second->land = seaFloor(db, todo[size_t(i)].first.first, todo[size_t(i)].first.second, &edges_); });
}

const esm::MergedLand* MadeLand::land(int x, int y) const {
    const auto it = lands_.find({x, y});
    return it == lands_.end() ? nullptr : &it->second;
}

GroundLike LandEdges::ground(int x, int y, int tx, int ty) const {
    constexpr float piece = kCellSize / 16;
    const float px = x * kCellSize + (tx + 0.5f) * piece, py = y * kCellSize + (ty + 0.5f) * piece;
    const Cut* c = nullptr;
    const float straight = distance(px, py, (kBeyondCells + 2) * kCellSize, &c);
    const auto cellOf = [](const Cut& k) {
        return std::pair<int, int>{int(std::floor(((k.x0 + k.x1) / 2 - (k.out == 0 ? 1 : 0)) / kCellSize)), int(std::floor(((k.y0 + k.y1) / 2 - (k.out == 2 ? 1 : 0)) / kCellSize))};
    };
    GroundLike out{x, y, tx, ty};
    if (!c) return out;
    if (straight < 1.6f * piece) {
        const auto at = cellOf(*c);
        out.x = at.first;
        out.y = at.second;
        out.tx = std::clamp(int(std::floor((px - at.first * kCellSize) / piece)), 0, 15);
        out.ty = std::clamp(int(std::floor((py - at.second * kCellSize) / piece)), 0, 15);
        return out;
    }
    // The border between two countries, and between two kinds of ground, is not a straight line.
    const float wx = px + 1400.f * std::sin(py * 0.0011f + 0.6f) + 700.f * std::sin(py * 0.0031f + px * 0.0007f), wy = py + 1400.f * std::sin(px * 0.0012f + 1.9f) + 700.f * std::sin(px * 0.0029f - py * 0.0008f);
    distance(wx, wy, (kBeyondCells + 2) * kCellSize, &c);
    if (!c) return out;
    const auto at = cellOf(*c);
    const auto kinds = common_.find(at);
    if (kinds == common_.end()) return out;
    const float patch = std::sin(px * 0.0009f + 1.3f * std::sin(py * 0.0007f)) + std::sin(py * 0.0011f + 1.7f * std::sin(px * 0.0006f + 2.f)) + 0.5f * std::sin((px + py) * 0.0023f);
    const int k = patch > 0.9f ? 1 : 0;
    return {at.first, at.second, kinds->second.tx[k], kinds->second.ty[k]};
}

float LandEdges::distance(float x, float y, float most, const Cut** which) const {
    if (which) *which = nullptr;
    if (cuts_.empty()) return most;
    const int cx = int(std::floor(x / kCellSize)), cy = int(std::floor(y / kCellSize)), r = int(most / kCellSize) + 1;
    // From here outwards, ring by ring, until nothing further out can be nearer.
    for (int ring = 0; ring <= r && (ring < 2 || (ring - 1) * kCellSize < most); ++ring)
    for (int j = cy - ring; j <= cy + ring; ++j)
        for (int i = cx - ring; i <= cx + ring; i += (j == cy - ring || j == cy + ring || ring == 0) ? 1 : 2 * ring) {
            const auto it = cutsOf_.find({i, j});
            if (it == cutsOf_.end()) continue;
            for (const int n : it->second) {
                const Cut& c = cuts_[size_t(n)];
                const float dx = x - std::clamp(x, c.x0, c.x1), dy = y - std::clamp(y, c.y0, c.y1), d = std::sqrt(dx * dx + dy * dy);
                if (d < most) { most = d; if (which) *which = &c; }
            }
        }
    return most;
}

}  // namespace ash::world
