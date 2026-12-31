#include "ash/world/SeaFloor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "ash/esm/WorldDatabase.h"
#include "ash/world/LandEdges.h"

namespace ash::world {

using esm::kCellSize;
using esm::kLandHeightScale;
using esm::kLandVerts;
using esm::kLandVertexSpacing;

namespace {
struct Shore {  // a cell with land near by
    int x, y;
    std::array<float, kLandVerts * kLandVerts> heights;  // units
};

// What the ground goes towards away from the shore: the sea floor, or beyond cut land the country it was cut from. Smooth, so taken at a few points
// only; those are the same for every cell that touches them.
constexpr int kPlainParts = 8;
struct Plain {
    std::array<float, (kPlainParts + 1) * (kPlainParts + 1)> heights;
    float at(float x, float y) const {  // 0 to 1 across the cell
        const float gx = std::clamp(x, 0.f, 1.f) * kPlainParts, gy = std::clamp(y, 0.f, 1.f) * kPlainParts;
        const int ix = std::min(int(gx), kPlainParts - 1), iy = std::min(int(gy), kPlainParts - 1);
        const auto h = [&](int i, int j) { return heights[size_t(j * (kPlainParts + 1) + i)]; };
        const float fx = gx - float(ix), fy = gy - float(iy);
        return (h(ix, iy) * (1 - fx) + h(ix + 1, iy) * fx) * (1 - fy) + (h(ix, iy + 1) * (1 - fx) + h(ix + 1, iy + 1) * fx) * fy;
    }
};

Plain plainOf(const esm::WorldDatabase& db, const LandEdges* edges, int cellX, int cellY) {
    Plain out;
    out.heights.fill(kSeaFloor);
    if (!edges || edges->none()) return out;
    // Every cut within reach, with the height of the land there.
    constexpr float reach = (kBeyondCells + 0.5f) * kCellSize;
    struct Point { float x, y, height; };
    std::vector<Point> dry;
    std::map<std::pair<int, int>, std::array<float, kLandVerts * kLandVerts>> lands;
    const float left = (cellX - kBeyondCells - 1) * kCellSize, low = (cellY - kBeyondCells - 1) * kCellSize, wide = (2 * kBeyondCells + 3) * kCellSize;
    for (const LandEdges::Cut& c : edges->cuts()) {
        const float x = (c.x0 + c.x1) / 2, y = (c.y0 + c.y1) / 2;
        if (x < left || y < low || x > left + wide || y > low + wide) continue;
        const int cx = int(std::floor((c.out == 0 ? x - 1 : x) / kCellSize)), cy = int(std::floor((c.out == 2 ? y - 1 : y) / kCellSize));
        const auto* l = db.findLand(cx, cy);
        if (!l || !l->land.hasHeights) continue;
        auto [it, fresh] = lands.try_emplace({cx, cy});
        if (fresh) it->second = esm::accumulateHeights(l->land);
        const int ix = std::clamp(int((x - cx * kCellSize) / kLandVertexSpacing + 0.5f), 0, kLandVerts - 1), iy = std::clamp(int((y - cy * kCellSize) / kLandVertexSpacing + 0.5f), 0, kLandVerts - 1);
        dry.push_back({x, y, std::max(it->second[size_t(iy) * kLandVerts + size_t(ix)] * kLandHeightScale, kDryEdge)});
    }
    if (dry.empty()) return out;
    for (int j = 0; j <= kPlainParts; ++j)
        for (int i = 0; i <= kPlainParts; ++i) {
            const float x = (cellX + float(i) / kPlainParts) * kCellSize, y = (cellY + float(j) / kPlainParts) * kCellSize;
            float sum = 0, weight = 0, nearest = reach;
            for (const Point& p : dry) {
                const float d = std::sqrt((x - p.x) * (x - p.x) + (y - p.y) * (y - p.y));
                if (d >= reach) continue;
                nearest = std::min(nearest, d);
                const float fades = 1 - d / reach, w = fades * fades / (d * d + 1e6f);
                sum += p.height * w;
                weight += w;
            }
            if (weight <= 0) continue;
            const float hills = 260.f * std::sin(x * 0.00047f + 1.1f * std::sin(y * 0.00031f)) * std::sin(y * 0.00053f + 0.4f) + 90.f * std::sin(x * 0.0013f + y * 0.0009f);
            const float t = std::clamp((nearest / kCellSize - (kBeyondCells - 1.f)) / 1.4f, 0.f, 1.f), sea = t * t * (3 - 2 * t);
            const float land = std::max(sum / weight + hills, kDryEdge * 0.75f);
            out.heights[size_t(j * (kPlainParts + 1) + i)] = land + (kSeaFloor - land) * sea;
        }
    return out;
}

float heightAt(const std::vector<Shore>& shores, float x, float y, float plain) {
    float sum = 0, weight = 0, nearest = kSeaFloorSlope;
    for (const Shore& s : shores) {
        const float x0 = s.x * kCellSize, y0 = s.y * kCellSize;
        const float qx = std::clamp(x, x0, x0 + kCellSize), qy = std::clamp(y, y0, y0 + kCellSize);
        const float d = std::sqrt((x - qx) * (x - qx) + (y - qy) * (y - qy));
        if (d >= kSeaFloorSlope) continue;
        // Between two vertices of the edge.
        const float gx = (qx - x0) / kLandVertexSpacing, gy = (qy - y0) / kLandVertexSpacing;
        const int ix = std::min(int(gx), kLandVerts - 2), iy = std::min(int(gy), kLandVerts - 2);
        const auto h = [&](int i, int j) { return s.heights[size_t(j) * kLandVerts + size_t(i)]; };
        const float fx = gx - float(ix), fy = gy - float(iy);
        const float here = (h(ix, iy) * (1 - fx) + h(ix + 1, iy) * fx) * (1 - fy) + (h(ix, iy + 1) * (1 - fx) + h(ix + 1, iy + 1) * fx) * fy;
        if (d < 0.5f) return here;
        const float fades = 1 - d / kSeaFloorSlope;  // to nothing where the cell is out of reach, so that no step shows there
        const float w = fades * fades / (d * d);
        sum += here * w;
        weight += w;
        nearest = std::min(nearest, d);
    }
    const float t = nearest / kSeaFloorSlope, down = t * t * (3 - 2 * t);
    // Low dunes, none at the shore.
    const float dunes = 48.f * std::sin(x * 0.0021f + 1.3f * std::sin(y * 0.0013f)) * std::sin(y * 0.0017f + 0.7f) * down;
    const float shore = weight > 0 ? sum / weight : plain;
    return shore + (plain - shore) * down + dunes;
}
}  // namespace

esm::Land seaFloor(const esm::WorldDatabase& db, int cellX, int cellY, const LandEdges* edges) {
    const Plain plain = plainOf(db, edges, cellX, cellY);
    std::vector<Shore> shores;
    for (int y = cellY - 2; y <= cellY + 2; ++y)
        for (int x = cellX - 2; x <= cellX + 2; ++x)
            if (const esm::MergedLand* l = db.findLand(x, y); l && l->land.hasHeights) {
                Shore s{x, y, esm::accumulateHeights(l->land)};
                for (float& h : s.heights) h *= kLandHeightScale;
                shores.push_back(s);
            }
    esm::Land out;
    out.gridX = cellX;
    out.gridY = cellY;
    out.hasHeights = true;
    // Stored as the data stores it: steps from one vertex to the next. A step too big for its byte is caught up with by the next ones.
    float before = 0, rowBefore = 0;
    for (int y = 0; y < kLandVerts; ++y)
        for (int x = 0; x < kLandVerts; ++x) {
            const float want = std::round(heightAt(shores, cellX * kCellSize + x * kLandVertexSpacing, cellY * kCellSize + y * kLandVertexSpacing,
                                               plain.at(float(x) / (kLandVerts - 1), float(y) / (kLandVerts - 1))) / kLandHeightScale);
            if (x == 0 && y == 0) out.heightBase = before = rowBefore = want;
            float& from = x == 0 ? rowBefore : before;
            const float step = std::clamp(want - from, -127.f, 127.f);
            out.heightDeltas[size_t(y) * kLandVerts + size_t(x)] = int8_t(step);
            before = from + step;
            if (x == 0) rowBefore = before;
        }
    if (const Beyond* b = edges ? edges->beyond(cellX, cellY) : nullptr)
        if (const auto* l = db.findLand(b->x, b->y); l && l->land.hasColors) {
            out.hasColors = true;
            for (int y = 0; y < kLandVerts; ++y)
                for (int x = 0; x < kLandVerts; ++x) {
                    const size_t from = size_t(b->flipY ? kLandVerts - 1 - y : y) * kLandVerts + size_t(b->flipX ? kLandVerts - 1 - x : x), to = size_t(y) * kLandVerts + size_t(x);
                    for (size_t k = 0; k < 3; ++k) out.colors[to * 3 + k] = l->land.colors[from * 3 + k];
                }
        }
    return out;
}

}  // namespace ash::world
