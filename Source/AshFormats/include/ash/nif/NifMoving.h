// Things that move by their own file (spec/nif.md §12): levers, machines, gears, falling rocks. Which shapes hang from a node with
// keys, and where they are at a given time. Bent shapes (skins: banners) are not covered.
#pragma once

#include "ash/Export.h"

#include <string>
#include <vector>

#include "ash/nif/NifAnimation.h"

namespace ash::nif {

struct ASH_API Moving {
    struct Node {
        int parent = -1;      // before the node itself in the list
        Transform rest;       // as stored, in its parent
        AnimTrack track;      // empty: it only goes along
        bool cycles = false;  // turns for ever by its own clock; else it follows the named clip
        float frequency = 1, phase = 0;
    };
    std::vector<Node> nodes;
    std::vector<int> nodeOf;        // for each of the parts given: the node that carries it, -1 when nothing does
    std::vector<AnimClip> clips;    // from anywhere in the file, not only its root
    std::vector<AnimEvent> sounds;  // "Sound: <id>", in order of time
    bool any() const { return !nodes.empty(); }
    const AnimClip* findClip(const std::string& name) const;  // case-insensitive
    bool cyclesUnder(int node) const;  // it, or something it hangs from, turns for ever
    bool playsUnder(int node) const;   // it, or something it hangs from, follows the clips
};

// The parts must come from extractMeshes with the same file and options.
ASH_API Moving movingParts(const NifFile& nif, const std::vector<MeshPart>& parts, const ExtractOptions& opts);

// How far each node has gone from where the parts were read: applied to a part as extractMeshes gives it.
ASH_API std::vector<Transform> movedBy(const Moving& m, float clipTime, double clock);

}  // namespace ash::nif
