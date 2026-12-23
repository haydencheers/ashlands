// Idling and wandering for imported actors (docs/importer.md "Walking", "Idles and turning"): idles (with
// occasional idle variants weighted by AI_W chances), then walks to a random point within WanderDistance of where
// it started, turning in place first and following the ground. Remastered behaviour, not the original AI (I).
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "AshWanderComponent.generated.h"

class UAnimSequence;
class USkeletalMeshComponent;

UCLASS(ClassGroup = (Ashlands), meta = (BlueprintSpawnableComponent))
class ASHRUNTIME_API UAshWanderComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UAshWanderComponent();

	UPROPERTY(EditAnywhere, Category = "Ash|Wander") TObjectPtr<UAnimSequence> Idle;
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") TObjectPtr<UAnimSequence> Walk;
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") TObjectPtr<UAnimSequence> TurnLeft;
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") TObjectPtr<UAnimSequence> TurnRight;
	// Idle2..Idle9 (null where the skeleton has none) and their AI_W chances (percent weights).
	UPROPERTY(EditAnywhere, Category = "Ash|Wander") TArray<TObjectPtr<UAnimSequence>> IdleVariants;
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

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	enum class EState : uint8 { Idle, Variant, Turn, Walk };
	void StartIdle(bool bAllowVariant);
	bool StartWalk();
	void Play(UAnimSequence* Anim, bool bLoop = true);
	UAnimSequence* PickVariant() const;
	TOptional<float> GroundBelow(const FVector& At) const;
	bool TooDeep(float GroundZ) const { return bHasWaterLevel && GroundZ < WaterLevel - MaxWadeDepth; }
	bool CanWander() const { return WanderDistance > 0.f && Walk && WalkSpeed > 0.f; }

	USkeletalMeshComponent* Mesh = nullptr;
	EState State = EState::Idle;
	FVector Home = FVector::ZeroVector;
	FVector Target = FVector::ZeroVector;
	float FootOffset = 0.f;   // actor origin height above the ground, measured at start
	float Timer = 0.f;        // Idle: until the next decision; Variant: until the variant ends
	float StuckTime = 0.f;
	UAnimSequence* Playing = nullptr;
};
