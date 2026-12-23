// Load doors (docs/importer.md "Doors"): a door reference with DODT/DNAM gets UAshDoorComponent; activating it
// (E key or the Ash.Activate console command) opens the destination level and puts the player at the stored
// arrival point. UAshTravelSubsystem survives the level change and does the arrival.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "AshDoors.generated.h"

class APlayerController;

UCLASS(ClassGroup = (Ashlands), meta = (BlueprintSpawnableComponent))
class ASHRUNTIME_API UAshDoorComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	// Interior destination: its level (long package name). Empty for exterior destinations.
	UPROPERTY(EditAnywhere, Category = "Ash|Door") FString DestMap;
	// Exterior destination: the original cell grid of the arrival point; the level covering it is found at run time.
	UPROPERTY(EditAnywhere, Category = "Ash|Door") FIntPoint DestGrid = FIntPoint::ZeroValue;
	UPROPERTY(EditAnywhere, Category = "Ash|Door") FString DestCellName;  // for messages
	UPROPERTY(EditAnywhere, Category = "Ash|Door") FVector DestLocation = FVector::ZeroVector;  // pawn location
	UPROPERTY(EditAnywhere, Category = "Ash|Door") float DestYaw = 0.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Door") TObjectPtr<class USoundBase> OpenSound;   // DOOR SNAM
	UPROPERTY(EditAnywhere, Category = "Ash|Door") TObjectPtr<class USoundBase> CloseSound;  // DOOR ANAM (not played yet)

	// The level to open, or empty if it has not been imported.
	FString ResolveMap() const;
};

UCLASS()
class ASHRUNTIME_API UAshTravelSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// The door in front of the player within reach, if any.
	UAshDoorComponent* FindDoor(APlayerController* PC, bool bAnyDirection = false) const;
	// Uses the door in front of the player. Returns false if there is none or its level is missing.
	bool Activate(APlayerController* PC, bool bAnyDirection = false);
	void Travel(const UAshDoorComponent& Door, APlayerController* PC);

	UPROPERTY(EditAnywhere, Category = "Ash|Door") float Reach = 300.f;  // cm from the player's view
	UPROPERTY(EditAnywhere, Category = "Ash|Door") float FadeSeconds = 0.25f;

private:
	void OnWorldReady(UWorld* World);
	void OnActivatePressed();
	void BindKeys(UWorld* World);

	FDelegateHandle PostLoadHandle;
	bool bPendingArrival = false;
	bool bTravelling = false;
	FTimerHandle FadeTimer;
	FVector ArrivalLocation = FVector::ZeroVector;
	float ArrivalYaw = 0.f;
};
