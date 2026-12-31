#include "ash/world/LandEdges.h"

#include <algorithm>
#include <cmath>

#include "ash/esm/WorldDatabase.h"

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
        if (any) from.push_back(at);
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
                beyond_[{x, y}] = {cx, cy, (dx & 1) != 0, (dy & 1) != 0};
            }
}

const Beyond* LandEdges::beyond(int x, int y) const {
    const auto it = beyond_.find({x, y});
    return it == beyond_.end() ? nullptr : &it->second;
}

float LandEdges::distance(float x, float y, float most, const Cut** which) const {
    if (which) *which = nullptr;
    if (cuts_.empty()) return most;
    const int cx = int(std::floor(x / kCellSize)), cy = int(std::floor(y / kCellSize)), r = int(most / kCellSize) + 1;
    for (int j = cy - r; j <= cy + r; ++j)
        for (int i = cx - r; i <= cx + r; ++i) {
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
