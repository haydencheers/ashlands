#include "AshSky.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/SkyLight.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshSky, Log, All);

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
	if (UGameInstance* GI = GetGameInstance())
		if (UAshClockSubsystem* Clock = GI->GetSubsystem<UAshClockSubsystem>()) Clock->InitOnce(StartHour, TimeScale);
}

void AAshSky::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	float Hour = EditorHour;
	if (UGameInstance* GI = GetGameInstance())
		if (UAshClockSubsystem* Clock = GI->GetSubsystem<UAshClockSubsystem>()) Hour = Clock->GetHour();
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

	if (ADirectionalLight* S = Cast<ADirectionalLight>(Sun))
	{
		S->SetActorRotation((-SunDir).Rotation());
		S->GetComponent()->SetIntensity(SunLux * SunUp);
		S->GetComponent()->SetVisibility(SunUp > 0.001f);
	}
	if (ADirectionalLight* M = Cast<ADirectionalLight>(Moon))
	{
		M->SetActorRotation((-MoonDir).Rotation());
		M->GetComponent()->SetIntensity(MoonLux * MoonUp);
		M->GetComponent()->SetVisibility(MoonUp > 0.001f);
	}
	if (APostProcessVolume* PP = Cast<APostProcessVolume>(PostProcess))
	{
		PP->Settings.bOverride_AutoExposureBias = true;
		// Exposure follows a wider twilight band than the sun light, so dusk keeps the sky glow before the moon rises.
		const float Twilight = FMath::SmoothStep(-0.35f, 0.1f, float(SunDir.Z));
		PP->Settings.AutoExposureBias = FMath::Lerp(NightExposureBias, 0.f, Twilight);
	}
	if (ASkyLight* SL = Cast<ASkyLight>(SkyLight))
	{
		USkyLightComponent* C = SL->GetLightComponent();
		// Twilight band, as for exposure: the sky still lights the ground for a while after sunset.
		const float Twilight = FMath::SmoothStep(-0.35f, 0.1f, float(SunDir.Z));
		C->SetIntensity(FMath::Lerp(NightSkyIntensity, DaySkyIntensity, Twilight) * (1.f + 1.5f * (Twilight - SunUp)));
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
