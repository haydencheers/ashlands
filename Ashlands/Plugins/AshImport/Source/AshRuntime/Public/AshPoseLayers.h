// What is laid over a clip to make a person move less stiffly: legs that go on walking under a blow, a head that turns
// to look, feet that meet the ground they stand on. Our own additions (I); the clips are the player's own files.
#pragma once

#include "CoreMinimal.h"
struct FReferenceSkeleton;

struct ASHRUNTIME_API FAshPoseLayers
{
	void Find(const FReferenceSkeleton& Skeleton);  // the bones, by name
	bool HasLegs() const { return Pelvis > 0 && Spine > 0; }
	bool HasHead() const { return Head > 0 && Neck > 0; }
	bool HasFeet() const { return HasLegs() && Side[0].Foot > 0 && Side[1].Foot > 0; }

	// All in and out: transforms of each bone relative to its parent.
	// The lower body of Gait under the upper body of Pose; the chest keeps the way it faces in Pose.
	void Legs(TArray<FTransform>& Pose, const TArray<FTransform>& Gait, float Weight) const;
	// The left arm of Held, whatever the rest does (a torch).
	void Arm(TArray<FTransform>& Pose, const TArray<FTransform>& Held, float Weight, const FVector& Shift = FVector::ZeroVector) const;  // Shift: of the shoulder, in the body's axes
	// Degrees to the right and up.
	void Look(TArray<FTransform>& Pose, float Yaw, float Pitch) const;
	// Lift: how much higher the ground is under each foot (left, right) than under the person. Slope: its normal there.
	void Feet(TArray<FTransform>& Pose, const float Lift[2], const FVector Slope[2], float Weight) const;

	FTransform InBody(const TArray<FTransform>& Pose, int32 Bone) const;
	// 1 for someone upright, 0 for one who sits, kneels or lies.
	float Upright(const TArray<FTransform>& Pose) const;

	struct FSide { int32 Thigh = INDEX_NONE, Calf = INDEX_NONE, Foot = INDEX_NONE; };
	FSide Side[2];
	int32 Pelvis = INDEX_NONE, Spine = INDEX_NONE, Neck = INDEX_NONE, Head = INDEX_NONE;

private:
	void Turn(TArray<FTransform>& Pose, int32 Bone, const FQuat& By) const;  // about the bone's own place, in the body's axes
	TArray<int32> Parents;
	TArray<bool> Lower, LeftArm;
	float Standing = 0.f;  // the pelvis over the feet at rest
	float FootRest = 0.f;
};
