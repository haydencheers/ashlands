// Looping sounds placed in the world (docks creaking, fires, lava): each plays only while the listener is within its
// range. Left to the engine, a loop that is out of range was restarted every frame, replaying its first moment over
// and over. Works on the components of built cells and of the importer's levels alike (both are named "LoopSound").
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"

#include "AshAmbience.generated.h"

class AActor;
class UAudioComponent;
class USoundBase;

// A looping sound on an actor, heard within the record's range (SOUN units; both 0: the default, about 25 m). The
// subsystem below starts and stops it.
UAudioComponent* AshAddLoopSound(AActor* Owner, USoundBase* Wave, float Volume, float Pitch, uint8 MinRange, uint8 MaxRange);

UCLASS()
class UAshAmbienceSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAshAmbienceSubsystem, STATGROUP_Tickables); }
	virtual void Tick(float DeltaTime) override;

private:
	float Timer = 0.f;
};
