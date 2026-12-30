// The parsed animation file and rest skeleton shared by every clip of one skeleton.
#pragma once

#include "ash/nif/NifAnimation.h"
#include "ash/nif/NifSkeleton.h"

struct FSkeletonAnim
{
	ash::nif::Animation Anim;
	ash::nif::SkinnedModel Rest;
	std::vector<ash::nif::MeshPart::Bend> Bends;  // of a creature's model, in the order of its shapes (keys only)
};
