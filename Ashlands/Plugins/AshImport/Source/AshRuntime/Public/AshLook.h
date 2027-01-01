// The two looks of light and air (D91, D92; docs/lighting.md). Classic: the plain light the game always had. Unreal:
// bounced light, lamps that cast shadows, a lower and warmer sun, haze. Art packs have a switch of their own.
#pragma once

#include "CoreMinimal.h"

class UPointLightComponent;
class USkyLightComponent;
class UDirectionalLightComponent;
struct FPostProcessSettings;

namespace AshLook
{
inline constexpr float kMurk = 2.f;  // fog density under water
ASHRUNTIME_API bool Supported();  // ray tracing is there
ASHRUNTIME_API bool Unreal();     // chosen, and supported
ASHRUNTIME_API bool Cards();  // the light is kept on the surfaces of models instead of worked out wherever a ray lands (on; -AshCards=0 for the other way)
ASHRUNTIME_API int32 Version();   // goes up whenever the look or one of its numbers changes
ASHRUNTIME_API void Refresh();    // after the option changed: renderer settings, lamps, rooms

// A lamp's brightness and shadows. Classic is its brightness in the classic look.
void DressLamp(UPointLightComponent* Lamp, float Classic, bool bOpenAir);
float LampScale(bool bOpenAir);
ASHRUNTIME_API void SetCave(float How);  // 0: no cave. 1: one with lamps enough; between: with few, so that nobody stands in the dark
ASHRUNTIME_API float Cave();
float LampReach();  // outdoors, on the original's
struct FNight { float Moon, Sky, Cloud; };  // on the classic; Cloud: what the worst weather leaves of them
FNight Night();
// An interior's even light, its sunlight and its picture settings.
void DressRoom(USkyLightComponent* Even, float ClassicEven, UDirectionalLightComponent* Sun, float ClassicSun, FPostProcessSettings& P, float ClassicExposure);
// What both kinds of place share: contrast, colour, glow.
void DressPicture(FPostProcessSettings& P);

// Outdoors, as factors on the classic numbers.
struct FAir
{
	float SunElevation = 65.f;  // degrees at noon
	float Sun = 1.f, Sky = 1.f, Fog = 1.f, Exposure = 0.f;
	FLinearColor SunColour = FLinearColor::White;
	float Haze = 1.f;           // of the atmosphere
	float Mist = 0.f;           // a low layer over water and hollows
	bool bShafts = false;       // fog that light and shadow show in
};
FAir Air();
void DressOutdoors(FPostProcessSettings& P);  // daylight under roofs in the open

// Every frame outdoors: a slow stretch is written to the log with what the game was doing.
void WatchPace(UWorld* World, const FString& Where);
}
