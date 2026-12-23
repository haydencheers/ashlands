#include "ash/esm/Ground.h"

#include <cmath>

namespace ash::esm {

void GroundMesh::computeRadius() {
    radius = 0;
    for (const auto& p : positions) radius = std::max(radius, std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]));
}

void GroundQuery::addLand(const Land& land) {
    if (!land.hasHeights) return;
    auto h = accumulateHeights(land);
    for (float& v : h) v *= kLandHeightScale;
    lands_[{land.gridX, land.gridY}] = h;
}

void GroundQuery::addInstance(std::shared_ptr<const GroundMesh> mesh, const std::array<float, 3>& pos,
                              const std::array<float, 9>& rot, float scale) {
    if (!mesh || mesh->triangles.empty() || scale <= 0) return;
    instances_.push_back({std::move(mesh), pos, rot, scale});
}

std::optional<float> GroundQuery::terrainHeight(float x, float y) const {
    const int32_t cx = int32_t(std::floor(x / kCellSize)), cy = int32_t(std::floor(y / kCellSize));
    auto it = lands_.find({cx, cy});
    if (it == lands_.end()) return std::nullopt;
    const float lx = (x - cx * kCellSize) / kLandVertexSpacing, ly = (y - cy * kCellSize) / kLandVertexSpacing;
    const int ix = std::min(int(lx), kLandVerts - 2), iy = std::min(int(ly), kLandVerts - 2);
    const float fx = lx - ix, fy = ly - iy;
    const auto& h = it->second;
    const float h00 = h[size_t(iy * kLandVerts + ix)], h10 = h[size_t(iy * kLandVerts + ix + 1)];
    const float h01 = h[size_t((iy + 1) * kLandVerts + ix)], h11 = h[size_t((iy + 1) * kLandVerts + ix + 1)];
    return fx >= fy ? h00 + fx * (h10 - h00) + fy * (h11 - h10) : h00 + fy * (h01 - h00) + fx * (h11 - h01);
}

std::optional<float> GroundQuery::groundBelow(float x, float y, float zTop, float maxDrop) const {
    std::optional<float> best;
    auto consider = [&](float z) {
        if (z <= zTop && z >= zTop - maxDrop && (!best || z > *best)) best = z;
    };
    if (auto t = terrainHeight(x, y)) consider(*t);

    for (const Instance& in : instances_) {
        const float dx = x - in.pos[0], dy = y - in.pos[1];
        const float r = in.mesh->radius * in.scale;
        if (dx * dx + dy * dy > r * r) continue;
        // Ray into local space: local = R^T (p - t) / s; direction R^T (0, 0, -1).
        const auto& R = in.rot;
        const float px = x - in.pos[0], py = y - in.pos[1], pz = zTop - in.pos[2];
        const float o[3] = {(R[0] * px + R[3] * py + R[6] * pz) / in.scale, (R[1] * px + R[4] * py + R[7] * pz) / in.scale,
                            (R[2] * px + R[5] * py + R[8] * pz) / in.scale};
        const float d[3] = {-R[6], -R[7], -R[8]};
        for (const auto& t : in.mesh->triangles) {
            const auto& a = in.mesh->positions[t[0]];
            const auto& b = in.mesh->positions[t[1]];
            const auto& c = in.mesh->positions[t[2]];
            // Möller-Trumbore, both faces.
            const float e1[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, e2[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
            const float p[3] = {d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2], d[0] * e2[1] - d[1] * e2[0]};
            const float det = e1[0] * p[0] + e1[1] * p[1] + e1[2] * p[2];
            if (std::fabs(det) < 1e-8f) continue;
            const float inv = 1.0f / det;
            const float s[3] = {o[0] - a[0], o[1] - a[1], o[2] - a[2]};
            const float u = (s[0] * p[0] + s[1] * p[1] + s[2] * p[2]) * inv;
            if (u < 0 || u > 1) continue;
            const float q[3] = {s[1] * e1[2] - s[2] * e1[1], s[2] * e1[0] - s[0] * e1[2], s[0] * e1[1] - s[1] * e1[0]};
            const float v = (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]) * inv;
            if (v < 0 || u + v > 1) continue;
            const float dist = (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]) * inv;  // local units
            if (dist >= 0) consider(zTop - dist * in.scale);
        }
    }
    return best;
}

}  // namespace ash::esm
