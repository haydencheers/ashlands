// The dead go limp (docs/plan-new-play.md, 5): dragged by whichever part one took hold of, the rest trails after and comes to lie on whatever
// is under it. The joints are ash/character/Limp.h; this fits them to a skeleton, people's and beasts' alike, and gives the bones back.
#pragma once

#include "CoreMinimal.h"

#include "ash/character/Limp.h"

class UAshPoseComponent;
struct FReferenceSkeleton;

// How a limp body lies, for a save: the turn of every bone, and where the first joint is.
struct FAshSlack
{
	TArray<FQuat4f> Turns;
	FVector3f Root = FVector3f::ZeroVector;
	int32 RootBone = 0;
	friend FArchive& operator<<(FArchive& A, FAshSlack& S) { return A << S.Turns << S.Root << S.RootBone; }
};

// How far a bone may turn from the way it stands in the skeleton, seen from the bone before it: degrees, towards the front (less than nought: the
// back), outwards (inwards), and about itself.
struct FAshJointRange { float Back = -45.f, Front = 45.f, In = -45.f, Out = 45.f, Twist = 25.f; };

class ASHRUNTIME_API FAshLimpBody
{
public:
	// False: too few bones for it (a slaughterfish is fine, a scrib perhaps not).
	FAshLimpBody();
	~FAshLimpBody();
	FAshLimpBody(const FAshLimpBody&) = delete;
	FAshLimpBody& operator=(const FAshLimpBody&) = delete;
	bool Begin(const UAshPoseComponent& Body);
	// From now on in the engine's physics (AshRagdoll.h). Without it, or when it cannot be: by our own net of points.
	bool Start(UAshPoseComponent& Body);
	void Halt();  // while a menu is open
	void TakeHold(const FVector& Eye, const FVector& Way);  // of the joint nearest to where one looks
	void Hand(const FVector& At);
	float Surface = -1e9f;  // of the water where it is
	void Settled() { Age = -1.f; }  // no more allowance for the pose it began in
	void LetGo();
	void Push(const FVector& Speed);
	void Step(const UAshPoseComponent& Body, float Seconds);
	bool AtRest() const;
	FVector Held() const;
	FVector Middle() const;  // of the first joint: the hips
	// The bones, each relative to the one before it, for a body whose own place is To.
	FAshSlack Slack(const UAshPoseComponent& Body) const;
	int32 Joints() const { return Of.Num(); }
	double Stretch() const { return Net.stretch(); }
	double Moved() const { return Net.moved(); }
	// For Ash.LimpCheck.
	void StepOn(double Floor, float Seconds);
	double Mismatch(const UAshPoseComponent& Body, FString& Worst) const;
	double Beyond(FString& Worst) const;  // degrees that the worst joint is beyond its range, as the body was when it began
	double Lean() const;                  // degrees from upright of its hips, as the body was when it began
	double Bent() const;                  // degrees from the hips to the uppermost bone of the back
	FBox Extent(const UAshPoseComponent& Body) const;  // of its joints as it stands, in its own frame, cm: what of it is really there
	int32 Sunk(const UWorld* W, double& Deepest);  // how many joints are below the land, and how far (cm)
	void Agree();  // the joints with where the bones put them
	FString Tell(const UAshPoseComponent& Body) const;

private:
	TUniquePtr<class FAshRagdoll> Doll;
	FVector Place(int32 Joint) const;  // where a joint is now
	FQuat Kept(int32 Joint, const FQuat& Above, const FQuat& Turn) const;  // the turn of a joint brought back into its range
	TArray<int8> Bends;             // of a joint that is a hinge: 1 to the front, -1 to the back; 0: it is none
	TArray<FAshJointRange> Ranges;  // by joint
	TArray<FString> Names;
	TArray<FQuat> Stands;           // each bone in the skeleton as it stands
	TArray<FVector> Along, ToFront, ToSide;  // its direction there, and about what it turns towards the front and outwards
	float Age = 0.f;                // it begins in any pose, and is brought into the ranges within half a second
	TArray<FQuat> Turned() const;  // how far each joint has turned since it began
	std::vector<ash::character::Limp::Point> Places() const;  // where the joints are if the bones between them neither stretch nor turn over
	double Depth(const UWorld* W, const FVector& At, double Thick);  // below the land; nought or less: not
	void StayAbove(const UWorld* W);
	TWeakObjectPtr<UPrimitiveComponent> Land[2];  // that it lies on: two where cells meet
	int32 Over = -1;                              // 1: it began above the land, 0: below it or where there is none
	ash::character::Limp Net;
	TArray<int32> Of;             // the bone of each joint
	TArray<int32> JointOf;        // the joint of each bone; -1: goes with the bone before it
	TArray<TArray<int32>> Kids;   // joints further out, by joint
	TArray<int32> Up;             // the joint before
	TArray<FVector> From;         // where the joints began
	FVector Root = FVector::ZeroVector;  // of the first joint's bone, from the joint as it began: a cliff racer's is 2.5 m below the animal
	TArray<FQuat> Began;          // how their bones were turned then, in the world
};
