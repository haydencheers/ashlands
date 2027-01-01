// A lock or a trap worked by hand (docs/plan-new-play.md, 3). The pick points where the left stick or the mouse has it, and the right
// trigger turns the lock: the nearer the pick is to the right place, the further it goes, and forcing it wears the pick. A probe is
// held in the middle while the trigger eases the spring. The world goes on meanwhile.
#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

class UGameInstance;

namespace AshPick
{
struct FWork
{
	TWeakObjectPtr<AActor> At;     // what is worked on
	FString Title, ToolId;
	bool bTrap = false;
	bool bTells = false, bSide = false;  // the hand feels it before it strains; and which side after a slip
	float Half = 5.f, Strain = 1.f, Spot = 0.f;  // ash::items::LockFeel, lockSpot
	TFunction<FString()> Again;    // the next pick when one is used up; empty: none left
	TFunction<void()> Done, Failed;
	TFunction<bool()> Watched;     // asked now and then while the hands are at it: has somebody seen it? Once is enough
};
bool Begin(UGameInstance* GI, FWork Work);
void Leave();                      // hands off; nothing happens
bool IsOpen();
bool Key(const FKey& Key, bool bDown);  // true: it was for the lock
void MouseMoved(float By);
void Tick(float DeltaTime);
FString Said();                    // tests
float Spot();
float Turned();
float Points();    // where the pick is, degrees (tests)
}
