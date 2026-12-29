// Things that move by their own file: gears and engines that always turn, and levers, doors of machines and falling rocks that a script
// moves with PlayGroup and LoopGroup (ash/nif/NifMoving.h). Such a model is built in pieces, one for each node that moves, and
// UAshMovingComponent moves the pieces. Banners (bent shapes) still hang still.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ash/nif/NifMoving.h"
#include "AshMoving.generated.h"

class UAshReferenceComponent;
class UAshReferenceState;
class UStaticMesh;
class UStaticMeshComponent;

struct FAshMovingModel
{
	struct FPiece
	{
		int32 Node = -1;                // -1: what stands still
		UStaticMesh* Seen = nullptr;    // drawn, walked through
		UStaticMesh* Solid = nullptr;   // walked into, not drawn
	};
	ash::nif::Moving Moves;
	TArray<FPiece> Pieces;              // the first is what stands still
	bool bCycles = false, bPlays = false;
};

UCLASS()
class ASHRUNTIME_API UAshMovingComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UAshMovingComponent();
	// Hangs the pieces on an actor whose root shows the piece that stands still.
	static void Dress(class AStaticMeshActor* A, const FAshMovingModel& Model);
	// PlayGroup and LoopGroup for a thing, loaded or not. When: 0 after what plays now, 1 at once, 2 at once from its loop.
	static void Play(UAshReferenceState& State, const UAshReferenceComponent& Ref, const FString& Group, int32 When, int32 Loops);

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	const FString& Group() const { return Now; }
	bool IsMoving() const { return bRunning; }  // by a clip
	float Turned() const { return float(Clock); }
	// The furthest any piece has gone from where the file puts it: cm, or as many degrees.
	float Furthest() const;
	// Whether someone is where one of its moving pieces is now (blades, spikes).
	bool Touches(const AActor& Who) const;

	static double Spent;  // seconds, over all of them (Ash.Moving)
	static int32 Steps;

private:
	void Start(const FString& Name, int32 Loops, bool bFromLoop);
	void Finish();
	void Pose();

	const FAshMovingModel* Model = nullptr;  // kept by UAshAssetSubsystem
	struct FHung { int32 Node; TWeakObjectPtr<UStaticMeshComponent> Seen, Solid; };
	TArray<FHung> Hung;
	double Clock = 0.0;
	float At = 0.f;            // on the file's own time line
	float From = 0.f, To = 0.f;
	bool bRunning = false, bLoops = false;
	int32 LoopsLeft = -1;      // -1: for ever
	FString Now, Next;
	int32 NextLoops = -1;
};
