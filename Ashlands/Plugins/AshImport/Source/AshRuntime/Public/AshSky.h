// Game clock and exterior day/night (docs/importer.md "Time of day"). The clock lives in a game-instance
// subsystem so it keeps running through doors; AAshSky, placed in every exterior level by the importer, turns the
// hour into sun and moon angles, light intensities and sky-light level. Remaster values (I), tuned by eye; the
// start hour and time scale are Morrowind.esm's GameHour and TimeScale globals.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "AshSky.generated.h"

class UDirectionalLightComponent;
class USkyLightComponent;
class UExponentialHeightFogComponent;

UCLASS()
class ASHRUNTIME_API UAshClockSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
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

private:
	bool Tick(float DeltaTime);
	FTSTicker::FDelegateHandle TickHandle;
	bool bInit = false;
	float Hour = 9.f;
	int32 Day = 0;
	float ElapsedHours = 0.f;
};

UCLASS()
class ASHRUNTIME_API AAshSky : public AActor
{
	GENERATED_BODY()
public:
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
	UPROPERTY(EditAnywhere, Category = "Ash|Sky") float MoonLux = 0.25f;
	UPROPERTY(EditAnywhere, Category = "Ash|Sky") float DaySkyIntensity = 1.f;
	UPROPERTY(EditAnywhere, Category = "Ash|Sky") float NightSkyIntensity = 0.35f;
	// Auto-exposure would lift night back to day brightness; bias it down as the sun sets (EV).
	UPROPERTY(EditAnywhere, Category = "Ash|Sky") float NightExposureBias = -2.f;

	UPROPERTY(EditAnywhere, Category = "Ash|Sky") TObjectPtr<AActor> Sun;
	UPROPERTY(EditAnywhere, Category = "Ash|Sky") TObjectPtr<AActor> Moon;
	UPROPERTY(EditAnywhere, Category = "Ash|Sky") TObjectPtr<AActor> SkyLight;
	UPROPERTY(EditAnywhere, Category = "Ash|Sky") TObjectPtr<AActor> PostProcess;

	void Apply(float Hour);

private:
	float LastCaptureHour = -100.f;
};
