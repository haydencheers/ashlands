// Doors (docs/importer.md "Doors"). Every door reference gets UAshDoorComponent, activated with the E key or the
// Ash.Activate console command.
// - Load doors (DODT/DNAM): open the destination level and put the player at the stored arrival point.
//   UAshTravelSubsystem survives the level change and does the arrival.
// - Swinging doors (no DODT): turn 90 degrees about their origin, away from the player, and back.
// - Either kind may be locked (FLTV lock level, KNAM key) or trapped (TNAM spell).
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
	UPROPERTY(EditAnywhere, Category = "Ash|Door") TObjectPtr<class USoundBase> CloseSound;  // DOOR ANAM (swinging doors)
	UPROPERTY(EditAnywhere, Category = "Ash|Door") TObjectPtr<class USoundBase> LockedSound;  // "LockedDoor", when locked
	UPROPERTY(EditAnywhere, Category = "Ash|Door") TObjectPtr<class USoundBase> UnlockSound;  // "Open Lock"

	virtual void BeginPlay() override;

	// No destination: a door that swings open in place.
	UPROPERTY(EditAnywhere, Category = "Ash|Door") bool bSwing = false;
	UPROPERTY(EditAnywhere, Category = "Ash|Door") float SwingDegrees = 90.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Door") float SwingSeconds = 1.f;
	// Lock level 1-100 (REFR FLTV); 0 is unlocked. FLTV 0 is stored by some references and means unlocked.
	UPROPERTY(EditAnywhere, Category = "Ash|Door") int32 LockLevel = 0;
	UPROPERTY(EditAnywhere, Category = "Ash|Door") FString KeyId;      // KNAM: the key that opens it (no inventory yet)
	UPROPERTY(EditAnywhere, Category = "Ash|Door") FString TrapSpell;  // TNAM: cast at whoever opens it (no magic yet)

	UAshDoorComponent();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	bool IsLocked() const { return LockLevel > 0; }
	bool IsOpen() const { return bOpen; }
	// Someone walking has run into Hit: opens it if it is a shut swinging door with no lock, trap or script.
	static bool OpenForWalker(AActor* Hit, const FVector& Walker);
	// Swinging doors: start opening (away from Opener) or closing. Plays the open or close sound.
	void Toggle(const FVector& Opener);
	void SetLock(int32 Level);

	// The level to open, or empty if it has not been imported.
	FString ResolveMap() const;

	float Swung() const { return FMath::Abs(Angle); }  // degrees from closed

private:
	bool SomeoneInTheWay(float Next, bool& bPlayer) const;
	float Held = 0.f;  // seconds someone has kept it from turning
	bool bOpen = false;
	float Angle = 0.f, Target = 0.f;  // current and target swing, degrees from closed
	FQuat ClosedRotation = FQuat::Identity;
	bool bHaveClosed = false;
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
	// Scripted references in reach whose script handles OnActivate take the activation (spec/script-runtime.md §3).
	bool Activate(APlayerController* PC, bool bAnyDirection = false);
	// The default activation of a door: locked message, swing, or travel.
	bool ActivateDoor(UAshDoorComponent* D, APlayerController* PC);
	void Travel(const UAshDoorComponent& Door, APlayerController* PC);
	// A journey with a travel service: to a destination marker, arriving as through a door.
	void Journey(APlayerController* PC, const FString& Map, const FTransform& Arrival, const FString& Title);
	// Loads Map and puts the player exactly there (loading a saved game).
	void TravelTo(const FString& Map, const FVector& Location, float Yaw, float Pitch);
	// A door has taken the player to a new place (not a loaded game).
	FSimpleMulticastDelegate OnArrived;
	bool IsTravelling() const { return bPendingArrival; }
	void Rebind(UWorld* World);  // after the key bindings change
	// Where a door travel will put the player once the level has loaded, if one is under way.
	bool GetPendingArrival(FVector& Out) const { Out = ArrivalLocation; return bPendingArrival; }

	UPROPERTY(EditAnywhere, Category = "Ash|Door") float Reach = 250.f;  // cm from the player's view
	UPROPERTY(EditAnywhere, Category = "Ash|Door") float FadeSeconds = 0.25f;

private:
	void OnWorldReady(UWorld* World);
	void OnActivatePressed();
	void OnActivateReleased();
	void OnRestPressed();
	void BindKeys(UWorld* World);

	FDelegateHandle PostLoadHandle, PreLoadHandle;
	FString LoadingTitle;  // the destination named on the loading screen
	void OnPreLoadMap(const FString& MapName);
	bool bPendingArrival = false;
	bool bTravelling = false;
	FTimerHandle FadeTimer;
	FVector ArrivalLocation = FVector::ZeroVector;
	float ArrivalYaw = 0.f;
	float ArrivalPitch = 0.f;
	bool bExactArrival = false;  // a loaded game: no floor search, no autosave
};
