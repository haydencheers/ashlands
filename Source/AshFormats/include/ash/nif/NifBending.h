// Things that bend by their own file: banners and silt striders (skins on nodes with keys), shapes that change into others. Every point
// of such a model is worked out for a row of moments, and the graphics card goes through the rows (AshMoving.h). spec/nif.md §14.
#pragma once

#include "ash/Export.h"

#include <string>
#include <vector>

#include "ash/nif/NifMoving.h"

namespace ash::nif {

struct ASH_API Bending {
    bool cycles = false;            // goes round for ever by its own clock; else its time line holds the named clips
    float start = 0, length = 0;    // of the time line, seconds
    int frames = 0;                 // moments, evenly from start to its end
    int points = 0;                 // of all parts that are drawn, one after another
    std::vector<int> firstOf;       // for each of the parts given: its first point, -1 for what is not drawn
    std::vector<Vec3> moves;        // frames x points: how far each has gone from where extractMeshes puts it
    std::vector<Vec3> normals;      // the same, as they are then
    std::vector<float> reach;       // of each moment: how far any point has gone
    std::vector<AnimClip> clips;
    std::vector<Transform> perch;   // of a bow: where the arrow lies on it (its ArrowBone), at each moment
    std::vector<AnimEvent> sounds;
    bool any() const { return frames > 1; }
    const AnimClip* findClip(const std::string& name) const;  // case-insensitive
    float furthest(float time) const;  // of any point at a time of the time line, units
};

// The parts must come from extractMeshes with the same file and options, for a placed object. Empty for a model that does not bend:
// pieces that only turn are cheaper moved whole (NifMoving.h).
ASH_API Bending bendingParts(const NifFile& nif, const std::vector<MeshPart>& parts, const ExtractOptions& opts, float framesPerSecond = 15, int mostFrames = 320, bool held = false);
// held: a bow or crossbow. Whoever holds it tells it the time, from 0 when it is drawn from the back.

}  // namespace ash::nif
