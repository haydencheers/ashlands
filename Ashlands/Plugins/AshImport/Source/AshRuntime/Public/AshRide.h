// Somebody on the back of a beast (docs/plan-mounts.md). The first step: how it looks. Who rides is kept on a bone of the beast's back, and sits as
// FAshSeat says; the beast's own movement moves them.
#pragma once

#include "CoreMinimal.h"
#include "AshPoseLayers.h"
#include "Components/ActorComponent.h"
#include "AshRide.generated.h"

class UAshPoseComponent;

UCLASS()
class ASHRUNTIME_API UAshRideComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UAshRideComponent();
	// Puts the one this belongs to on that beast.
	void Mount(AActor* Beast);
	FAshSeat Seat;
	TWeakObjectPtr<AActor> On;
	static FAshSeat SeatOf(const FString& Beast);  // by the id of its record
	// Up and the legs by the beast's own shape, so that nothing of the rider is in it: how high its back is there, and how wide it is beside the knees and feet.
	void Fit();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	TWeakObjectPtr<UAshPoseComponent> Back, Rider;
	FVector Where = FVector::ZeroVector;  // of the seat in the beast, smoothed
	FQuat Leans = FQuat::Identity;
};
