// Things that move by their own file: gears and engines that always turn, and levers, doors of machines and falling rocks that a script
// moves with PlayGroup and LoopGroup (ash/nif/NifMoving.h). Such a model is built in pieces, one for each node that moves, and
// UAshMovingComponent moves the pieces. Banners, silt striders and shapes that change (ash/nif/NifBending.h) stay one mesh: a table of
// where every point is at each moment goes to the graphics card, which moves them (materials M_AshMove*), and the component only says
// from when to when, as the clips change.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ash/nif/NifBending.h"
#include "ash/nif/NifMoving.h"

#include <memory>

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
	std::shared_ptr<const ash::nif::Bending> Bend;  // then there is one piece, and Moves has only the clips and sounds
	bool bCloth = false;                             // hangs, stirs and flies by the weather: "Idle", "Idle2", "Idle3"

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
	// How many of its pieces are to be seen now, and how many there are.
	FIntPoint Seen() const;
	const FAshMovingModel* GetModel() const { return Model; }
	bool Bends() const { return Model && Model->Bend; }
	// Whether someone is where one of its moving pieces is now (blades, spikes).
	bool Touches(const AActor& Who) const;

	static double Spent;  // seconds, over all of them (Ash.Moving)
	static int32 Steps;

private:
	void Start(const FString& Name, int32 Loops, bool bFromLoop);
	void Finish();
	void Pose();
	void Bend(float Start, float Length, bool bRound, float Ahead = 0.f);  // tells the graphics card what to go through from now on
	FString ByWeather() const;  // what a banner that no script moves does next

	const FAshMovingModel* Model = nullptr;  // kept by UAshAssetSubsystem
	struct FHung
	{
		int32 Node;
		TWeakObjectPtr<UStaticMeshComponent> Seen, Solid;
		TArray<TWeakObjectPtr<class UMaterialInstanceDynamic>> Skins;  // of what fades
		float Shown = -1.f;
	};
	TArray<FHung> Hung;
	double Clock = 0.0;
	float At = 0.f;            // on the file's own time line
	float From = 0.f, To = 0.f;
	bool bRunning = false, bLoops = false;
	int32 LoopsLeft = -1;      // -1: for ever
	bool bTail = false;       // past the part that goes round, on to the end of it
	FString Now, Next;
	int32 NextLoops = -1;
	bool bTold = false;        // by a script
	bool bHeard = false;       // it has sounds, so it is looked at often
	double RoundFrom = 0.0;    // world seconds at which what the graphics card goes through began
	float RoundAt = 0.f, RoundFor = 0.f;  // from where on the time line, and how long
	bool bAround = false;
};
