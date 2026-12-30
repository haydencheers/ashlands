// The player's own arms and weapon as seen in first person: the original first-person skeleton (base_anim.1st.nif),
// the body's arm parts with what is worn on them, and the original clips for the weapon in hand.
#pragma once

#include "CoreMinimal.h"
#include "AshActors.h"
#include "AshBow.h"
#include "Components/ActorComponent.h"
#include "AshFirstPerson.generated.h"

class AAshPlayerCharacter;
class UAshPoseComponent;
class UAshClip;
class UStaticMeshComponent;
namespace ash::esm { struct BaseObject; }

// The endings and the group of clips of what is held (null: bare hands).
void AshWeaponClips(const ash::esm::BaseObject* Weapon, FString& Suffix, FString& Group);

// What the combat rules say the arms are doing this frame.
struct FAshArmsState
{
	bool bReady = false;                           // weapon or fists drawn
	const ash::esm::BaseObject* Weapon = nullptr;  // null: bare hands
	float WindUp = -1.f;                           // 0..1 while the attack is held back
	float Swing = -1.f;                            // seconds since release, while the swing plays
	bool bBlocking = false;
	float Cast = -1.f;                             // 0..1 through the movement of a spell; the hands show for it
	const ash::esm::BaseObject* Tool = nullptr;    // a pick or probe at a lock; Work: 0..1 through its movement
	float Work = 0.f;
	const TCHAR* CastWay = nullptr;                // Self, Touch, Target
	const ash::esm::BaseObject* Ammo = nullptr;    // what the bow in hand shoots next
	const ash::esm::BaseObject* Torch = nullptr;   // a lit torch or lantern in the left hand
	float HitAt = 0.14f, SwingEnd = 0.32f;
	uint8 Attack = 0;                              // ash::combat::AttackType: chop, slash, thrust
};

UCLASS()
class ASHRUNTIME_API UAshFirstPersonComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	void Update(const FAshArmsState& State, float DeltaTime);
	UPROPERTY() TObjectPtr<UAshClip> LastCast;  // the movement of the last spell (tests)
	float ShieldInSight() const { return Carried; }  // (tests)
	float ShieldHeight() const { return Arms ? float(Arms->GetBoneLocationByName(TEXT("Shield Bone"), EBoneSpaces::ComponentSpace).Z) : 0.f; }
	const FAshNocked& GetArrow() const { return Arrow; }  // (tests)
	float LightFromHand() const;  // how far the lantern carried is from the left hand, cm; -1: none in sight (tests)
	FString Showing() const;  // whose arms are in sight, and their movement (tests)

private:
	bool Build(const ash::esm::BaseObject* Weapon);
	void FollowEye();
	void CarryLeft(const FAshArmsState& State, float DeltaTime);
	float Carried = 0.f, Raised = 0.f;
	UPROPERTY() TObjectPtr<UAshClip> LeftDoes;  // what the left arm does all the while: holds a shield or a light
	FAshNocked Arrow;
	void PlayOnce(UAshClip* Clip, bool bLoop);
	UAshClip* Find(const FString& Group, const FString& Range = FString());

	UPROPERTY() TObjectPtr<UAshPoseComponent> Arms;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Held;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Torch;
	FString TorchModel;
	void Carry(const ash::esm::BaseObject* Lit, float DeltaTime);
	float Swing = 0.f, Lag = 0.f, SawYaw = 0.f, Guard = 0.f;
	UPROPERTY() TObjectPtr<UAshClip> Playing;
	FString Look, HeldModel, Skeleton;
	float EquipLeft = 0.f;
	bool bWasReady = false;
};
