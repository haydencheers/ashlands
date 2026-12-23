// Ground height queries in original world space, without a physics engine: terrain (LAND) plus the triangles of
// placed objects. Used by the importer to rest actors on the ground (docs/importer.md "Actors").
#pragma once

#include "ash/Export.h"

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "ash/esm/WorldRecords.h"

namespace ash::esm {

struct ASH_API GroundMesh {  // triangles in the object's own space (root transforms applied)
    std::vector<std::array<float, 3>> positions;
    std::vector<std::array<uint32_t, 3>> triangles;
    float radius = 0;  // of the positions around the origin
    void computeRadius();
};

class ASH_API GroundQuery {
public:
    // Terrain for one cell. Height grid = (base + accumulated deltas) × 8 (spec §6); quads split along the
    // (0,0)-(1,1) diagonal, as the importer's terrain mesh is.
    void addLand(const Land& land);
    // One placed object: world = rot · (scale · local) + pos, rot as from refRotationMatrix. The mesh must
    // outlive the query.
    void addInstance(std::shared_ptr<const GroundMesh> mesh, const std::array<float, 3>& pos,
                     const std::array<float, 9>& rot, float scale);

    // Highest surface hit by a vertical ray from (x, y, zTop) downwards over at most maxDrop units.
    std::optional<float> groundBelow(float x, float y, float zTop, float maxDrop) const;
    std::optional<float> terrainHeight(float x, float y) const;

private:
    struct Instance {
        std::shared_ptr<const GroundMesh> mesh;
        std::array<float, 3> pos;
        std::array<float, 9> rot;
        float scale;
    };
    std::map<std::pair<int32_t, int32_t>, std::array<float, kLandVerts * kLandVerts>> lands_;
    std::vector<Instance> instances_;
};

}  // namespace ash::esm
