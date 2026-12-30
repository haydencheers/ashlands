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
        // Coming and going (NiVisController on it, NiAlphaController on its surface): when it is there, and how solid it looks.
        struct Look {
            bool cycles = false;
            float frequency = 1, phase = 0, start = 0, stop = 0;
            float at(float clipTime, double clock) const;
        };
        Look showBy, fadeBy;
        std::vector<NiVisData::VisKey> shown;
        KeyGroup<float> fade;
        bool alive() const { return !track.empty() || !shown.empty() || !fade.keys.empty(); }
    };
    std::vector<Node> nodes;
    std::vector<int> nodeOf;        // for each of the parts given: the node that carries it, -1 when nothing does
    std::vector<AnimClip> clips;    // from anywhere in the file, not only its root
    std::vector<AnimEvent> sounds;  // "Sound: <id>", in order of time
    bool any() const { return !nodes.empty(); }
    const AnimClip* findClip(const std::string& name) const;  // case-insensitive
    bool cyclesUnder(int node) const;  // it, or something it hangs from, turns for ever
    bool playsUnder(int node) const;   // it, or something it hangs from, follows the clips
    bool showsUnder(int node) const;   // it, or something it hangs from, comes and goes
};

// The clips the file names, from anywhere in it, and its sounds.
ASH_API void namedClips(const NifFile& nif, std::vector<AnimClip>& clips, std::vector<AnimEvent>& sounds);
// The keys that move a node, if it has any that run: those that turn for ever, and with bClips those a clip plays.
ASH_API void readTrack(const NifFile& nif, const NiAVObject& av, bool clips, Moving::Node& node);
// Keys of one number at a time; fallback without keys.
ASH_API float sampleKeys(const KeyGroup<float>& keys, float t, float fallback);

// The parts must come from extractMeshes with the same file and options.
ASH_API Moving movingParts(const NifFile& nif, const std::vector<MeshPart>& parts, const ExtractOptions& opts);

// How far each node has gone from where the parts were read: applied to a part as extractMeshes gives it.
ASH_API std::vector<Transform> movedBy(const Moving& m, float clipTime, double clock);
// How much of each node is to be seen: 0 not there, 1 whole.
ASH_API std::vector<float> seenAs(const Moving& m, float clipTime, double clock);

}  // namespace ash::nif
