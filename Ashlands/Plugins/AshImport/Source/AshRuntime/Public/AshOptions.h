// The player's options (remaster presentation, I), kept in the user settings under [Ashlands]. A test run
// (-AshSaves=) has its own section.
#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

namespace AshOptions
{
ASHRUNTIME_API float LookSensitivity();  // a factor on the mouse, 1 as built
ASHRUNTIME_API bool InvertY();
ASHRUNTIME_API float FieldOfView();      // degrees, across
ASHRUNTIME_API float Volume();           // 0..1
ASHRUNTIME_API float AutosaveMinutes();  // 0: off
ASHRUNTIME_API int32 Quality();          // 0 low .. 3 epic
ASHRUNTIME_API float MusicVolume();      // 0..1, of the music's own level
ASHRUNTIME_API float Difficulty();       // a factor on the harm done to the player

// Keyboard and mouse bindings, by action name (BindingNames lists them in menu order).
ASHRUNTIME_API FKey Key(const TCHAR* Action);
ASHRUNTIME_API void SetKey(const TCHAR* Action, FKey To);
ASHRUNTIME_API void ResetKeys();
ASHRUNTIME_API TArray<const TCHAR*> BindingNames();

// Each moves its option to the next of its choices.
ASHRUNTIME_API void NextLookSensitivity();
ASHRUNTIME_API void ToggleInvertY();
ASHRUNTIME_API void NextFieldOfView();
ASHRUNTIME_API void NextVolume();
ASHRUNTIME_API void NextAutosaveMinutes();
ASHRUNTIME_API void NextQuality();
ASHRUNTIME_API void NextMusicVolume();
ASHRUNTIME_API float VoiceVolume();      // 0..1
ASHRUNTIME_API bool Subtitles();         // of speech that can be heard
ASHRUNTIME_API float Brightness();       // display gamma
ASHRUNTIME_API bool FullScreen();
ASHRUNTIME_API void NextVoiceVolume();
ASHRUNTIME_API void ToggleSubtitles();
ASHRUNTIME_API void NextBrightness();
ASHRUNTIME_API void ToggleFullScreen();
ASHRUNTIME_API void NextDifficulty();
ASHRUNTIME_API bool UnrealLight();       // the look of light and air (AshLook.h)
ASHRUNTIME_API void ToggleUnrealLight();
ASHRUNTIME_API bool SmoothModels();      // the originals' models rounded as they are loaded
ASHRUNTIME_API bool RealFire();        // flames with depth instead of flat pictures
ASHRUNTIME_API void ToggleRealFire();
ASHRUNTIME_API void ToggleSmoothModels();

// Comfort (docs/defects.md 9, 14, 15, 26, 59).
ASHRUNTIME_API bool ShowFps();
ASHRUNTIME_API bool SlowHealing();       // health comes back slowly outside a fight
ASHRUNTIME_API float WalkingPace();      // a factor on the walk, 1 as built
ASHRUNTIME_API bool StarterSpells();     // one basic healing and one basic fire spell for the player
ASHRUNTIME_API bool CompassEnemies();
ASHRUNTIME_API void ToggleShowFps();
ASHRUNTIME_API void ToggleSlowHealing();
ASHRUNTIME_API void NextWalkingPace();
ASHRUNTIME_API void ToggleStarterSpells();
ASHRUNTIME_API void ToggleCompassEnemies();
ASHRUNTIME_API int32 MoreEnemies();       // of plugins (AshLively.h): 0 off, 1 some, 2 many
ASHRUNTIME_API void NextMoreEnemies();
ASHRUNTIME_API int32 GrassAndClutter();   // (AshScatter.h): 0 off, 1 low, 2 medium, 3 high
ASHRUNTIME_API void NextGrassAndClutter();

ASHRUNTIME_API void Set(const FString& Name, float Value);  // by its name in the settings file (tests)
ASHRUNTIME_API void ResetTest();  // a test run's own options, back to the defaults

ASHRUNTIME_API void Apply();  // volume (the others are read where they are used)
}
