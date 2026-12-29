// Small conveniences a key away (B-097): the next and previous weapon and spell, a clear view without the display, pictures,
// and the best blow of a weapon.
#pragma once

#include "CoreMinimal.h"

class APlayerController;
class UGameInstance;
namespace ash::esm { struct BaseObject; }

namespace AshHandy
{
// Of what is carried, by name, round to the first; By: 1 or -1. What it took: its ID.
ASHRUNTIME_API FString NextWeapon(UGameInstance* GI, int32 By);
// Spells and powers by name, then carried things with magic to use.
ASHRUNTIME_API FString NextSpell(UGameInstance* GI, int32 By);
ASHRUNTIME_API bool DisplayHidden();
ASHRUNTIME_API void ToggleDisplay(UGameInstance* GI);
// A picture of what is on the screen into PictureDir (Documents/Ashlands); says where.
ASHRUNTIME_API void TakePicture(UGameInstance* GI);
ASHRUNTIME_API FString PictureDir();
// The attack that can harm most: an ash::combat::AttackType.
ASHRUNTIME_API uint8 BestBlow(const ash::esm::BaseObject* Weapon);
// With LT held the pad's buttons do these things instead: d-pad right and left the weapon, up and down the spell, View hides the
// display, Menu takes a picture, LB saves, a click of the left stick walks on. True if the button was taken.
ASHRUNTIME_API bool WithTrigger(APlayerController* PC, const FKey& Key);
}
