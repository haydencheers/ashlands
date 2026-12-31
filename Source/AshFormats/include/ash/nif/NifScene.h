// Scene-graph helpers on top of NifFile: transform composition and mesh extraction for importers.
// Spec: spec/nif.md §8.
#pragma once

#include "ash/Export.h"

#include <string>
#include <vector>

#include "ash/nif/NifFile.h"

namespace ash::nif {

// How the 9 stored rotation floats map to a matrix M applied as M * v. Determined by the skin
// bind-pose test (spec §8).
enum class MatrixConvention { AsStored, Transposed };

struct ASH_API Transform {
    Mat3 rotation{1, 0, 0, 0, 1, 0, 0, 0, 1};  // as a standard matrix M, applied as M * v
    Vec3 translation{};
    float scale = 1;

    static Transform fromAV(const NiAVObject& av, MatrixConvention c);
    static Transform fromStored(const Mat3& storedRotation, const Vec3& t, float s, MatrixConvention c);
    Vec3 apply(const Vec3& v) const;          // M * (s * v) + t
    Vec3 applyRotation(const Vec3& v) const;  // M * v (for normals)
    Transform operator*(const Transform& child) const;  // parent * child
    Transform inverse() const;
};

struct MeshMaterial {
    std::string baseTexture;   // file name as stored (usually .tga; archives hold .dds)
    Vec3 ambient{1, 1, 1}, diffuse{1, 1, 1}, specular{}, emissive{};
    float glossiness = 0, alpha = 1;
    bool hasAlphaProperty = false;
    uint16_t alphaFlags = 0;
    uint8_t alphaThreshold = 0;
    bool vertexColors = false;
    bool wireframe = false;
    // More pictures over the base one (spec/nif.md §15): what darkens it, what is added to it, and which set of coordinates each uses.
    std::string darkTexture, glowTexture;
    uint8_t darkUv = 0, glowUv = 0;
    bool mirror = false;  // a round picture of surroundings shines on it (NiTextureEffect, sphere map): glass, silver, crystal
    bool layered() const { return mirror || !darkTexture.empty() || !glowTexture.empty(); }
    bool hasTextureAnimation = false;  // NiUVController / NiTextureEffect present
    // The picture slides over the shape for ever (lava, waterfalls; NiUVController): repeats a second across and down, then how far
    // it sways across and how many seconds one sway takes.
    std::array<float, 4> flow{0, 0, 0, 0};
    bool flows() const { return flow[0] != 0 || flow[1] != 0 || flow[2] != 0; }
};

struct MeshSkin {
    std::vector<std::string> boneNames;
    std::vector<Transform> boneFromMesh;   // NiSkinData per-bone transform
    std::vector<uint8_t> loose;            // an art pack's: 1 for a bone the original part does not bend with, which has no such transform
    Transform skinFromRoot;                // NiSkinData overall transform: skeleton-root space → skin (mesh) space (spec §8)
    bool hung = false;                     // an art pack's, for an original that is rigid: it stands in that part's space and hangs where that hangs
    // Per vertex, up to N (bone, weight) pairs.
    std::vector<std::vector<std::pair<uint16_t, float>>> vertexWeights;
};

struct MeshPart {
    std::string name;
    std::string path;            // node names from root, '/' separated
    int32_t block = -1;          // the shape's own block in the file
    Transform toRoot;            // shape → root transform (already applied to positions if baked)
    bool baked = false;
    bool collision = false;      // under RootCollisionNode
    bool walkedThrough = false;  // under an NiCollisionSwitch that is off: seen, never solid (spec §16)
    bool hidden = false;         // AV flags bit 0 (spec §3, I)
    bool editorMarker = false;   // under a node named EditorMarker*: invisible in game, still collides (spec §10, I)
    std::vector<Vec3> positions;
    std::vector<Vec3> normals;
    std::vector<Vec4> colors;
    std::vector<std::vector<Vec2>> uvSets;
    std::vector<std::array<uint16_t, 3>> triangles;
    MeshMaterial material;
    bool skinned = false;
    MeshSkin skin;
    // A face (spec/nif.md §13): how far each vertex moves for the mouth wide open and for the eyes shut, as positions are
    // and as many as they are, or empty. The normals' changes only come with an art pack's mesh.
    struct Shape {
        std::vector<Vec3> moves, normals;
    };
    Shape talk, blink;
    // What a creature's own movements do to its shape: a robe that blows and falls, jaws, tentacles. Each with its keys on the time line of the
    // creature's movements (.kf).
    struct Bend : Shape {
        KeyGroup<float> keys;
        bool cycles = false;
        float start = 0, stop = 0;
    };
    std::vector<Bend> bends;
    // An art pack's mesh in the place of the original's: its surface's name, and tangents (w: handedness).
    std::string packMaterial;
    std::vector<Vec4> tangents;
};

struct ExtractOptions {
    MatrixConvention convention = MatrixConvention::AsStored;  // verified, spec §8
    bool bakeTransforms = true;   // apply toRoot to positions/normals (skinned parts only for placed objects)
    bool includeCollision = true;
    bool includeHidden = false;
    bool ignoreRootNodeTransform = false;  // placed objects: the reference's transform replaces a NiNode root's (spec §9), and skins stand in the stored pose
};

// Walks the scene from the file's roots and returns every NiTriShape as a mesh part.
ASH_API std::vector<MeshPart> extractMeshes(const NifFile& nif, const ExtractOptions& opts = {});

// Where a lamp's light comes from, in the space extractMeshes gives with the same options (spec/world.md §3): the node AttachLight, else
// the middle of its flames. False when it has neither: the light is then at the object's own point.
ASH_API bool lightPoint(const NifFile& nif, const ExtractOptions& opts, Vec3& out);

// How a model wants to collide (spec/nif.md §10.1). A RootCollisionNode anywhere means "this is my collision", so an empty
// one means none (e.g. meshes\f\flora_bush_01.nif, O). A NiStringExtraData starting "NC" (NCO, seen on grass) means
// no collision at all (I: public modding knowledge; the observed cases are small plants).
struct CollisionHint {
    bool hasCollisionRoot = false;
    bool noCollision = false;
};
ASH_API CollisionHint collisionHint(const NifFile& nif);

// World (root-relative) transform of every NiAVObject block, indexed by block index (identity for
// non-AV blocks). Used by importers and by the bind-pose test.
ASH_API std::vector<Transform> computeRootTransforms(const NifFile& nif, MatrixConvention c);

}  // namespace ash::nif
