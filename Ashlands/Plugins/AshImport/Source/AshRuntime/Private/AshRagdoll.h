// A limp body in the engine's own physics: one solid piece for each joint and the bone after it, held together by joints that turn only so far. People and
// beasts are put together while the game runs and have no physics asset, so the pieces are made here, when somebody dies, and are gone when they lie still.
#pragma once

#include "CoreMinimal.h"
#include "AshLimp.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/ConstraintInstance.h"
#include "UObject/StrongObjectPtr.h"

class UBodySetup;

struct FAshRagdollBone
{
	int32 Parent = -1;
	FVector At = FVector::ZeroVector;  // in the world
	FQuat Turn = FQuat::Identity;
	TArray<FVector> Ends;              // in the world: where the bones after it begin, or its own tip
	float Thick = 5.f, Mass = 2.f;
	// As the skeleton stands: this bone and the one before, its direction, and about what it turns to the front and outwards.
	FQuat Stand = FQuat::Identity, StandBefore = FQuat::Identity;
	FVector Along = FVector::UpVector, ToFront = FVector::RightVector, ToSide = FVector::ForwardVector;
	FAshJointRange Range;
	bool bHinge = false;               // an elbow, a knee
	bool bBeast = false;
	float Floats = 1.f;                // its weight in water: above 1 it rises
};

class FAshRagdoll
{
public:
	~FAshRagdoll() { End(); }
	bool Make(UPrimitiveComponent& Owner, const TArray<FAshRagdollBone>& Bones);
	void End();
	bool IsMade() const { return Pieces.Num() > 0; }
	FVector At(int32 Joint) const;
	FQuat Turn(int32 Joint) const;
	void Push(const FVector& Speed);  // what is highest gets all of it
	void Lift(int32 Joint, double By);
	void Hold(int32 Joint, const FVector& Hand);
	void Hand(const FVector& At) { HandAt = At; }
	void LetGo();
	int32 Holds() const { return Held; }
	void Step(float Seconds, float Surface);  // Surface: the water's height
	double Lean() const;              // degrees from upright of the first piece: 90 on its side
	void Halt(bool bHalt);            // menus stop the world
	void Tell(const TArray<FString>& Names) const;  // Ash.RagdollTell: how far each joint is turned, and how far it may
	bool Quiet() const { return Held < 0 && Still > 0.4f; }

private:
	void Wake();
	void Roll(float Fast, float Hop); // over the long way of the trunk, onto a side, and off its legs, which would hold it upright
	void Heavy(float Slow, float Turns);
	TArray<TUniquePtr<FBodyInstance>> Pieces;
	TArray<TStrongObjectPtr<UBodySetup>> Shapes;
	TArray<FConstraintInstance*> Joints;
	TArray<int32> JointsOf;           // the piece each of them holds
	TArray<FVector> Speeds, Spins;    // while halted
	TArray<FTransform> Last;          // where they were when the world went
	int32 Held = -1;
	float Own = 1.f;                  // what the held piece weighs by itself
	FVector HandAt = FVector::ZeroVector;
	float Down = 0.f, Still = 0.f;    // s since something touched the ground, and since all of it is still
	bool bHalted = false;
	float Tall = 0.f;                 // how high it stood
	int32 Nudges = 0;
	float Since = 0.f, Wildest = 0.f, Stiff = 0.f;
	TArray<float> Floats, Thick;
	FQuat Stand = FQuat::Identity;    // of the first piece, as the skeleton stands
	bool bBeast = false, bWet = false, bOver = false;  // bOver: it has been on its side
	float Side = 1.f;                 // to which it falls
};
