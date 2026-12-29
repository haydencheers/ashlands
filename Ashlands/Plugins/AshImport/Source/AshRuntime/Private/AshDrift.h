// Fish and flyers at peace: they go about their round instead of hanging in place (B-046). The fight has its own ways
// (UAshCombatComponent), and takes over while it lasts.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"

#include "AshDrift.generated.h"

UCLASS()
class UAshDriftComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UAshDriftComponent() { PrimaryComponentTick.bCanEverTick = true; }
	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	UPROPERTY() TObjectPtr<UObject> Idle;
	UPROPERTY() TObjectPtr<UObject> Move;
	float Round = 0.f;   // cm about home
	float Speed = 120.f;
	float FromHome() const { return float(FVector::Dist(Home, GetOwner()->GetActorLocation())); }  // (tests)

private:
	bool Pick();
	FVector Home = FVector::ZeroVector, Goal = FVector::ZeroVector;
	float Rest = 0.f, Going = 0.f;
};
