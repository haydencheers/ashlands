// Idling and wandering for imported actors (docs/importer.md "Walking", "Idles and turning"): idles (with
// occasional idle variants weighted by AI_W chances), then walks to a random point within WanderDistance of where
// it started, turning in place first and following the ground. Remastered behaviour, not the original AI (I).
#pragma once

#include "CoreMinimal.h"
#include "AshNav.h"
#include "Components/ActorComponent.h"
#include "AshWanderComponent.generated.h"

class USkinnedMeshComponent;

UCLASS(ClassGroup = (Ashlands), meta = (BlueprintSpawnableComponent))
class ASHRUNTIME_API UAshWanderComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UAshWanderComponent();

	UPROPERTY(EditAnywhere, Category = "Ash|Wander") TObjectPtr<UObject> Idle;
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") TObjectPtr<UObject> Walk;
	bool bForceRun = false, bForceSneak = false;  // script orders
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") TObjectPtr<UObject> Sneak;
	float SneakSpeed = 0.f;
	TWeakObjectPtr<AActor> Watch;  // whom an idle person turns to look at
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") TObjectPtr<UObject> Run;  // for keeping up
	float RunSpeed = 0.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") TObjectPtr<UObject> TurnLeft;
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") TObjectPtr<UObject> TurnRight;
	// Idle2..Idle9 (null where the skeleton has none) and their AI_W chances (percent weights).
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") TArray<TObjectPtr<UObject>> IdleVariants;
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") TArray<uint8> IdleChances;
	// Weight of a plain idle against the variant chances (I).
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") float PlainIdleWeight = 100.f;
	// Speed the walk clip was authored for, at actor scale 1 (cm/s); scaled by the actor's height scale.
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") float WalkSpeed = 0.f;
	// Radius around the start point (cm). 0: stay in place (idles still play).
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") float WanderDistance = 0.f;
	// Sea surface height (cm) for exterior actors; steps into water deeper than MaxWadeDepth are refused.
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") bool bHasWaterLevel = false;
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") float WaterLevel = 0.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") float MaxWadeDepth = 50.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") float MinIdleSeconds = 4.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") float MaxIdleSeconds = 12.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") float TurnRateDegrees = 120.f;
	// Model axis that faces forward, in actor space. Imported characters face -Y (spec/nif.md §11 after conversion).
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") float ForwardYawOffset = 90.f;

	// AI packages from scripts (AIWander, AITravel, AIEscort, AIFollow; spec/script-runtime.md). Straight-line walking: an
	// actor blocked for StuckSlipSeconds slips past the obstacle so scripted sequences never stall (no pathfinding yet, I).
	enum class EPackage : uint8 { Wander, Travel, Escort, Follow };
	void AiWander(float Range, float DurationSeconds = 0.f);
	TArray<FVector> Round;   // places their record sends them to one after another, again and again, as long as no script has other orders
	bool bInStep = false;    // dancers: all by the same clock
	bool bRests = false;     // stands for a while before each round
	int32 RoundsWalked = 0;  // places reached (tests)
	void WalkBack(const FVector& To);  // a walk there, and then what they always do: no order
	void AiTravel(const FVector& Dest);
	void AiEscort(AActor* Who, const FVector& Dest);
	// End: where the following is meant to lead (zero: nowhere); arriving finishes the package.
	// EndCell: the place End is in, for orders that name one (AiFollowCell); they do not end anywhere else (D125).
	void AiFollow(AActor* Who, float DurationSeconds, const FVector& End = FVector::ZeroVector, const FString& EndCell = FString());
	FName Leader;  // a follow order given before the one followed was in the world: who to look for
	bool Follows(const AActor* Who) const { return Package == EPackage::Follow && Other == Who && !bPackageDone; }
	float GetGoing() const { return Going; }  // (tests)
	FString Doing() const;                   // for looking into: state, clip, where to
	bool IsPackageDone() const { return bPackageDone; }
	// GetCurrentAIPackage: 0 wander, 1 travel, 2 escort, 3 follow (I).
	int32 PackageCode() const { return int32(Package); }
	FVector HomeAt() const { return Home; }  // the middle of their round
	// Whom a follower follows, when that had to wait for them to be there.
	void SetLeader(AActor* Who) { Other = Who; }
	bool HasLeader() const { return Other.IsValid(); }
	// Back to its own behaviour after a fight (the combat component paused it): idle, then the package or wandering.
	void Resume();
	// The script function Fall: drops as soon as nothing holds him up; a long drop kills.
	void StartFall();
	void GoHome();  // ResetActors: back to where they were placed
	// Plays an idle group (2..9) once, if the skeleton has it.
	void PlayIdle(int32 Group);
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") float EscortWaitDistance = 800.f;  // cm: wait for the escorted beyond this (I; scripts give the order at up to 512 units, 676 cm, and they set off at once)
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") float FollowDistance = 180.f;      // cm
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") float StuckSlipSeconds = 3.f;
	float LongestStuck = 0.f;  // s that an errand once stood before something (tests)
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	enum class EState : uint8 { Idle, Variant, Turn, Walk };
	void StartIdle(bool bAllowVariant);
	bool StartWalk();
	void Play(UObject* Anim, bool bLoop = true);
	UObject* PickVariant() const;
	bool TurnToWatched(float DeltaTime);
	float TurnBy(float Delta, float DeltaTime);  // the part of a turn made now: it gathers and slows
	float Turning = 0.f;     // degrees a second just now
	float Going = 0.f;       // cm/s just now
	bool bFacing = false;    // turning the whole body to whom they watch, not only the head
	FVector Settle = FVector::ZeroVector;
	TOptional<float> GroundBelow(const FVector& At) const;
	mutable float GroundUpright = 1.f;  // how level the last ground found was (1: flat)
	bool TooDeep(float GroundZ) const { return bHasWaterLevel && GroundZ < WaterLevel - MaxWadeDepth; }
	bool WalksRound() const { return Round.Num() > 1 && Walk && WalkSpeed > 0.f; }
	int32 RoundAt = 0;
	bool bOnRound = false;
	bool CanWander() const { return WanderDistance > 0.f && Walk && WalkSpeed > 0.f; }

	USkinnedMeshComponent* Mesh = nullptr;
	EState State = EState::Idle;
	FVector Home = FVector::ZeroVector;
	FVector Target = FVector::ZeroVector;
	float FootOffset = 0.f;   // actor origin height above the ground, measured at start
	bool bFalling = false;
	float FallSpeed = 0.f, FallFrom = 0.f, FallWait = 0.f;
	void Fall(float DeltaTime);
	float Timer = 0.f;        // Idle: until the next decision; Variant: until the variant ends
	float StuckTime = 0.f;
	UObject* Playing = nullptr;
	bool PackageStep();          // Idle: start the package's next walk; true if it did
	bool PackageWaits() const;   // Walking: the escorted fell behind
	EPackage Package = EPackage::Wander;
	FVector Dest = FVector::ZeroVector;
	TWeakObjectPtr<AActor> Other;
	float PackageTime = 0.f;     // Follow, Wander: seconds left (0: forever)
	FVector FollowEnd = FVector::ZeroVector;
	FString FollowCell;
	bool bPackageDone = false;
	float SlipTime = 0.f;
	float RingTime = 0.f, RingWay = 0.f;  // of an errand: whether they walk and get nowhere
	FVector RingFrom = FVector::ZeroVector, RingLast = FVector::ZeroVector;
	int32 Rings = 0;
	FAshPath Path;
	TArray<FVector> Stops;       // of the streets about their home, once looked up
	bool bStopsKnown = false, bStroll = false;
	float PressedFor = 0.f, BackIn = -1.f;  // pushed by somebody; seconds until they go back to where they stood
	FVector Post = FVector::ZeroVector;
	bool StepAside(float DeltaTime);
};
