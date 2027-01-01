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
	UPROPERTY() TObjectPtr<class UAshRideComponent> Ride;  // while on a mount, or since (AshRide.h)
	bool IsRiding() const;
	void CallMount();
	void SetEye(float Over, float Further) { EyeHeight = Over; Farther = Further; }
	bool WasTurnedBack() const { return EdgeSaid > 0.f; }
	float NearEdge() const { return EdgeClose; }  // 0 to 1: how close the end of a plugin's land is
	bool IsCameraUnder() const { return bCameraUnder; }  // under water
	FString LastStep;  // the sound of the last footstep (AshTestCases)
	AAshPlayerCharacter();

	UPROPERTY(EditAnywhere, Category = "Ash|Player") float WalkSpeed = 220.f;   // cm/s, close to NPC walking (154 units/s)
	UPROPERTY(EditAnywhere, Category = "Ash|Player") float RunSpeed = 520.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Player") float CrouchSpeed = 130.f;  // sneaking stays slow
	UPROPERTY(EditAnywhere, Category = "Ash|Player") float FlySpeed = 2400.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Player") float LookSensitivity = 1.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Player") float SwimSpeed = 200.f;
	// Swimming starts when the capsule centre is this far below the water surface (water about chest high) and
	// ends when it rises above SwimExitDepth (hysteresis).
	UPROPERTY(EditAnywhere, Category = "Ash|Player") float SwimEnterDepth = 45.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Player") float SwimExitDepth = 25.f;
	UPROPERTY(VisibleAnywhere, Category = "Ash|Player") TObjectPtr<UCameraComponent> Camera;

	virtual void BeginPlay() override;
	virtual void SetupPlayerInputComponent(UInputComponent* Input) override;
	virtual void Tick(float DeltaTime) override;

	void ToggleFly();
	// The view from behind (AshBehind.h).
	bool IsBehind() const { return bBehind; }
	bool SeenFromBehind() const { return bCircling || (bBehind && Away > 55.f); }
	bool IsCircling() const { return bCircling; }  // left alone for a while: the view goes round them (GMST fVanityDelay)
	void SetBehind(bool b);
	void ToggleView();
	void ViewPressed();
	void ViewReleased();
	void Zoom(float By);
	void ZoomIn() { Zoom(-1.f); }
	void ZoomOut() { Zoom(1.f); }
	FVector OwnEye() const;            // where their own eyes are, whatever the view
	float SinceLeft() const { return InAir; }  // s since they left the ground
	float ViewAway() const { return Away; }    // cm from the eye to the camera
	void ToggleJournal();
	void ToggleMap();
	void ToggleSheet();
	// The controller: sticks, and the buttons without a keyboard twin.
	void UpdatePad(float DeltaTime, FVector2D& In);
	void ToggleRun();
	bool Runs() const { return bRun; }
	void ToggleAutoMove() { bAutoMove = !bAutoMove; }
	template <int32 N> void HandyKey();  // AshHandy.h
	template <int32 N> void PadKey();    // a button that does something else while LT is held
	static constexpr float kBreathSeconds = 20.f;  // fHoldBreathTime
	float BreathShare() const;  // air left under water, 0 to 1; -1 while it is full
	void ToggleSneak();
	void OpenCharacterMenu();
	void OpenJournalPad() { ToggleJournal(); }
	void OpenRest();
	template <int32 N> void QuickKey();
	void OpenWheel();
	// Over the carry limit (five times Strength): rooted until something is dropped.
	void UpdateBurden(float DeltaTime);
	void UpdateFooting(float DeltaTime, FVector2D& In, float& InUp);
	float Lying = 0.f;  // 0 on their feet, 1 on the ground
	void UpdateBreath(float DeltaTime, bool bWaterBreath);
	bool bOverburdened = false;
	float BurdenTimer = 0.f, Breath = kBreathSeconds, DrownTimer = 0.f, Arriving = 1.5f;
	float FallTop = 0.f, LastZ = 0.f;  // for fall damage
	void ToggleInventory();
	float LoadShare() const { return Burden; }
	bool StepsBack() const { return Wanted.X < -0.35; }
	float HeavyShare() const;
	bool TryDodge();     // a quick step back or aside, instead of the jump
	FVector2D Wanted = FVector2D::ZeroVector;  // where the keys or the stick point just now
	FVector DodgeWay = FVector::ZeroVector;
	float Dodging = 0.f, NextDodge = 0.f, UsualHaste = 0.f;
public:
	bool bSteadies = false;     // the block button held while a bow is drawn: the eye goes nearer (AshPerks)
	float Nearer = 0.f;
	bool bSecondDodge = false;  // another may follow at once
	double LastDodge = -10.0;
	bool IsDodging() const { return Dodging > 0.f; }
	int32 Dodges = 0;    // (tests)
	void JumpPressed();  // Space, unless the opening has not allowed jumping yet
	// Combat (AshCombat.h): F readies the weapon, the left mouse button winds up and swings.
	void ReadyWeaponPressed();
	void OpenGameMenu();
	void QuickSave();
	void QuickLoad();
	void AttackPressed();
	void AttackReleased();
	void BlockPressed();
	void SneakPressed() { SetSneaking(true); }
	void SneakReleased() { SetSneaking(false); }
	void SetSneaking(bool bSneak);
	void BlockReleased();
	bool IsFlying() const { return bDevFly; }
	bool IsSwimming() const { return bSwimming; }
	bool HasWater() const { return bHasWater; }
	float GetWaterLevel() const { return WaterLevel; }
	void SetWaterLevel(float Z) { WaterLevel = Z; }
	void Rebind();  // after the key bindings change
	// Test input (Ash.Move): forward/right in -1..1 for a number of seconds.
	void SetScriptedMove(FVector2D Axes, float Seconds) { ScriptedAxes = Axes; ScriptedTime = Seconds; }

private:
	virtual void CalcCamera(float DeltaTime, struct FMinimalViewInfo& OutResult) override;
	void PlaceView(float DeltaTime);
	bool WatchIdle(float DeltaTime);
	bool bCircling = false;
	double LastTouch = 0.0;
	float LeftAlone = 0.f;
	float CircleYaw = 0.f;
	FRotator LastView = FRotator::ZeroRotator;
	FVector LastPlace = FVector::ZeroVector;
	bool bBehind = false;
	float Farther = 0.f;  // the view from behind, on a mount
	float EyeHeight = 75.f, Away = 0.f, WantAway = 230.f, InAir = 0.f;
	double ViewHeldSince = -1.0;

	void LookYaw(float V) { AddControllerYawInput(V * LookSensitivity * OptionSensitivity); }
	void LookPitch(float V) { AddControllerPitchInput(-V * LookSensitivity * OptionSensitivity * (bInvertY ? -1.f : 1.f)); }
	float OptionSensitivity = 1.f;
	bool bInvertY = false;
	bool bPadSneak = false;
	void SetRun(bool b);  // it goes on through doors
	void RunPressed();
	void RunReleased() { SetRun(false); }

	void UpdateSwimming(FVector2D In, float InUp);
	// Levitation and water walking; true when it moved the player this frame.
	bool UpdateMagicMovement(FVector2D In, float InUp);
	void CastPressed();
	void OpenMagicMenu();
	bool bMagicHeld = false;    // levitating or standing on water
	UPROPERTY() TObjectPtr<class UPointLightComponent> MagicLight;
	UPROPERTY() TObjectPtr<class UPointLightComponent> TorchLight;
	void UpdateSounds(float DeltaTime);
	void PlayOwnSound(class USoundBase* Sound, float Volume, float Pitch = 1.f);
	void Step(bool bWading);
	bool InMire() const;  // ankle-deep in a bubbling mud pool
	virtual void Landed(const FHitResult& Hit) override;
	float RunPractice = 0.f;  // seconds of running since Athletics last improved

	UPROPERTY() TObjectPtr<class UAshSoundSet> SoundSet;
	float FocusTimer = 0.f;  // next update of the crosshair name label
	float StrideDistance = 0.f;
	float StrokeTime = 0.f;
	bool bLeftNext = true;

	float Burden = 0.f, SwimPractice = 0.f;  // carried weight as a share of the limit
	bool bAutoMove = false;
	bool bRun = false;
	bool bDevFly = false;
	bool bSwimming = false;
	bool bCameraUnder = false;
	float DryFog = 0.f;
	FLinearColor DryFogColour;
	void MurkInside(bool bUnder);
	bool bHasWater = false;
	float WaterLevel = 0.f;
	void KeepWithin(FVector2D& In, float DeltaTime);  // nobody walks out where a plugin's land is cut off
	float EdgeClose = 0.f, EdgeSaid = 0.f;
	FVector2D Gale = FVector2D::ZeroVector;  // which way a storm pushes, and how hard
	float StormIn = 0.f;
	float SwimShare = 1.f;  // of the swimming speed, by Speed and Athletics (B-087)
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
