// The player's options (remaster presentation, I), kept in the user settings under [Ashlands]. A test run
// (-AshSaves=) has its own section.
#pragma once

#include "CoreMinimal.h"

namespace AshOptions
{
ASHRUNTIME_API float LookSensitivity();  // a factor on the mouse, 1 as built
ASHRUNTIME_API bool InvertY();
ASHRUNTIME_API float FieldOfView();      // degrees, across
ASHRUNTIME_API float Volume();           // 0..1
ASHRUNTIME_API float AutosaveMinutes();  // 0: off
ASHRUNTIME_API int32 Quality();          // 0 low .. 3 epic

// Each moves its option to the next of its choices.
ASHRUNTIME_API void NextLookSensitivity();
ASHRUNTIME_API void ToggleInvertY();
ASHRUNTIME_API void NextFieldOfView();
ASHRUNTIME_API void NextVolume();
ASHRUNTIME_API void NextAutosaveMinutes();
ASHRUNTIME_API void NextQuality();

ASHRUNTIME_API void Apply();  // volume (the others are read where they are used)
}
