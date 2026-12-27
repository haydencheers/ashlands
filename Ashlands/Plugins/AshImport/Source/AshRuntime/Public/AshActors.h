// People and creatures built at runtime from the player's files (docs/architecture.md §6 step 5): skinned meshes
// filled straight into render data (the engine's own builders are editor-only), animation clips sampled from the KF
// files, and a pose component that plays them. Gameplay code goes through AshAnim, which also plays the importer's
// UAnimSequence assets, so both kinds of actor behave the same.
#pragma once

#include "CoreMinimal.h"
#include "Components/PoseableMeshComponent.h"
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
	float Length = 0.f;
	int32 Frames = 0, Bones = 0;
	TArray<FTransform> Keys;  // (Frames + 1) x Bones, bone space
	TArray<FNotify> Notifies;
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
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	void Pose();
	void FireNotifies(float From, float To);
	UPROPERTY() TObjectPtr<UAshClip> Current;
	float Time = 0.f;
	bool bLooping = true;
	// The pose shown when the clip changed, blended out over Fade seconds so clips do not snap.
	double NextCry = 0.0;  // platform seconds: idle moans are spaced out
	TArray<FTransform> FadeFrom;
	float Fade = 0.f;
};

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

// Spawns the actor a reference places (NPC, creature, or a leveled list's pick), with idle, wandering, combat,
// footsteps and collision. Returns null if nothing could be built.
ASHRUNTIME_API AActor* AshSpawnActor(UWorld* World, const ash::esm::CellRef& Ref, const ash::esm::BaseObject& Base, const ash::esm::Cell& Cell,
	const FString& CellName);
