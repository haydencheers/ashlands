// Soft joints. In the original a person's arm is a piece for the upper arm and one for the forearm, each stiff on one bone: bent, they turn through one
// another like a doll's. Here whatever is near a joint goes with both bones, the more with the one the nearer to it, and by the same rule in both pieces,
// so that what lay together stays together. A rule of our own.
#pragma once

#include "ash/Export.h"
#include "ash/nif/NifSkeleton.h"

namespace ash::nif {

struct JointOptions {
    float reach = 7.f;    // so far to each side of a joint, in the data's units (1.4 cm), at most
    float share = 0.35f;  // and at most this part of the shorter of the two bones
};

// Changes the weights of stiff pieces on the limbs, hips and shoulders (and tails); skins, heads and what is held stay. How many pieces it changed.
ASH_API int softenJoints(SkinnedModel& model, const JointOptions& options = {});

}  // namespace ash::nif
