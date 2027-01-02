// The player's options (remaster presentation, I), kept in the user settings under [Ashlands]. A test run
// (-AshSaves=) has its own section.
#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

class USoundClass;

// What a sound counts as, each with a volume of its own.
enum class EAshSound : uint8 { Effects, Footsteps, Voice, Music, Num };

namespace AshOptions
{
ASHRUNTIME_API bool IsTestRun();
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
ASHRUNTIME_API void SetKey(const TCHAR* Action, FKey To);  // whatever had the key takes the one given up
ASHRUNTIME_API FString KeyName(const TCHAR* Action);         // as the player reads it
ASHRUNTIME_API const TCHAR* KeyUser(FKey Key, const TCHAR* ButNot);  // the action that has this key where ButNot counts, or null
ASHRUNTIME_API int32 KeyColumn(const TCHAR* Action);         // of the page of keys: 0 left, 1 right
// The windows know the keys they were built with. What to send them for the key the player pressed: the one it stands for, itself, or none if
// what it did has gone to another key.
ASHRUNTIME_API FKey WindowKey(FKey Pressed);
ASHRUNTIME_API FString WindowKeyName(FKey Built);            // the player's key for one of those
ASHRUNTIME_API const TCHAR* FixedKey(FKey Key);              // what a key does that cannot be set anew, or null
ASHRUNTIME_API void ResetKeys(bool bPad = false);  // those of the keyboard and mouse, or the controller's
ASHRUNTIME_API void ResetAll();                              // everything here but the keys as at the first start
ASHRUNTIME_API TArray<const TCHAR*> BindingNames(bool bPad = false);  // the controller's begin with "Pad"
ASHRUNTIME_API FString PadButton(const FKey& Key);          // as an Xbox controller names it; empty for one that cannot be used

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
ASHRUNTIME_API float EffectsVolume();
ASHRUNTIME_API float FootstepsVolume();
ASHRUNTIME_API void NextEffectsVolume();
ASHRUNTIME_API void NextFootstepsVolume();
// The class a sound is given, which carries the volume of its kind: a change is heard at once, in what plays already too.
ASHRUNTIME_API USoundClass* SoundClass(EAshSound Kind);
ASHRUNTIME_API EAshSound SoundKind(const FString& SoundPath);  // by its folder, relative to Sound
ASHRUNTIME_API void NextVoiceVolume();
ASHRUNTIME_API void ToggleSubtitles();
ASHRUNTIME_API void NextBrightness();
ASHRUNTIME_API void SetScreen(bool bFull, const FIntPoint& Size);
ASHRUNTIME_API TArray<FIntPoint> ScreenSizes(bool bFull);  // what can be chosen, from small to large
ASHRUNTIME_API FIntPoint DesktopSize();
ASHRUNTIME_API FIntPoint Resolution();   // of the window, or of the full screen
ASHRUNTIME_API float TextSize();         // a factor on everything drawn over the game
ASHRUNTIME_API void NextTextSize();
ASHRUNTIME_API void NextDifficulty();
ASHRUNTIME_API bool UnrealLight();       // the look of light and air (AshLook.h)
ASHRUNTIME_API void ToggleUnrealLight();
ASHRUNTIME_API bool SmoothModels();      // the originals' models rounded as they are loaded
ASHRUNTIME_API bool RealFire();        // flames with depth instead of flat pictures
ASHRUNTIME_API void ToggleRealFire();
ASHRUNTIME_API void ToggleSmoothModels();
ASHRUNTIME_API bool RoundBodies();       // people and beasts, what they wear, rounder and with soft joints (ash/nif/Flesh.h); for who is put together from now on
ASHRUNTIME_API void ToggleRoundBodies();

// Comfort (docs/defects.md 9, 14, 15, 26, 59).
ASHRUNTIME_API bool ShowFps();
ASHRUNTIME_API bool SlowHealing();       // health comes back slowly outside a fight
ASHRUNTIME_API float WalkingPace();      // a factor on the walk, 1 as built
ASHRUNTIME_API bool StarterSpells();     // one basic healing and one basic fire spell for the player
ASHRUNTIME_API bool CompassEnemies();
ASHRUNTIME_API void ToggleShowFps();
ASHRUNTIME_API bool Behind();            // seen from behind (kept: the view of last time)
ASHRUNTIME_API void SetBehind(bool b);
ASHRUNTIME_API float BehindAway();       // cm
ASHRUNTIME_API void SetBehindAway(float Cm);
ASHRUNTIME_API bool MotionBlur();        // what moves is smeared; off from the start, as in the original
ASHRUNTIME_API void ToggleMotionBlur();
ASHRUNTIME_API bool SlowMagicka();       // magicka comes back slowly
ASHRUNTIME_API void NextWalkingPace();
ASHRUNTIME_API int32 MoreEnemies();       // of plugins (AshLively.h): 0 off, 1 some, 2 many
ASHRUNTIME_API void NextMoreEnemies();
ASHRUNTIME_API int32 GrassAndClutter();   // (AshScatter.h): 0 off, 1 low, 2 medium, 3 high
ASHRUNTIME_API void NextGrassAndClutter();

// The picture. What the player has not chosen stays as the engine's own settings have it.
ASHRUNTIME_API bool VSync();
ASHRUNTIME_API void ToggleVSync();
ASHRUNTIME_API int32 FrameLimit();       // 0: none
ASHRUNTIME_API void NextFrameLimit();
ASHRUNTIME_API int32 ViewDistance();     // squares of land each way with everything on them: 1 to 4, 2 as built (AshWorld.h)
ASHRUNTIME_API void NextViewDistance();
ASHRUNTIME_API int32 Upscaling();  // percent of the screen's width that is worked out: 0 as Unreal thinks best for its size, 100 all, 50 to 75 less and faster
ASHRUNTIME_API void NextUpscaling();
ASHRUNTIME_API int32 Shadows();          // 0 low .. 3 epic; -1: as the quality of everything
ASHRUNTIME_API void NextShadows();

// The controller.
ASHRUNTIME_API float DeadZone();         // the share of a stick's way that does nothing
ASHRUNTIME_API void NextDeadZone();
ASHRUNTIME_API float StickSpeed();       // a factor; as the mouse's until chosen
ASHRUNTIME_API void NextStickSpeed();
ASHRUNTIME_API float Vibration();        // 0..1
ASHRUNTIME_API void NextVibration();
ASHRUNTIME_API int32 PadNames();         // -1 by the controller in hand, 0 Xbox, 1 PlayStation, 2 Nintendo
ASHRUNTIME_API void NextPadNames();

ASHRUNTIME_API bool BestBlow();          // always the weapon's best attack, however one moves
ASHRUNTIME_API void ToggleBestBlow();
ASHRUNTIME_API float Number(const TCHAR* Name, float Default);  // for what keeps its own options (AshRules.h)
ASHRUNTIME_API void SetNumber(const TCHAR* Name, float V);
ASHRUNTIME_API bool PlainColours();      // colours that all eyes can tell apart (AshColours.h)
ASHRUNTIME_API void TogglePlainColours();

ASHRUNTIME_API void Set(const FString& Name, float Value);  // by its name in the settings file (tests)
ASHRUNTIME_API void ResetTest();  // a test run's own options, back to the defaults

ASHRUNTIME_API void Apply();  // volumes, brightness, text size and, once, the screen (the others are read where they are used)
}
