// Looping sounds placed in the world (docks creaking, fires, lava): each plays only while the listener is within its
// range. Left to the engine, a loop that is out of range was restarted every frame, replaying its first moment over
// and over. Works on the components of built cells and of the importer's levels alike (both are named "LoopSound").
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"

#include "AshAmbience.generated.h"

namespace ash::esm { class GroundQuery; }
class AActor;
class UAudioComponent;
class USoundBase;

// A looping sound on an actor, heard within the record's range (SOUN bytes; ash/audio/Reach.h). The
// subsystem below starts and stops it.
UAudioComponent* AshAddLoopSound(AActor* Owner, USoundBase* Wave, float Volume, float Pitch, uint8 MinRange, uint8 MaxRange);

UCLASS()
class UAshAmbienceSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAshAmbienceSubsystem, STATGROUP_Tickables); }
	virtual void Tick(float DeltaTime) override;

	// How much water there is about the player (0 to 1), and whether the ears are under it.
	float WaterNear() const { return Water; }
	bool IsUnder() const { return bUnder; }
	struct FTogether { FString Name; int32 Count, Left; float Before, After; };
	TArray<FTogether> Together;  // the loops heard now, by sound (tests)
	int32 Creaks = 0;  // of Dwemer halls, heard so far (tests)

private:
	void HearWater(const class APlayerController* PC, const FVector& Ear);
	void ShareOut(const UWorld* W, const FVector& Ear);
	struct FShare { float Own = 1.f, Share = 1.f, Set = -1.f; };  // as loud as it is by itself, its share among its like, and what was set
	TMap<TWeakObjectPtr<UAudioComponent>, FShare> Shares;
	void HearCreaks(const UWorld* W, const FVector& Ear);
	double NextCreak = 0.0;
	void Around(TObjectPtr<UAudioComponent>& C, const char* SoundId, float Volume, float Pitch);
	UPROPERTY() TObjectPtr<UAudioComponent> NearWater;
	UPROPERTY() TObjectPtr<UAudioComponent> UnderWater;
	TSharedPtr<ash::esm::GroundQuery> Ground;
	TSet<FIntPoint> Read;  // cells whose land it knows
	float Water = 0.f;
	bool bUnder = false;
	float Timer = 0.f;
};
