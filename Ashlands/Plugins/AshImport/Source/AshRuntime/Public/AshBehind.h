// The player seen from behind (B-025): their body, moved by the same clips as everyone's, and where the eye is and what it aims at.
// The camera itself is placed by the player (AAshPlayerCharacter::PlaceView).
#pragma once

#include "CoreMinimal.h"
#include "AshBow.h"
#include "Components/ActorComponent.h"

#include "AshBehind.generated.h"

class APlayerController;
class UAshClip;
class UAshPoseComponent;
class UPointLightComponent;
class UStaticMeshComponent;
struct FAshArmsState;
namespace ash::esm { struct BaseObject; class WorldDatabase; }

namespace AshView
{
// Whether the player is seen from behind now (not while the camera is pressed against their back).
ASHRUNTIME_API bool IsBehind(const UWorld* World);
// The player's eyes and the way to what the crosshair rests on: from behind these are not the camera's.
ASHRUNTIME_API void Aim(const APlayerController* PC, FVector& OutEye, FRotator& OutWay);
}

UCLASS()
class ASHRUNTIME_API UAshBehindComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	// Once a frame. bShown: seen from behind; else the body rests.
	void Update(const FAshArmsState& State, bool bShown, bool bDead, bool bDown, float DeltaTime);
	UAshPoseComponent* GetBody() const { return Body; }
	FString Doing;            // the group of the clip that plays (tests)
	const FString& BuiltOn() const { return Skeleton; }  // the model whose bones it has
	float Facing() const { return Yaw; }  // where the body faces, degrees

private:
	bool Build(const ash::esm::BaseObject* Weapon, bool bWeaponOut);
	void Place(float DeltaTime, bool bTurnsAlong);
	UAshClip* Find(const FString& Group, const FString& Range = FString(), float* Speed = nullptr);
	bool Go(const FString& Group, bool bLoop, float Rate = 1.f);
	void Carry();

	UPROPERTY() TObjectPtr<UAshPoseComponent> Body;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Held;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Torch;
	UPROPERTY() TObjectPtr<UAshClip> Playing;
	FAshNocked Arrow;
	FString Look, HeldModel, TorchModel, Skeleton;
	float Sole = 0.f;           // from the origin of the body to its soles
	float Yaw = 0.f, EquipLeft = 0.f;
	bool bWasOut = false, bPlaced = false;
};
