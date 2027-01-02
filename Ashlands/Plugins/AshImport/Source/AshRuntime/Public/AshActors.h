// People and creatures built at runtime from the player's files (docs/architecture.md §6 step 5): skinned meshes
// filled straight into render data (the engine's own builders are editor-only), animation clips sampled from the KF
// files, and a pose component that plays them. Gameplay code goes through AshAnim, which also plays the importer's
// UAnimSequence assets, so both kinds of actor behave the same.
#pragma once

#include "CoreMinimal.h"
#include "AshLimp.h"
#include "Components/PoseableMeshComponent.h"
#include "AshPoseLayers.h"
#include "AshActors.generated.h"

class UWorld;
class AActor;
class USkeletalMesh;
class USkinnedMeshComponent;
namespace ash::esm { struct BaseObject; struct CellRef; struct Cell; }

// One animation group sampled at 30 frames a second for one skeleton, root motion removed (spec/nif.md §12).
UCLASS()
class ASHRUNTIME_API UAshClip : public UObject
{
	GENERATED_BODY()
public:
	struct FNotify { float Time = 0.f; uint8 Kind = 0; float Volume = 1.f, Pitch = 1.f; };
	FString Named;         // its group in the data
	float Length = 0.f;
	int32 Frames = 0, Bones = 0;
	TArray<FTransform> Keys;  // (Frames + 1) x Bones, bone space
	int32 Root = 0;           // the bone that moved the body along; 0: none
	float Begins = 0.f;       // s on the time line of the file
	float Since = 0.f;        // s from where its group begins to where it begins
	TArray<FVector2f> Loaded; // of a group that shoots, on that same time line: from when to when an arrow lies on the bow
	int32 Shapes = 0;
	TArray<float> ShapeKeys;  // (Frames + 1) x Shapes: how far each shape of a creature's model is taken
	TArray<FNotify> Notifies;
	float Speed = 0.f;     // cm/s the clip was made for, at scale 1
	bool bGait = false;    // walking, running, sneaking: one leg after the other, starting with the same one
};

// A skinned mesh posed by UAshClip.
UCLASS()
class ASHRUNTIME_API UAshPoseComponent : public UPoseableMeshComponent
{
	GENERATED_BODY()
public:
	UAshPoseComponent();
	void Play(UAshClip* Clip, bool bLoop);
	void Seek(float Seconds);
	float Rate = 1.f;  // playing speed, until the next Play
	bool bSilent = false;  // no footstep or other sounds from the clip's keys
	float GetTime() const { return Time; }
	const UAshClip* Playing() const { return Current; }
	// A person: looks about, sets their feet on the ground, walks on under a blow (AshPoseLayers.h).
	bool bPerson = false;
	// A beast that is longer than it is high leans as the ground under it does; level, it stood with two feet in the air on any slope.
	bool bLeans = false;
	FVector2D Leans = FVector2D::ZeroVector;  // degrees: nose up, right side up
	TOptional<FAshSeat> Seat;  // sits on a beast: whoever has put them there moves them (AshRide.h)
	const UAshClip* ByClock = nullptr;  // this movement goes by the world's clock: dancers are in step, and stay so
	UPROPERTY() TObjectPtr<UAshClip> Holding;  // what the left arm does all the while: holds a torch
	float ArmWeight() const { return Holds; }  // (tests)
	// Where the soles are (cm, in the mesh) while one stands as in this clip. The model at rest is no measure: an Argonian's feet hang
	// lower there, and they stood in the air (the owner, 1 January 2027). None: the clip named before, for another body.
	float Stand(const UAshClip* Clip = nullptr);
	float LowestFoot(const TArray<FTransform>& At) const;
	UPROPERTY() TObjectPtr<const UAshClip> Stands;
	float Sole = 0.f;
	void InLeftHand(UStaticMeshComponent* Torch, const UAshClip* Clip);  // through the fist, and upright
	FQuat Upright(const UAshClip* Clip, FName Bone) const;  // how a thing on this bone is turned to stand upright while the arm is held as in the clip
	// The left arm as at the end of this clip, moved a little, whatever the rest does (the shield before one's own eyes). Not for people: theirs is Holding.
	void Hold(UAshClip* Clip, float Weight, const FVector& Shift) { Held = Clip; Holds = Weight; HoldShift = Shift; HoldAt = 1.f; }
	// How often the body went back and forth from one frame to the next: steps, turns, and changes of clip within a tenth of a
	// second. The eye sees it as a blur (D38, D140). Counted once a test has asked.
	int32 Shakes = 0;
	static bool bCountShakes;
	UPROPERTY() TObjectPtr<UAshClip> Gait;  // for the legs of one who moves while another clip plays
	float LookYaw() const { return Yaw; }   // degrees right of ahead (tests)
	float LegWeight() const { return Under; }
	float FootLift(int32 Side) const { return Lift[Side]; }
	// As the graphics card is told, not as we mean it (tests).
	float MouthOpen() const { return Mouth && MorphTargetWeights.IsValidIndex(MouthAt) ? MorphTargetWeights[MouthAt] : 0.f; }
	float EyesShut() const { return Eyes && MorphTargetWeights.IsValidIndex(EyesAt) ? MorphTargetWeights[EyesAt] : 0.f; }
	bool HasFace() const { return Mouth && Eyes; }
	// How far the body strays from its place over the clip that plays, cm along the ground (tests).
	float Strays() const
	{
		float Most = 0.f;
		for (int32 F = 0; Current && Current->Root > 0 && F <= Current->Frames; ++F) Most = FMath::Max(Most, float(FVector::Dist2D(Current->Keys[F * Current->Bones + Current->Root].GetLocation(), Current->Keys[Current->Root].GetLocation())));
		return Most;
	}
	float EndSize(int32 Bone) const { return Current && Bone < Current->Bones ? float(Current->Keys[Current->Frames * Current->Bones + Bone].GetScale3D().X) : 1.f; }  // of a bone at the end of the clip (tests)
	float BentBy() const { float Sum = 0.f; for (const float W : Bent) Sum += FMath::Abs(W); return BendAt.IsEmpty() ? -1.f : Sum; }  // (tests)
	virtual void SetSkinnedAssetAndUpdate(USkinnedAsset* NewMesh, bool bReinitPose = true) override;
	// The engine would work out every body again each frame, new pose or not; Pose() does so when there is one.
	virtual bool ShouldUpdateTransform(bool bLODHasChanged) const override { return bLODHasChanged || !bPosed; }
	bool bPosed = false;
	// About the bones as they are now. The engine takes the box of the mesh as it was built: a cliff racer in flight, whose dead body lay outside
	// of it and was not drawn when one looked down at it (the owner, 31 December).
	virtual FBoxSphereBounds CalcBounds(const FTransform& To) const override;
	int32 BonesOutside(bool bEngine = false) const;  // of the box it is drawn by (tests)
	mutable TWeakObjectPtr<const USkinnedAsset> PadOf;
	mutable float Pad = 0.f;  // how far the flesh reaches beyond the bones
	// Limp: lies as it was dragged and dropped, whatever its last movement was (AshLimp.h). Until it plays another.
	void Lie(const FAshSlack& As);
	uint64 LiedAt = 0;  // in which frame it was last laid down
	bool IsLimp() const { return Lies.Turns.Num() > 0; }
	// The bones a limp body is made of, before they are turned: those at the end of its last movement.
	TArray<FTransform> LieLocals() const;
	float PoseEvery() const;
	float SincePose = 1.f;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	FAshSlack Lies;
	void CountShakes(float DeltaTime);
	FVector ShakeAt = FVector::ZeroVector, ShakeStep = FVector::ZeroVector;
	float ShakeYaw = 0.f, ShakeTurn = 0.f, SinceClip = 1.f;
	UPROPERTY() TObjectPtr<UAshClip> ShakeClip;
	void Pose();
	void FireNotifies(float From, float To);
	UPROPERTY() TObjectPtr<UAshClip> Current;
	float Time = 0.f;
	bool bLooping = true;
	// The pose shown when the clip changed, blended out over Fade seconds so clips do not snap.
	double NextCry = 0.0;  // platform seconds: idle moans are spaced out
	TArray<FTransform> FadeFrom, Base, Stride;  // Base: the clips alone, before anything is laid over them
	float Fade = 0.f, FadeLong = 0.2f;
	UPROPERTY() TObjectPtr<UAshClip> Old;  // the clip before, still running while it fades out
	float OldTime = 0.f, OldRate = 1.f;
	friend class FAshHide;
	void Lean(float DeltaTime);
	FVector2D LeanTo = FVector2D::ZeroVector;
	float LeanDown = 0.f, LeanDownTo = 0.f, LeanIn = 0.f;
	static void Sample(const UAshClip& Clip, float At, TArray<FTransform>& Out);
	bool IsSeen() const;
	void Live(float DeltaTime);
	void Face(float DeltaTime, bool bStill);
	void ShowFace();
	TArray<int32> BendAt;           // where each shape of the movements is among the mesh's; none for people
	TArray<float> Bent, BentFrom;   // as shown; as they were when the clip changed
	void Bend();
	UPROPERTY() TObjectPtr<class UMorphTarget> Mouth;
	UPROPERTY() TObjectPtr<class UMorphTarget> Eyes;
	int32 MouthAt = 0, EyesAt = 0;  // their places in the mesh's list
	float Open = 0.f, Shut = 0.f, NextBlink = FMath::FRandRange(0.5f, 5.f);
	FAshPoseLayers Layers;
	float IdleRate = 1.f;
	float Yaw = 0.f, Pitch = 0.f, Attention = 0.f;
	bool bAttends = true;
	FVector WasAt = FVector::ZeroVector;
	float Pace = 0.f, Under = 0.f, StrideTime = 0.f;
	UPROPERTY() TObjectPtr<UAshClip> Held;  // still while the arm comes down
	float Holds = 0.f, HoldAt = 0.5f;
	FVector HoldShift = FVector::ZeroVector;
	float Lift[2] = {0.f, 0.f}, Ground = 0.f;
	FVector Slope[2] = {FVector::UpVector, FVector::UpVector};
};

// Rugs and the like: the original marks them as nothing to walk into, so people stood up to the ankles in them. Feet feel them; nothing else does.
namespace AshRugs
{
	void Lay(class UStaticMeshComponent* Piece);  // does nothing for what is not thin, broad and level
	float Top(const FVector& Under, float Highest);  // the top of the one that lies over this point, at most so much higher; else Under's own height
}

namespace AshAnim
{
	// Clip is a UAshClip or a UAnimSequence.
	ASHRUNTIME_API void Play(USkinnedMeshComponent* Mesh, UObject* Clip, bool bLoop);
	ASHRUNTIME_API void SeekEnd(USkinnedMeshComponent* Mesh, UObject* Clip);
	ASHRUNTIME_API float Length(const UObject* Clip);
	ASHRUNTIME_API void Seek(USkinnedMeshComponent* Mesh, float Seconds);
	ASHRUNTIME_API float Position(const USkinnedMeshComponent* Mesh);
	// The person in the open conversation: the one actor a menu does not freeze.
	ASHRUNTIME_API bool Talking(const AActor* A);
}

// Redresses a person after something was taken from them or given back.
ASHRUNTIME_API void AshDress(AActor* A);
// What somebody puts on of all they have: the best piece for each place, armour by its rating and wear, clothes by their price; nothing
// broken, and nothing that their feet or head do not fit (B-031).
ASHRUNTIME_API TArray<FString> AshOutfit(class UAshReferenceComponent& Who);

// Spawns the actor a reference places (NPC, creature, or a leveled list's pick), with idle, wandering, combat,
// footsteps and collision. Returns null if nothing could be built.
ASHRUNTIME_API AActor* AshSpawnActor(UWorld* World, const ash::esm::CellRef& Ref, const ash::esm::BaseObject& Base, const ash::esm::Cell& Cell,
	const FString& CellName);
