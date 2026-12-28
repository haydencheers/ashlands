// Rounds what is clearly meant to be round (a pillar, an arch, a dome) in a model of few triangles, when it is loaded.
// Rules of our own (I); the curved faces are point-normal triangles (Vlachos, Peters, Boyd and Mitchell, 2001).
//  - only a line that turns the same way at corner after corner, by much the same angle, far enough altogether, is bent.
//    A flat top, a railing, a wall, a slight slope or a rock keeps every edge straight;
//  - the original corners stay where they are, so the model keeps its size and its place against others;
//  - an open border stays straight, so a neighbouring model that meets it leaves no gap;
//  - edges two shapes share bend the same for both, so nothing opens up between them;
//  - texture coordinates, colours and normals run evenly between the original ones.
#pragma once

#include "ash/Export.h"
#include "ash/nif/NifScene.h"

#include <vector>

namespace ash::nif {

struct SmoothOptions {
    float hardAngle = 50.f;    // degrees between two faces from which their edge is a hard one, however it is shaded
    float roundLine = 50.f;    // the most a round line turns at a corner
    float leastTurn = 8.f;     // and the least
    int leastTurns = 3;        // corners in a row
    float leastArc = 80.f;     // degrees they turn altogether
    float furthest = 0.10f;    // how far a surface may leave the original, as a part of the edge's length
};

// The parts belong to one model and are changed in place. Returns false, and changes nothing, when there is nothing to round.
ASH_API bool smoothModel(std::vector<MeshPart>& parts, const SmoothOptions& options = {});

}  // namespace ash::nif
