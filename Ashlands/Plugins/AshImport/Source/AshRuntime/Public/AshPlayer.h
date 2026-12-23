// First-person player (docs/importer.md "Player"): walking character with collision and gravity, mouse look,
// WASD, Shift to run, Space to jump, F to toggle flying (development). Input is bound to keys directly, so no
// project input mappings are needed yet. Remaster values, not the original's movement formulas (I).
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameModeBase.h"
#include "AshPlayer.generated.h"

class UCameraComponent;

UCLASS()
class ASHRUNTIME_API AAshPlayerCharacter : public ACharacter
{
	GENERATED_BODY()
public:
	AAshPlayerCharacter();

	UPROPERTY(EditAnywhere, Category = "Ash|Player") float WalkSpeed = 220.f;   // cm/s, close to NPC walking (154 units/s)
	UPROPERTY(EditAnywhere, Category = "Ash|Player") float RunSpeed = 520.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Player") float FlySpeed = 2400.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Player") float LookSensitivity = 1.f;
	UPROPERTY(VisibleAnywhere, Category = "Ash|Player") TObjectPtr<UCameraComponent> Camera;

	virtual void SetupPlayerInputComponent(UInputComponent* Input) override;
	virtual void Tick(float DeltaTime) override;

	void ToggleFly();
	bool IsFlying() const;
	// Test input (Ash.Move): forward/right in -1..1 for a number of seconds.
	void SetScriptedMove(FVector2D Axes, float Seconds) { ScriptedAxes = Axes; ScriptedTime = Seconds; }

private:
	void LookYaw(float V) { AddControllerYawInput(V * LookSensitivity); }
	void LookPitch(float V) { AddControllerPitchInput(-V * LookSensitivity); }
	void RunPressed() { bRun = true; }
	void RunReleased() { bRun = false; }

	bool bRun = false;
	FVector2D ScriptedAxes = FVector2D::ZeroVector;
	float ScriptedTime = 0.f;
};

UCLASS()
class ASHRUNTIME_API AAshGameMode : public AGameModeBase
{
	GENERATED_BODY()
public:
	AAshGameMode();
};
