#include "ash/world/SeaFloor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "ash/esm/WorldDatabase.h"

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

float heightAt(const std::vector<Shore>& shores, float x, float y) {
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
    const float shore = weight > 0 ? sum / weight : kSeaFloor;
    return shore + (kSeaFloor - shore) * down + dunes;
}
}  // namespace

esm::Land seaFloor(const esm::WorldDatabase& db, int cellX, int cellY) {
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
            const float want = std::round(heightAt(shores, cellX * kCellSize + x * kLandVertexSpacing, cellY * kCellSize + y * kLandVertexSpacing) / kLandHeightScale);
            if (x == 0 && y == 0) out.heightBase = before = rowBefore = want;
            float& from = x == 0 ? rowBefore : before;
            const float step = std::clamp(want - from, -127.f, 127.f);
            out.heightDeltas[size_t(y) * kLandVerts + size_t(x)] = int8_t(step);
            before = from + step;
            if (x == 0) rowBefore = before;
        }
    return out;
}

}  // namespace ash::world
