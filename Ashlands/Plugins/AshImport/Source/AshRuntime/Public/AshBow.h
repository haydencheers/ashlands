// A bow or crossbow in someone's hands: it bends as its own file has it, by the time of the movement of whoever holds it, and the arrow or
// bolt lies on it until it is loosed. For one's own arms (AshFirstPerson), one's body from behind (AshBehind) and other people (AshCombatComponent).
#pragma once

#include "CoreMinimal.h"

class UAshPoseComponent;
class UStaticMesh;
class UStaticMeshComponent;
namespace ash::esm { struct BaseObject; }

namespace AshBow
{
	// What to hang in the hand for this weapon: the bow that bends, or for anything else its model as it is.
	UStaticMesh* Mesh(const UObject* Context, const ash::esm::BaseObject& Weapon);
}

struct FAshNocked
{
	// Each frame, after the pose. Weapon: what the mesh in hand is; Ammo: what is shot next, null for none.
	void Update(UStaticMeshComponent* Bow, const ash::esm::BaseObject* Weapon, const ash::esm::BaseObject* Ammo, const UAshPoseComponent* Pose);
	bool Shown() const;
	float Drawn() const { return Bent; }  // how far the string is drawn, cm (tests)
	FVector Place() const;                // of the arrow's middle, in the bow's own space

private:
	TWeakObjectPtr<UStaticMeshComponent> Arrow, On;
	FString Model;
	float Bent = 0.f, Told = -1.f;
};
