// Game clock and exterior day/night (docs/importer.md "Time of day"). The clock lives in a game-instance
// subsystem so it keeps running through doors; AAshSky, placed in every exterior level by the importer, turns the
// hour into sun and moon angles, light intensities and sky-light level. Remaster values (I), tuned by eye; the
// start hour and time scale are Morrowind.esm's GameHour and TimeScale globals.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "AshSky.generated.h"

// The night's own light: a cool white.
inline const FLinearColor MoonColour(0.62f, 0.72f, 1.f);

class UDirectionalLightComponent;
class USkyLightComponent;
class UExponentialHeightFogComponent;

// Order of REGN WEAT (spec/esm.md §8).
UENUM()
enum class EAshWeather : uint8 { Clear, Cloudy, Foggy, Overcast, Rain, Thunder, Ash, Blight, Snow, Blizzard, Count UMETA(Hidden) };

DECLARE_MULTICAST_DELEGATE_OneParam(FAshHoursPassed, float);

UCLASS()
class ASHRUNTIME_API UAshClockSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
	friend class UAshSaveSubsystem;
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// First exterior or interior to load sets the start; later levels keep the running clock.
	void InitOnce(float StartHour, float Scale);
	float GetHour() const { return Hour; }     // 0..24
	int32 GetDay() const { return Day; }       // days since start
	float TimeScale = 30.f;                     // game seconds per real second
	bool bPaused = false;
	void SetHour(float H);
	// Time passes at once (jail, later rest and travel): hours added to the clock and the day count.
	void AdvanceHours(float H) { Hour += H; ElapsedHours += H; while (Hour >= 24.f) { Hour -= 24.f; ++Day; } HoursPassed.Broadcast(H); }
	FAshHoursPassed HoursPassed;  // for all that runs on meanwhile: magic (UAshMagicSubsystem)
	// How long so many hours are for what is counted in seconds of play, such as a spell.
	float SecondsOf(float Hours) const { return Hours * 3600.f / FMath::Max(1.f, TimeScale); }
	float GetElapsedHours() const { return ElapsedHours; }
	// The weather when the last exterior was left, so it carries on through interiors (as in the original).
	FString WeatherRegion;
	int32 SavedCurrent = -1, SavedNext = -1;
	float SavedBlend = 1.f, SavedHoursToChange = 0.f, SavedAtHours = 0.f;

private:
	bool Tick(float DeltaTime);
	FTSTicker::FDelegateHandle TickHandle;
	bool bInit = false;
	float Hour = 9.f;
	int32 Day = 0;
	float ElapsedHours = 0.f;
};

// One REGN (spec/esm.md §8): its weather chances and ambient sounds. The streamed world (AshWorld.h) holds every
// region and switches the sky to the region of the player's cell.
USTRUCT()
struct FAshRegionWeather
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category = "Ash|Weather") FString Name;
	UPROPERTY(EditAnywhere, Category = "Ash|Weather") FString Id;  // art packs name regions by it
	UPROPERTY(EditAnywhere, Category = "Ash|Weather") TArray<uint8> Chances;
	UPROPERTY(EditAnywhere, Category = "Ash|Weather") TArray<TObjectPtr<class USoundBase>> Sounds;
	UPROPERTY(EditAnywhere, Category = "Ash|Weather") TArray<uint8> SoundChances;
};

UCLASS()
class ASHRUNTIME_API AAshSky : public AActor
{
	GENERATED_BODY()
public:
	void SetMoonRed(bool bRed);  // the werewolf moon
	AAshSky();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;
	virtual bool ShouldTickIfViewportsOnly() const override { return true; }

	UPROPERTY(EditAnywhere, Category = "Ash|Sky") float StartHour = 9.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Sky") float TimeScale = 30.f;
	// Hour shown in the editor (no clock outside play).
	UPROPERTY(EditAnywhere, Category = "Ash|Sky") float EditorHour = 9.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Sky") float SunriseHour = 6.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Sky") float SunsetHour = 18.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Sky") float MaxSunElevation = 65.f;  // degrees at noon
	UPROPERTY(EditAnywhere, Category = "Ash|Sky") float SunLux = 8.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Sky") float MoonLux = 0.45f;
	UPROPERTY(EditAnywhere, Category = "Ash|Sky") float DaySkyIntensity = 1.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Sky") float NightSkyIntensity = 1.2f;
	// Auto-exposure would lift night back to day brightness; bias it down as the sun sets (EV).
	UPROPERTY(EditAnywhere, Category = "Ash|Sky") float NightExposureBias = -0.5f;

	UPROPERTY(EditAnywhere, Category = "Ash|Sky") TObjectPtr<AActor> Sun;
	UPROPERTY(EditAnywhere, Category = "Ash|Sky") TObjectPtr<AActor> Moon;
	UPROPERTY(EditAnywhere, Category = "Ash|Sky") TObjectPtr<AActor> SkyLight;
	UPROPERTY(EditAnywhere, Category = "Ash|Sky") TObjectPtr<AActor> PostProcess;

	// Weather (docs/importer.md "Weather"). Indexed by EAshWeather; chances from the level's REGN (percent).
	UPROPERTY(EditAnywhere, Category = "Ash|Weather") TArray<uint8> WeatherChances;
	UPROPERTY(EditAnywhere, Category = "Ash|Weather") TArray<TObjectPtr<class USoundBase>> WeatherLoops;
	UPROPERTY(EditAnywhere, Category = "Ash|Weather") TArray<TObjectPtr<class USoundBase>> ThunderSounds;
	UPROPERTY(EditAnywhere, Category = "Ash|Weather") TArray<TObjectPtr<class USoundBase>> RegionSounds;
	UPROPERTY(EditAnywhere, Category = "Ash|Weather") TArray<uint8> RegionSoundChances;
	UPROPERTY(EditAnywhere, Category = "Ash|Weather") FString RegionName;
	UPROPERTY(EditAnywhere, Category = "Ash|Weather") float WeatherChangeHours = 20.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Weather") float WeatherBlendHours = 1.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Sky") TObjectPtr<AActor> Fog;
	UPROPERTY(EditAnywhere, Category = "Ash|Sky") TObjectPtr<AActor> Clouds;
	// Unlit translucent material for rain, ash and snow (written by the importer); Color, Brightness, Opacity.
	UPROPERTY(EditAnywhere, Category = "Ash|Weather") TObjectPtr<class UMaterialInterface> PrecipitationMaterial;
	UPROPERTY(EditAnywhere, Category = "Ash|Weather") float PrecipitationRadius = 1000.f;  // cm around the camera

	// Every region, for a streamed world; SetRegion copies one into the fields above. Entering another region rolls
	// its weather and blends to it.
	UPROPERTY(EditAnywhere, Category = "Ash|Weather") TArray<FAshRegionWeather> Regions;
	void SetRegion(int32 Index);
	int32 GetRegion() const { return RegionIndex; }
	void ForceWeather(int32 W, bool bInstant);
	int32 GetWeather() const { return Current; }
	int32 GetNextWeather() const { return Next; }
	int32 WeatherThrown = 0;  // how often the weather was thrown anew (tests)
	struct FAshAir Air() const;  // what is in the air now
	void Strike(float Hold = 0.f);  // a stroke of lightning, and its clap
	class UAshStormComponent* GetStorm() const { return Storm; }
	float RainNow() const;  // 0 to 1: how hard it rains

	// What an art pack makes of this region's air (docs/packs-and-mods.md, "Air"); goes over slowly from one region to the next.
	struct FPackAir { float Haze = 1.f, Mist = 1.f, MistHeight = 1.f, Warmth = 1.f, Sky = 1.f, Lasting = 0.f; };
	const FPackAir& PackAir() const { return AirNow; }
	float Streets = 0.f;  // the height of the ground in a room under the sky, where no sea says it

	void Apply(float Hour);
	// The night sky as it is now (tests): how much of Masser and Secunda is to be seen, their phases, the stars.
	struct FNightSky { float Shown[2] = {0.f, 0.f}, Stars = 0.f, Light = 0.f; int32 Phase[2] = {0, 0}; bool bRed = false; };
	const FNightSky& NightSky() const { return Night; }
	double CloudsMoved = 0.0;  // metres
	// Puts the current weather into the clock, as leaving the level does (saving the game).
	void StoreWeather();

private:
	float LastCaptureHour = -100.f;
	int32 LookSeen = 0;  // AshLook::Version of the last dressing
	int32 RegionIndex = -1;
	FPackAir AirNow, AirTo, AirSet;    // as it is, as it will be, as the fog was last told
	int32 AirPacks = -1;               // UAshAssetSubsystem::PackRound that AirTo was read from; -1: no packs
	int32 AirRegion = -2;
	bool bAirOn = false;
	void UpdatePackAir(float DeltaTime);
	bool RestoreSavedWeather();
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	bool bBegun = false;
	bool bTold = false;  // a script has said what the weather is to be on arrival
	int32 PickWeather() const;
	void UpdateWeather(float DeltaTime, float GameHours);
	void UpdateWeatherSounds(float DeltaTime);
	UPROPERTY() TObjectPtr<class UMaterialInstanceDynamic> CloudMaterial;
	void UpdatePrecipitation(float DeltaTime);
	FVector Heavens(float Hour, float SunUp, const FVector& NoMoon);
	void DriftClouds(float DeltaTime);
	FNightSky Night;
	UPROPERTY() TObjectPtr<class UStaticMeshComponent> Dome;
	UPROPERTY() TObjectPtr<class UMaterialInstanceDynamic> DomeMaterial;
	int32 PhaseDrawn[2] = {-1, -1};
	FVector LitFrom = FVector::ZeroVector;  // where the night's light comes from
	float LitAtHour = 0.f;
	UPROPERTY() TObjectPtr<class UAshStormComponent> Storm;
	bool bPutThere = true;   // the weather did not come but was there
	float ClapIn = -1.f, ClapLoud = 1.f;
	float LastSkyLight = 1.f;
	int32 Current = 0, Next = 0;
	float Blend = 1.f;                 // 0 at Current, 1 at Next
	float HoursToChange = 0.f;
	float LastClockHour = -1.f;
	float ThunderTimer = 8.f, FlashTime = 0.f, RegionSoundTimer = 20.f, SinceBegin = 0.f;
	UPROPERTY() TArray<TObjectPtr<class UAudioComponent>> LoopComponents;
};
