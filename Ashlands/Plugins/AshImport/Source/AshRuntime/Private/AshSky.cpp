#include "AshSky.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/SkyLight.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/ExponentialHeightFog.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Engine/World.h"
#include "AudioDevice.h"
#include "HAL/IConsoleManager.h"
#include "EngineUtils.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshSky, Log, All);

static const TCHAR* WeatherName(int32 W);

void UAshClockSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UAshClockSubsystem::Tick));
}

void UAshClockSubsystem::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	Super::Deinitialize();
}

void UAshClockSubsystem::InitOnce(float StartHour, float Scale)
{
	if (bInit || Day > 0 || ElapsedHours > 0.05f) { bInit = true; return; }
	bInit = true;
	Hour = FMath::Fmod(StartHour, 24.f);
	TimeScale = Scale;
}

void UAshClockSubsystem::SetHour(float H)
{
	bInit = true;
	Hour = FMath::Fmod(FMath::Max(H, 0.f), 24.f);
}

bool UAshClockSubsystem::Tick(float DeltaTime)
{
	// Runs from the default start (9:00, x30) even when play starts in an interior; the first exterior to load
	// replaces the start with its stored globals only if no game time has passed yet.
	if (!bPaused)
	{
		Hour += DeltaTime * TimeScale / 3600.f;
		ElapsedHours += DeltaTime * TimeScale / 3600.f;
		while (Hour >= 24.f) { Hour -= 24.f; ++Day; }
	}
	return true;
}

AAshSky::AAshSky()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void AAshSky::BeginPlay()
{
	Super::BeginPlay();
	// Start in a weather rolled from the region, so arriving outside is not always clear.
	Current = Next = PickWeather();
	HoursToChange = FMath::FRandRange(0.5f, 1.f) * WeatherChangeHours;
	UE_LOG(LogAshSky, Display, TEXT("Region %s, weather %s"), *RegionName, WeatherName(Current));
	if (UGameInstance* GI = GetGameInstance())
		if (UAshClockSubsystem* Clock = GI->GetSubsystem<UAshClockSubsystem>()) Clock->InitOnce(StartHour, TimeScale);
}

// Weather looks (remaster values, tuned by eye; I). Scales apply to the sun or moon and the sky light; fog is the
// exponential height fog's density and inscattering colour; Loop is an index into WeatherLoops.
struct FAshWeatherLook
{
	float Sun = 1.f, Sky = 1.f, Fog = 0.02f;
	FLinearColor FogColor = FLinearColor(0.45f, 0.55f, 0.7f);
	float Exposure = 0.f;
};
static FAshWeatherLook LookFor(int32 W)
{
	FAshWeatherLook L;
	switch (EAshWeather(W))
	{
	case EAshWeather::Clear:    break;
	case EAshWeather::Cloudy:   L.Sun = 0.6f;  L.Sky = 0.9f;  L.Fog = 0.03f; L.FogColor = FLinearColor(0.5f, 0.55f, 0.62f); break;
	case EAshWeather::Foggy:    L.Sun = 0.35f; L.Sky = 0.85f; L.Fog = 0.25f; L.FogColor = FLinearColor(0.6f, 0.63f, 0.66f); break;
	case EAshWeather::Overcast: L.Sun = 0.25f; L.Sky = 0.75f; L.Fog = 0.06f; L.FogColor = FLinearColor(0.5f, 0.52f, 0.55f); L.Exposure = -0.3f; break;
	case EAshWeather::Rain:     L.Sun = 0.15f; L.Sky = 0.6f;  L.Fog = 0.09f; L.FogColor = FLinearColor(0.4f, 0.44f, 0.5f);  L.Exposure = -0.5f; break;
	case EAshWeather::Thunder:  L.Sun = 0.08f; L.Sky = 0.5f;  L.Fog = 0.11f; L.FogColor = FLinearColor(0.32f, 0.35f, 0.42f); L.Exposure = -0.7f; break;
	case EAshWeather::Ash:      L.Sun = 0.3f;  L.Sky = 0.6f;  L.Fog = 0.3f;  L.FogColor = FLinearColor(0.55f, 0.36f, 0.22f); L.Exposure = -0.3f; break;
	case EAshWeather::Blight:   L.Sun = 0.3f;  L.Sky = 0.6f;  L.Fog = 0.3f;  L.FogColor = FLinearColor(0.55f, 0.3f, 0.22f); L.Exposure = -0.3f; break;
	case EAshWeather::Snow:     L.Sun = 0.35f; L.Sky = 0.9f;  L.Fog = 0.12f; L.FogColor = FLinearColor(0.75f, 0.78f, 0.82f); break;
	case EAshWeather::Blizzard: L.Sun = 0.15f; L.Sky = 0.8f;  L.Fog = 0.4f;  L.FogColor = FLinearColor(0.8f, 0.82f, 0.86f); break;
	default: break;
	}
	return L;
}

static const TCHAR* WeatherName(int32 W)
{
	static const TCHAR* Names[] = {TEXT("clear"), TEXT("cloudy"), TEXT("foggy"), TEXT("overcast"), TEXT("rain"), TEXT("thunder"), TEXT("ash"), TEXT("blight"), TEXT("snow"), TEXT("blizzard")};
	return W >= 0 && W < int32(EAshWeather::Count) ? Names[W] : TEXT("?");
}

int32 AAshSky::PickWeather() const
{
	int32 Total = 0;
	for (uint8 C : WeatherChances) Total += C;
	if (Total <= 0) return 0;
	int32 Roll = FMath::RandRange(0, Total - 1);
	for (int32 I = 0; I < WeatherChances.Num(); ++I)
	{
		if (Roll < WeatherChances[I]) return I;
		Roll -= WeatherChances[I];
	}
	return 0;
}

void AAshSky::ForceWeather(int32 W, bool bInstant)
{
	W = FMath::Clamp(W, 0, int32(EAshWeather::Count) - 1);
	if (bInstant) { Current = Next = W; Blend = 1.f; }
	else { Current = Blend < 0.5f ? Current : Next; Next = W; Blend = 0.f; }
	HoursToChange = WeatherChangeHours;
	UE_LOG(LogAshSky, Display, TEXT("Weather %s -> %s (%s)"), WeatherName(Current), WeatherName(Next), bInstant ? TEXT("now") : TEXT("blending"));
}

void AAshSky::UpdateWeather(float DeltaTime, float GameHours)
{
	if (Blend < 1.f) Blend = FMath::Min(1.f, Blend + GameHours / FMath::Max(WeatherBlendHours, 0.01f));
	if (Blend >= 1.f) Current = Next;
	HoursToChange -= GameHours;
	if (HoursToChange <= 0.f)
	{
		const int32 W = PickWeather();
		if (W != Next) ForceWeather(W, false);
		else HoursToChange = WeatherChangeHours;
	}
	FlashTime = FMath::Max(0.f, FlashTime - DeltaTime);
	UpdateWeatherSounds(DeltaTime);
}

void AAshSky::UpdateWeatherSounds(float DeltaTime)
{
	SinceBegin += DeltaTime;
	if (SinceBegin < 2.f || !GetWorld()->GetAudioDevice()) return;  // audio created on the first ticks stays silent
	// One looping 2D component per weather that has a loop, faded by its share of the blend.
	// Created lazily and retried: on the first ticks the audio device may not be ready and creation fails.
	if (LoopComponents.Num() != WeatherLoops.Num()) LoopComponents.SetNum(WeatherLoops.Num());
	{
		for (int32 I = 0; I < WeatherLoops.Num(); ++I)
			if (WeatherLoops[I] && !LoopComponents[I])
			{
				LoopComponents[I] = UGameplayStatics::CreateSound2D(this, WeatherLoops[I], 1.f, 1.f, 0.f, nullptr, false, false);
				if (LoopComponents[I]) { LoopComponents[I]->SetVolumeMultiplier(0.001f); LoopComponents[I]->Play(); }
				UE_LOG(LogAshSky, Verbose, TEXT("Weather loop %s: %s"), *WeatherLoops[I]->GetName(), LoopComponents[I] ? TEXT("created") : TEXT("failed"));
			}
	}
	for (int32 I = 0; I < LoopComponents.Num(); ++I)
		if (UAudioComponent* A = LoopComponents[I])
		{
			const float W = (I == Next ? Blend : 0.f) + (I == Current ? 1.f - Blend : 0.f);  // Current == Next: Blend is 1
			A->SetVolumeMultiplier(FMath::Max(W * 0.8f, 0.001f));
			if (W > 0.01f && !A->IsPlaying()) { A->DestroyComponent(); LoopComponents[I] = nullptr; }  // rebuilt next tick
		}
	// Thunder: a clap every 8-25 s while thunder is the main weather, with a flash of light a moment before.
	const bool bThunder = (Blend >= 0.5f ? Next : Current) == int32(EAshWeather::Thunder);
	if (bThunder && ThunderSounds.Num() > 0 && (ThunderTimer -= DeltaTime) <= 0.f)
	{
		ThunderTimer = FMath::FRandRange(8.f, 25.f);
		FlashTime = 0.25f;
		if (USoundBase* S = ThunderSounds[FMath::RandRange(0, ThunderSounds.Num() - 1)])
			UGameplayStatics::PlaySound2D(this, S, FMath::FRandRange(0.6f, 1.f));
	}
	// Region ambient sounds: every 15-45 s, roll each sound's chance in a random order and play the first hit.
	if (RegionSounds.Num() > 0 && (RegionSoundTimer -= DeltaTime) <= 0.f)
	{
		RegionSoundTimer = FMath::FRandRange(15.f, 45.f);
		const int32 Start = FMath::RandRange(0, RegionSounds.Num() - 1);
		for (int32 K = 0; K < RegionSounds.Num(); ++K)
		{
			const int32 I = (Start + K) % RegionSounds.Num();
			const int32 Chance = RegionSoundChances.IsValidIndex(I) ? RegionSoundChances[I] : 0;
			if (RegionSounds[I] && FMath::RandRange(0, 99) < Chance)
			{
				UGameplayStatics::PlaySound2D(this, RegionSounds[I], 0.5f);
				UE_LOG(LogAshSky, Verbose, TEXT("Region sound %s"), *RegionSounds[I]->GetName());
				break;
			}
		}
	}
}

void AAshSky::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	float Hour = EditorHour;
	if (UGameInstance* GI = GetGameInstance())
		if (UAshClockSubsystem* Clock = GI->GetSubsystem<UAshClockSubsystem>()) Hour = Clock->GetHour();
	if (GetWorld() && GetWorld()->IsGameWorld())
	{
		float Hours = LastClockHour < 0.f ? 0.f : Hour - LastClockHour;
		if (Hours < 0.f) Hours += 24.f;
		LastClockHour = Hour;
		UpdateWeather(DeltaTime, Hours);
	}
	Apply(Hour);
}

// Direction towards a body that rises in the east (+X in UE), crosses the southern sky (+Y) and sets in the
// west; Phase 0 at rising, 1 at setting.
static FVector ArcDirection(float Phase, float MaxElevationDeg)
{
	const float A = PI * Phase;                       // 0..pi along the arc
	const float Elev = FMath::DegreesToRadians(MaxElevationDeg) * FMath::Sin(A);
	const float Az = A;                                // east (0) -> south (pi/2) -> west (pi)
	const FVector Horizontal(FMath::Cos(Az), FMath::Sin(Az) * 0.6f, 0.f);
	return (Horizontal.GetSafeNormal() * FMath::Cos(Elev) + FVector(0, 0, FMath::Sin(Elev))).GetSafeNormal();
}

void AAshSky::Apply(float Hour)
{
	const float DayLen = SunsetHour - SunriseHour;
	// Sun phase runs a little past the horizon so it sinks below it rather than stopping on it.
	const float SunPhase = (Hour - SunriseHour) / DayLen;
	const FVector SunDir = ArcDirection(SunPhase, MaxSunElevation);
	// Moon: the opposite arc, rising at sunset.
	float MoonHour = Hour - SunsetHour;
	if (MoonHour < 0.f) MoonHour += 24.f;
	const FVector MoonDir = ArcDirection(MoonHour / (24.f - DayLen), 50.f);

	// Daylight weight from the sun's height: 0 well below the horizon, 1 a little above it.
	const float SunUp = FMath::SmoothStep(-0.12f, 0.15f, float(SunDir.Z));
	const float MoonUp = FMath::SmoothStep(-0.05f, 0.1f, float(MoonDir.Z)) * (1.f - SunUp);

	// Weather: blend the looks of the current and next weather.
	const FAshWeatherLook A = LookFor(Current), B = LookFor(Next);
	const float WSun = FMath::Lerp(A.Sun, B.Sun, Blend), WSky = FMath::Lerp(A.Sky, B.Sky, Blend);
	const float WExposure = FMath::Lerp(A.Exposure, B.Exposure, Blend);
	const float Flash = FlashTime > 0.f ? 6.f * FlashTime / 0.25f : 0.f;  // lightning: a short burst of extra light
	if (AExponentialHeightFog* F = Cast<AExponentialHeightFog>(Fog))
	{
		UExponentialHeightFogComponent* FC = F->GetComponent();
		FC->SetFogDensity(FMath::Lerp(A.Fog, B.Fog, Blend));
		const float Light = FMath::Lerp(0.08f, 1.f, FMath::SmoothStep(-0.35f, 0.1f, float(SunDir.Z)));  // fog darkens at night
		FC->SetFogInscatteringColor(FLinearColor::LerpUsingHSV(A.FogColor, B.FogColor, Blend) * Light);
	}

	if (ADirectionalLight* S = Cast<ADirectionalLight>(Sun))
	{
		S->SetActorRotation((-SunDir).Rotation());
		S->GetComponent()->SetIntensity(SunLux * SunUp * WSun + Flash * (1.f - SunUp));
		S->GetComponent()->SetVisibility(SunUp > 0.001f || Flash > 0.f);
	}
	if (ADirectionalLight* M = Cast<ADirectionalLight>(Moon))
	{
		M->SetActorRotation((-MoonDir).Rotation());
		M->GetComponent()->SetIntensity(MoonLux * MoonUp * WSun);
		M->GetComponent()->SetVisibility(MoonUp > 0.001f);
	}
	if (APostProcessVolume* PP = Cast<APostProcessVolume>(PostProcess))
	{
		PP->Settings.bOverride_AutoExposureBias = true;
		// Exposure follows a wider twilight band than the sun light, so dusk keeps the sky glow before the moon rises.
		const float Twilight = FMath::SmoothStep(-0.35f, 0.1f, float(SunDir.Z));
		PP->Settings.AutoExposureBias = FMath::Lerp(NightExposureBias, 0.f, Twilight) + WExposure;
	}
	if (ASkyLight* SL = Cast<ASkyLight>(SkyLight))
	{
		USkyLightComponent* C = SL->GetLightComponent();
		// Twilight band, as for exposure: the sky still lights the ground for a while after sunset.
		const float Twilight = FMath::SmoothStep(-0.35f, 0.1f, float(SunDir.Z));
		C->SetIntensity(FMath::Lerp(NightSkyIntensity, DaySkyIntensity, Twilight) * (1.f + 1.5f * (Twilight - SunUp)) * WSky);
		// Real-time capture follows the atmosphere; nudge a recapture when the hour moves on noticeably.
		if (FMath::Abs(Hour - LastCaptureHour) > 0.1f)
		{
			LastCaptureHour = Hour;
			C->RecaptureSky();
		}
	}
}

static FAutoConsoleCommand GAshTimeCommand(
	TEXT("Ash.Time"), TEXT("Ash.Time <hour> [timescale]: set the game clock (0-24); Ash.Time pause / resume"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
		for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
		{
			UWorld* W = Ctx.World();
			if (!W || !W->IsGameWorld() || !W->GetGameInstance()) continue;
			UAshClockSubsystem* Clock = W->GetGameInstance()->GetSubsystem<UAshClockSubsystem>();
			if (!Clock) continue;
			if (A.Num() >= 1 && A[0] == TEXT("pause")) Clock->bPaused = true;
			else if (A.Num() >= 1 && A[0] == TEXT("resume")) Clock->bPaused = false;
			else if (A.Num() >= 1) Clock->SetHour(FCString::Atof(*A[0]));
			if (A.Num() >= 2) Clock->TimeScale = FCString::Atof(*A[1]);
			UE_LOG(LogAshSky, Display, TEXT("Game time %05.2f, day %d, time scale %.0f%s"), Clock->GetHour(), Clock->GetDay(), Clock->TimeScale, Clock->bPaused ? TEXT(" (paused)") : TEXT(""));
			return;
		}
	}));

static FAutoConsoleCommand GAshWeatherCommand(
	TEXT("Ash.Weather"), TEXT("Ash.Weather [name|index] [now]: show or set the weather (clear cloudy foggy overcast rain thunder ash blight snow blizzard)"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
		for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
		{
			UWorld* W = Ctx.World();
			if (!W || !W->IsGameWorld()) continue;
			for (TActorIterator<AAshSky> It(W); It; ++It)
			{
				if (A.Num() >= 1)
				{
					int32 Index = A[0].IsNumeric() ? FCString::Atoi(*A[0]) : -1;
					for (int32 I = 0; Index < 0 && I < int32(EAshWeather::Count); ++I)
						if (A[0].Equals(WeatherName(I), ESearchCase::IgnoreCase)) Index = I;
					if (Index >= 0) It->ForceWeather(Index, A.Num() >= 2 && A[1] == TEXT("now"));
				}
				UE_LOG(LogAshSky, Display, TEXT("Region %s: weather %s -> %s"), *It->RegionName, WeatherName(It->GetWeather()), WeatherName(It->GetNextWeather()));
				return;
			}
		}
	}));
