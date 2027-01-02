// Rounder bodies. A forearm of the original is a tube of five or six sides, lit as if it were round. Here each of its edges is cut in two and the middle moved
// out to where the light says the surface is (the middle of a point-normal triangle's edge: Vlachos, Peters, Boyd and Mitchell, 2001), so that the outline is
// round as well. Skin, clothes and armour alike: in the original a piece of armour stands in the place of the limb, so all go by one rule and fit as they did.
//  - no corner of the original moves; an edge that was made sharp stays sharp and straight;
//  - where two pieces meet edge to edge, both bend alike and are lit as one.
#pragma once

#include "ash/Export.h"
#include "ash/nif/NifSkeleton.h"

namespace ash::nif {

struct FleshOptions {
    float sharp = 40.f;    // degrees between the light's directions on both sides from which an edge is a sharp one
    float most = 0.15f;    // how far a middle may move, as a part of its edge's length (a tube of six sides: 0.13)
};

// For a model whose weights are settled (after softenJoints). Each triangle becomes four. What is held stays. False if
// there was nothing to do.
ASH_API bool roundFlesh(SkinnedModel& model, const FleshOptions& options = {});

}  // namespace ash::nif
