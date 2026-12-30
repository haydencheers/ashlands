// The quick wheel (remaster, the owner's wish of 30 December): eight things around a ring, the quick keys 1 to 8 clockwise from the top. In the
// game LB (or its key) is held, the right stick, the d-pad or the mouse points, and letting go uses what was pointed at; the game stands still
// meanwhile. A tap goes back to the last weapon or spell. In the inventory and the magic menu LT is held over a row, and letting go puts it there.
#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

class UGameInstance;

namespace AshWheel
{
ASHRUNTIME_API bool IsOpen();    // in the game or over a menu
ASHRUNTIME_API bool InGame();    // open in the game, which stands still for it
ASHRUNTIME_API int32 Pointed();  // the place pointed at, 1 to 8; 0: none
ASHRUNTIME_API void Press(UGameInstance* GI);
ASHRUNTIME_API void Tick(UGameInstance* GI, float DeltaTime);
// What the wheel takes before anybody else hears it. True: taken.
ASHRUNTIME_API bool KeyDown(UGameInstance* GI, const FKey& Key);
ASHRUNTIME_API bool KeyUp(UGameInstance* GI, const FKey& Key);
ASHRUNTIME_API void MouseMoved(const FVector2D& By);
// The place a direction of the d-pad stands for: 1, 3, 5 or 7; 0: no direction.
ASHRUNTIME_API int32 Place(const FKey& Key);
}
