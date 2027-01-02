// The hide of a beast, to lay things on, and a saddle laid on it (docs/plan-mounts.md). The saddle is no model: it is shaped from the back it lies on, a
// little thicker, and bends with the same bones as the skin under it. So it fits any beast, and there is never a gap nor anything sticking through.
#pragma once

#include "CoreMinimal.h"
#include "Components/PoseableMeshComponent.h"
#include "AshSaddle.generated.h"

class UAshPoseComponent;
struct FAshSeat;

// A spot on the hide: three corners of it and how much of each.
struct FAshHideSpot
{
	int32 Corner[3] = {INDEX_NONE, INDEX_NONE, INDEX_NONE};
	float Share[3] = {0.f, 0.f, 0.f};
	double Far = -1.0;  // from where one looked
	bool IsValid() const { return Corner[0] != INDEX_NONE; }
};

// As the beast stands in its file, cm, at size 1; beasts face -Y.
class FAshHide
{
public:
	bool Read(const UAshPoseComponent* Beast);
	// Where a line from within comes out of the body: the last of the shells that lie close together, and not a limb beyond them.
	FAshHideSpot Out(const FVector& From, const FVector& Way, double AtMost = 0.0) const;  // AtMost: the last one not beyond it, if there is any
	FVector Rest(const FAshHideSpot& S) const;
	// The bones as they are now, and a spot moved by them.
	void Bones(const UAshPoseComponent* Beast, TArray<FMatrix44f>& To) const;
	FVector Now(const FAshHideSpot& S, const TArray<FMatrix44f>& By) const;
	void Weights(const FAshHideSpot& S, TMap<int32, float>& To) const;
	// The lowest of it at the start of a clip, cm at size 1: what it stands on.
	double Lowest(const class UAshClip& Clip) const;
	// The lowest of it now, in the world.
	FVector LowestNow(const UAshPoseComponent* Beast) const;
	// How far ahead of its origin the hide comes in these moments of a clip, cm at size 1; only what is before it, no wings held out.
	double Ahead(const class UAshClip& Clip, float From, float To, double Beside) const;

private:
	void Bones(const TArray<FTransform>& Local, TArray<FMatrix44f>& To) const;
	TWeakObjectPtr<const class USkeletalMesh> Of;
	TArray<FVector3f> Points;
	TArray<uint32> Index;
};

UCLASS()
class ASHRUNTIME_API UAshSaddleComponent : public UPoseableMeshComponent
{
	GENERATED_BODY()
public:
	UAshSaddleComponent();
	// Puts one on the beast, if it has none.
	static UAshSaddleComponent* PutOn(AActor* Beast);
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	static constexpr float kThick = 3.5f;  // cm, of the seat

private:
	UPROPERTY() TObjectPtr<class USkeletalMesh> Loose;   // the reins over the saddle
	UPROPERTY() TObjectPtr<class USkeletalMesh> InHand;  // and in the rider's hands
	TWeakObjectPtr<UAshPoseComponent> Under;
};
