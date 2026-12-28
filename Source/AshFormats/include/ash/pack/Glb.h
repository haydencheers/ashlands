// Binary glTF 2.0 (.glb), geometry only, in the pack format's terms (docs/packs-and-mods.md): metres, y up. One original
// unit is 0.0132 m and the original's (x, y, z) is glTF's (x, z, -y).
#pragma once

#include "ash/Export.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace ash::pack {

constexpr float kMetresPerUnit = 0.0132f;

struct GlbPart {
    std::string material;
    std::vector<std::array<float, 3>> positions, normals;  // in original units and axes
    std::vector<std::array<float, 4>> tangents;            // xyz as the normals; w is glTF's handedness
    std::vector<std::array<float, 2>> uvs;
    std::vector<std::array<uint32_t, 3>> triangles;
};
struct GlbMesh {
    std::vector<GlbPart> parts;
    size_t images = 0;  // pictures inside the file, which a pack may not hold
};
// Reads every mesh of the scene, its nodes' transforms applied. Compressed or sparse data is an error, not skipped.
ASH_API bool readGlb(const uint8_t* data, size_t size, GlbMesh& out, std::string& err);
ASH_API std::vector<uint8_t> writeGlb(const GlbMesh& mesh, const std::string& name);

}  // namespace ash::pack
