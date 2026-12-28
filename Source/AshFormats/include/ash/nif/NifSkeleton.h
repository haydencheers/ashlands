// Skeletons and skinned models: one skeleton plus any number of mesh files assembled on it, posed in a single
// reference pose, with per-vertex bone weights. Used for creatures (one file) and NPCs (skeleton file plus body
// part files). Spec: spec/nif.md §8 (skinning) and §11 (actor assembly).
#pragma once

#include "ash/Export.h"

#include <string>
#include <utility>
#include <vector>

#include "ash/nif/NifFile.h"
#include "ash/nif/NifScene.h"

namespace ash::nif {

struct SkelBone {
    std::string name;
    int parent = -1;       // index into SkinnedModel::bones, -1 for a root
    Transform local;       // as stored in the skeleton file (an animated pose, not a bind pose)
    Transform refPose;     // root space, the model's reference pose (see SkinnedModelBuilder)
    bool fromSkin = false; // refPose set from a skin's bind data
};

using VertexWeights = std::vector<std::pair<uint16_t, float>>;  // (bone index, weight), weights sum to 1

struct ModelPart {
    // Positions and normals are in root space at the reference pose. skin/toRoot of the source part are not
    // meaningful any more; uvSets, colors, triangles and material are as extracted.
    MeshPart mesh;
    std::vector<VertexWeights> weights;  // per vertex
    std::string source;                  // file the part came from (diagnostics)
};

struct ASH_API SkinnedModel {
    std::vector<SkelBone> bones;  // parents precede children
    std::vector<ModelPart> parts;
    int findBone(const std::string& name) const;  // case-insensitive, -1 if absent
};

// Reference pose (spec §11.2): bones are visited parents first.
//  - A bone used by a skin whose frame is known gets the skin's bind pose: frame · inverse(boneFromMesh).
//  - The first bone of a skin whose frame is not yet known fixes that frame so that the bone sits at
//    parentRef · storedLocal (continuity at the joint).
//  - Any other bone gets parentRef · storedLocal.
// Skinned vertices are then evaluated at the reference pose (linear blend), so every part shares one pose.
class ASH_API SkinnedModelBuilder {
public:
    // Every NiNode reachable from the file's roots becomes a bone, except RootCollisionNode subtrees.
    void setSkeleton(const NifFile& nif, const std::string& source = {});

    struct AddOptions {
        // Empty: rigid shapes attach to the deepest node on their own path whose name is a skeleton bone,
        // using the transforms below that node (creature files: the skeleton is the same file).
        // Set: rigid shapes attach to this bone with the whole chain of their own file, including the file's
        // root transform (separate body part files, spec §11.1).
        std::string attachBone;
        bool mirrorX = false;         // mirror x in the part frame (left-side body parts, spec §11.1)
        bool includeHidden = false;   // hidden shapes (shadow meshes, placeholders) are skipped by default
        // When set and the file has shapes whose names start with it (case-insensitive), only those are added.
        // Skinned files that hold several slots name their shapes "Tri <attach node>" (spec §11.1).
        std::string shapePrefix;
    };
    void addMeshes(const NifFile& nif, const AddOptions& opts, const std::string& source = {});
    // The same for parts already taken from their file (an art pack's, in their own file's space).
    void addParts(std::vector<MeshPart> parts, const AddOptions& opts, const std::string& source = {});

    SkinnedModel build(std::vector<std::string>* warnings = nullptr) const;

private:
    struct Pending {
        MeshPart part;
        std::string source;
        int attachBone = -1;   // rigid parts
        Transform attachLocal; // rigid parts: attach-bone space ← shape space
        bool mirrorX = false;
        std::vector<int> skinBones;  // skinned parts: skeleton bone per skin bone (-1 if unknown)
    };
    std::vector<SkelBone> bones_;
    std::vector<Pending> pending_;
    std::vector<std::string> warnings_;
};

}  // namespace ash::nif
