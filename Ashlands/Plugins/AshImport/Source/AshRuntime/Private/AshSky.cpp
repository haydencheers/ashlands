#include "AshSky.h"
#include "AshAmbience.h"
#include "AshAssets.h"
#include "AshLook.h"
#include "AshPlayer.h"
#include "Components/SkyAtmosphereComponent.h"
#include "AshScripts.h"
#include "AshReference.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "UObject/UObjectIterator.h"
#include "HAL/IConsoleManager.h"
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
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/VolumetricCloudComponent.h"
#include "AudioDevice.h"
#include "HAL/IConsoleManager.h"
#include "EngineUtils.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Texture2D.h"

#include "ash/world/Moons.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshSky, Log, All);

static const TCHAR* WeatherName(int32 W);

static const TCHAR* const GSkyRedMoon = TEXT("moon red");  // kept with what scripts have switched on (UAshReferenceState::Flags), so in every save
static TAutoConsoleVariable<float> CVarSkyStars(TEXT("ash.Sky.Stars"), 0.3f, TEXT("How bright the stars are"));
static TAutoConsoleVariable<float> CVarSkyMoon(TEXT("ash.Sky.Moon"), 0.7f, TEXT("How bright the moons are at night"));
static TAutoConsoleVariable<float> CVarSkyMoonByDay(TEXT("ash.Sky.MoonByDay"), 3.f, TEXT("How bright the moons are by day"));
static TAutoConsoleVariable<float> CVarSkyMoonSize(TEXT("ash.Sky.MoonSize"), 0.114f, TEXT("Half the width of Masser, as a tangent"));
static TAutoConsoleVariable<int32> CVarSkyDome(TEXT("ash.Sky.Dome"), 1, TEXT("0: the sky without stars and moons, to compare"));
static TAutoConsoleVariable<float> CVarSkyDrift(TEXT("ash.Sky.Drift"), 32.f, TEXT("Metres a second the clouds go for each part of the weather's cloud speed"));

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
	// Time stands still in menus and conversations, as in the original.
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (!bPaused && !(Sc && Sc->IsMenuMode()))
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
	bBegun = true;
	// Start in a weather rolled from the region, so arriving outside is not always clear.
	if (!bTold)
	{
		Current = Next = PickWeather();
		HoursToChange = FMath::FRandRange(0.5f, 1.f) * WeatherChangeHours;
		RestoreSavedWeather();
	}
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
	float Cover = -0.4f, Storm = 0.f;  // volumetric cloud coverage (engine material, default -0.2) and storm look
};
static FAshWeatherLook LookFor(int32 W)
{
	FAshWeatherLook L;
	switch (EAshWeather(W))
	{
	case EAshWeather::Clear:    break;
	case EAshWeather::Cloudy:   L.Sun = 0.6f;  L.Sky = 0.9f;  L.Fog = 0.03f; L.FogColor = FLinearColor(0.5f, 0.55f, 0.62f); L.Cover = 0.05f; break;
	case EAshWeather::Foggy:    L.Sun = 0.35f; L.Sky = 0.85f; L.Fog = 0.25f; L.FogColor = FLinearColor(0.6f, 0.63f, 0.66f); L.Cover = 0.1f; break;
	case EAshWeather::Overcast: L.Sun = 0.25f; L.Sky = 0.75f; L.Fog = 0.06f; L.FogColor = FLinearColor(0.5f, 0.52f, 0.55f); L.Exposure = -0.3f; L.Cover = 0.45f; break;
	case EAshWeather::Rain:     L.Sun = 0.15f; L.Sky = 0.6f;  L.Fog = 0.09f; L.FogColor = FLinearColor(0.4f, 0.44f, 0.5f);  L.Exposure = -0.5f; L.Cover = 0.5f; L.Storm = 0.4f; break;
	case EAshWeather::Thunder:  L.Sun = 0.08f; L.Sky = 0.5f;  L.Fog = 0.11f; L.FogColor = FLinearColor(0.32f, 0.35f, 0.42f); L.Exposure = -0.7f; L.Cover = 0.6f; L.Storm = 1.f; break;
	case EAshWeather::Ash:      L.Sun = 0.3f;  L.Sky = 0.6f;  L.Fog = 0.3f;  L.FogColor = FLinearColor(0.55f, 0.36f, 0.22f); L.Exposure = -0.3f; L.Cover = 0.3f; break;
	case EAshWeather::Blight:   L.Sun = 0.3f;  L.Sky = 0.6f;  L.Fog = 0.3f;  L.FogColor = FLinearColor(0.55f, 0.3f, 0.22f); L.Exposure = -0.3f; L.Cover = 0.3f; break;
	case EAshWeather::Snow:     L.Sun = 0.35f; L.Sky = 0.9f;  L.Fog = 0.12f; L.FogColor = FLinearColor(0.75f, 0.78f, 0.82f); L.Cover = 0.45f; break;
	case EAshWeather::Blizzard: L.Sun = 0.15f; L.Sky = 0.8f;  L.Fog = 0.4f;  L.FogColor = FLinearColor(0.8f, 0.82f, 0.86f); L.Cover = 0.6f; L.Storm = 0.5f; break;
	default: break;
	}
	return L;
}

// How much of the moons and stars gets through what hangs in the air (I; the clouds hide them by themselves).
static float OpenFor(int32 W)
{
	return W == int32(EAshWeather::Clear) ? 1.f : W == int32(EAshWeather::Cloudy) ? 0.7f : W == int32(EAshWeather::Foggy) ? 0.1f : 0.f;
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

bool AAshSky::RestoreSavedWeather()
{
	UGameInstance* GI = GetGameInstance();
	UAshClockSubsystem* Clock = GI ? GI->GetSubsystem<UAshClockSubsystem>() : nullptr;
	if (!Clock || Clock->SavedCurrent < 0 || Clock->WeatherRegion != RegionName) return false;
	// Carry on as if the weather had kept running while the player was indoors.
	const float Away = Clock->GetElapsedHours() - Clock->SavedAtHours;
	Current = Clock->SavedCurrent;
	Next = Clock->SavedNext;
	Blend = FMath::Min(1.f, Clock->SavedBlend + Away / FMath::Max(WeatherBlendHours, 0.01f));
	if (Blend >= 1.f) Current = Next;
	HoursToChange = Clock->SavedHoursToChange - Away;
	UE_LOG(LogAshSky, Display, TEXT("Weather %s carried on (%.1f h away)"), WeatherName(Next), Away);
	return true;
}

void AAshSky::StoreWeather()
{
	if (UGameInstance* GI = GetGameInstance())
		if (UAshClockSubsystem* Clock = GI->GetSubsystem<UAshClockSubsystem>())
		{
			Clock->WeatherRegion = RegionName;
			Clock->SavedCurrent = Current;
			Clock->SavedNext = Next;
			Clock->SavedBlend = Blend;
			Clock->SavedHoursToChange = HoursToChange;
			Clock->SavedAtHours = Clock->GetElapsedHours();
		}
}

void AAshSky::EndPlay(const EEndPlayReason::Type Reason)
{
	StoreWeather();
	Super::EndPlay(Reason);
}

void AAshSky::SetRegion(int32 Index)
{
	if (Index == RegionIndex || !Regions.IsValidIndex(Index)) return;
	const bool bFirst = RegionIndex < 0;
	RegionIndex = Index;
	const FAshRegionWeather& R = Regions[Index];
	RegionName = R.Name;
	WeatherChances = R.Chances;
	if (const UGameInstance* GI = GetGameInstance())
		if (const UAshReferenceState* RS = GI->GetSubsystem<UAshReferenceState>())
			if (const TArray<uint8>* Set = RS->RegionChances.Find(R.Name.ToLower())) WeatherChances = *Set;
	RegionSounds = R.Sounds;
	RegionSoundChances = R.SoundChances;
	UE_LOG(LogAshSky, Display, TEXT("Region %s"), *RegionName);
	// Before BeginPlay the first region just sets the chances BeginPlay rolls from.
	if (!bBegun) return;
	if (UAshReferenceState* RS = GetGameInstance() ? GetGameInstance()->GetSubsystem<UAshReferenceState>() : nullptr)
		if (int32 Told = 0; RS->WeatherToCome.RemoveAndCopyValue(R.Name.ToLower(), Told)) { ForceWeather(Told, bFirst); bTold = true; return; }
	const int32 W = PickWeather();
	if (bFirst) { if (!RestoreSavedWeather()) ForceWeather(W, true); }
	else if (W != Next) ForceWeather(W, false);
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
	const UAshAmbienceSubsystem* About = GetWorld()->GetSubsystem<UAshAmbienceSubsystem>();
	const bool bUnder = About && About->IsUnder();
	for (int32 I = 0; I < LoopComponents.Num(); ++I)
		if (UAudioComponent* A = LoopComponents[I])
		{
			const float W = (I == Next ? Blend : 0.f) + (I == Current ? 1.f - Blend : 0.f);  // Current == Next: Blend is 1
			A->SetVolumeMultiplier(FMath::Max(W * (bUnder ? 0.3f : 0.8f), 0.001f));
			A->SetLowPassFilterEnabled(bUnder);
			A->SetLowPassFilterFrequency(600.f);  // from under water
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
	// Region ambient sounds: every 1-5 s, roll each sound's chance in a random order and play the first hit.
	if (RegionSounds.Num() > 0 && !bUnder && (RegionSoundTimer -= DeltaTime) <= 0.f)
	{
		RegionSoundTimer = FMath::FRandRange(1.f, 5.f);  // Morrowind.ini, "Time Between Environmental Sounds": most of these are the wind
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

// Precipitation (remaster presentation, I): instanced streaks or flakes in a cylinder around the camera, moved on the
// CPU. Each drop traces down when it respawns and stops at the first surface, so it does not fall through roofs or
// into the ground. Kinds: 0 none, 1 rain, 2 ash, 3 snow.
struct FAshPrecipLook
{
	int32 Kind = 0, Count = 0;
	float Fall = 0.f;
	FVector Drift = FVector::ZeroVector;
	FVector Scale = FVector(0.01f);
	FLinearColor Color = FLinearColor::White;
	float Opacity = 0.3f;
};
static FAshPrecipLook PrecipFor(int32 W)
{
	FAshPrecipLook P;
	switch (EAshWeather(W))
	{
	case EAshWeather::Rain:     P.Kind = 1; P.Count = 2500; break;
	case EAshWeather::Thunder:  P.Kind = 1; P.Count = 4500; break;
	case EAshWeather::Ash:      P.Kind = 2; P.Count = 4000; break;
	case EAshWeather::Blight:   P.Kind = 2; P.Count = 4000; break;
	case EAshWeather::Snow:     P.Kind = 3; P.Count = 3500; break;
	case EAshWeather::Blizzard: P.Kind = 3; P.Count = 5000; break;
	default: break;
	}
	switch (P.Kind)
	{
	case 1: P.Fall = 950.f; P.Drift = FVector(80, 30, 0);   P.Scale = FVector(0.004f, 0.004f, 0.45f); P.Color = FLinearColor(0.3f, 0.33f, 0.37f); P.Opacity = 0.12f; break;
	case 2: P.Fall = 110.f; P.Drift = FVector(420, 180, 0); P.Scale = FVector(0.03f);                 P.Color = FLinearColor(0.16f, 0.12f, 0.09f); P.Opacity = 0.65f; break;
	case 3: P.Fall = 90.f;  P.Drift = FVector(60, 25, 0);   P.Scale = FVector(0.04f);                 P.Color = FLinearColor(1.f, 1.f, 1.f);      P.Opacity = 0.9f;  break;
	default: break;
	}
	if (EAshWeather(W) == EAshWeather::Blight) P.Color = FLinearColor(0.22f, 0.09f, 0.07f);
	if (EAshWeather(W) == EAshWeather::Blizzard) P.Drift = FVector(500, 200, 0);
	return P;
}

float AAshSky::RainNow() const
{
	const auto Of = [](int32 W) { const FAshPrecipLook P = PrecipFor(W); return P.Kind == 1 ? FMath::Min(1.f, P.Count / 3500.f) : 0.f; };
	return FMath::Lerp(Of(Current), Of(Next), Blend);
}

void AAshSky::UpdatePrecipitation(float DeltaTime)
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC || !PC->PlayerCameraManager || !PrecipitationMaterial) return;
	// The dominant weather decides the kind; the amount follows the blend.
	const int32 Main = Blend >= 0.5f ? Next : Current;
	FAshPrecipLook L = PrecipFor(Main);
	const FAshPrecipLook LA = PrecipFor(Current), LB = PrecipFor(Next);
	const float Amount = (LA.Kind == L.Kind ? 1.f - Blend : 0.f) + (LB.Kind == L.Kind ? Blend : 0.f);
	const int32 Count = L.Kind ? FMath::RoundToInt(L.Count * Amount) : 0;
	if (!Precip)
	{
		Precip = NewObject<UInstancedStaticMeshComponent>(this, TEXT("Precipitation"));
		Precip->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		PrecipMaterial = UMaterialInstanceDynamic::Create(PrecipitationMaterial, this);
		Precip->SetMaterial(0, PrecipMaterial);
		Precip->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Precip->SetCastShadow(false);
		Precip->SetVisibleInRayTracing(false);
		Precip->SetAffectDistanceFieldLighting(false);
		Precip->SetMobility(EComponentMobility::Movable);
		Precip->SetUsingAbsoluteLocation(true);
		Precip->SetupAttachment(RootComponent);
		Precip->RegisterComponent();
	}
	if (L.Kind != PrecipKind && L.Kind)
	{
		PrecipKind = L.Kind;
		DropPos.Reset();
		DropStopZ.Reset();
		// Streaks are stretched cubes; ash and snow flakes are small spheres.
		Precip->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, L.Kind == 1 ? TEXT("/Engine/BasicShapes/Cube.Cube") : TEXT("/Engine/BasicShapes/Sphere.Sphere")));
		Precip->SetMaterial(0, PrecipMaterial);
	}
	PrecipMaterial->SetVectorParameterValue(TEXT("Color"), L.Color);
	PrecipMaterial->SetScalarParameterValue(TEXT("Opacity"), L.Opacity);
	// Darker at night, with the sky.
	const float Dark = FMath::Clamp(LastSkyLight, 0.15f, 1.f);
	PrecipMaterial->SetScalarParameterValue(TEXT("Brightness"), Dark);

	const FVector Cam = PC->PlayerCameraManager->GetCameraLocation();
	const float R = PrecipitationRadius, Top = 1000.f, Bottom = 1200.f;
	FCollisionQueryParams Q(TEXT("AshPrecip"), false, PC->GetPawn());
	auto Respawn = [&](int32 I, bool bAnyHeight) {
		const float A = FMath::FRandRange(0.f, 2.f * PI), D = R * FMath::Sqrt(FMath::FRand());
		// Spawn upwind so drift carries drops across the view.
		FVector P(Cam.X + D * FMath::Cos(A), Cam.Y + D * FMath::Sin(A), Cam.Z + Top);
		FHitResult Hit;
		const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, P, P - FVector(0, 0, Top + Bottom), ECC_Visibility, Q);  // straight down: a wind-following trace hits far hillsides
		DropStopZ[I] = bHit ? float(Hit.ImpactPoint.Z) : float(Cam.Z - Bottom);
		if (bAnyHeight) P.Z = FMath::FRandRange(DropStopZ[I], float(P.Z));
		DropPos[I] = P;
	};
	const int32 Old = DropPos.Num();
	DropPos.SetNum(Count);
	DropStopZ.SetNum(Count);
	for (int32 I = Old; I < Count; ++I) Respawn(I, true);
	const FVector Step = (FVector(0, 0, -L.Fall) + L.Drift) * DeltaTime;
	const float Sway = L.Kind == 3 ? 30.f : 0.f;
	TArray<FTransform> T;
	T.SetNum(Count);
	const double Now = GetWorld()->GetTimeSeconds();
	for (int32 I = 0; I < Count; ++I)
	{
		FVector& P = DropPos[I];
		P += Step;
		// Landed: back to the top. Blown or left out of the cylinder: anywhere in it, at any height, or slow
		// windblown ash would never get below the spawn height.
		if (P.Z < DropStopZ[I]) Respawn(I, false);
		else if (FVector::DistSquared2D(P, Cam) > R * R * 1.3f || P.Z > Cam.Z + Top + 200.f) Respawn(I, true);
		FVector Shown = P;
		if (Sway > 0.f) Shown.X += Sway * FMath::Sin(float(Now) * 1.3f + I);
		// A drop right before the eye would be a white bar across the picture.
		const bool bInEye = FVector::DistSquared2D(Shown, Cam) < FMath::Square(100.f);
		T[I] = FTransform(FQuat::Identity, Shown, bInEye ? FVector::ZeroVector : L.Scale);
	}
	if (Precip->GetInstanceCount() != Count)
	{
		Precip->ClearInstances();
		Precip->AddInstances(T, false, true);
	}
	else if (Count > 0)
		Precip->BatchUpdateInstancesTransforms(0, T, true, true, true);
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
		UpdatePrecipitation(DeltaTime);
		DriftClouds(DeltaTime);
		if (const APlayerController* PC = GetWorld()->GetFirstPlayerController(); PC && PC->PlayerCameraManager)
			AshLook::WatchPace(GetWorld(), FString::Printf(TEXT("%s, weather %d, hour %.1f, %d drops"), *PC->PlayerCameraManager->GetCameraLocation().ToCompactString(), Current, Hour, DropPos.Num()));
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

// The night sky: a ball round the eye with the engine's own air on it, and behind that stars and the two moons (spec/world.md §4).
// Returns where the night's light comes from: the brighter moon, else as before there were any.
FVector AAshSky::Heavens(float Hour, float SunUp, const FVector& NoMoon)
{
	const UGameInstance* GI = GetGameInstance();
	const UAshClockSubsystem* Clock = GI ? GI->GetSubsystem<UAshClockSubsystem>() : nullptr;
	const int32 Day = Clock ? Clock->GetDay() : 0;
	const UAshReferenceState* State = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
	Night.bRed = State && State->Flags.Contains(GSkyRedMoon);
	const float Open = FMath::Lerp(OpenFor(Current), OpenFor(Next), Blend);

	ash::world::MoonNow Moons[2] = {ash::world::moonAt(ash::world::masser(), Day, Hour), ash::world::moonAt(ash::world::secunda(), Day, Hour)};
	if (Night.bRed)
	{
		// The hunt's moon is full and up from dusk to dawn, whatever the day (remaster, I).
		ash::world::MoonData Hunt = ash::world::secunda();
		Hunt.dailyIncrement = 0.f;
		Hunt.firstRise = 12.5f;
		Moons[1] = ash::world::moonAt(Hunt, Day + 1, Hour);
		Moons[1].phase = 4;
		Moons[1].lit = 1.f;
	}
	Night.Stars = ash::world::starsAt(Hour, SunriseHour, SunsetHour) * (1.f - SunUp) * Open;
	float Best = 0.05f;
	FVector From = NoMoon;
	for (int32 I = 0; I < 2; ++I)
	{
		Night.Shown[I] = Moons[I].shown * Open;
		Night.Phase[I] = Moons[I].phase;
		const float Gives = Moons[I].shown * Moons[I].lit * (I == 0 ? 1.f : 0.7f);
		if (Gives > Best) { Best = Gives; From = FVector(Moons[I].to[0], Moons[I].to[1], Moons[I].to[2]); }
	}
	Night.Light = From == NoMoon ? 0.f : Best;

	const UWorld* World = GetWorld();
	const APlayerController* PC = World && World->IsGameWorld() ? World->GetFirstPlayerController() : nullptr;
	if (!Dome && PC)
	{
		UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Ashlands/Materials/M_AshSky.M_AshSky"));
		if (!Master) return From;
		Dome = NewObject<UStaticMeshComponent>(this, TEXT("Heavens"));
		Dome->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")));
		DomeMaterial = UMaterialInstanceDynamic::Create(Master, this);
		Dome->SetMaterial(0, DomeMaterial);
		Dome->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Dome->SetCastShadow(false);
		Dome->SetVisibleInRayTracing(false);
		Dome->SetAffectDistanceFieldLighting(false);
		Dome->SetAffectDynamicIndirectLighting(false);
		Dome->SetMobility(EComponentMobility::Movable);
		Dome->SetUsingAbsoluteLocation(true);
		Dome->SetUsingAbsoluteScale(true);
		Dome->SetWorldScale3D(FVector(60000.f));  // 30 km: beyond the sea and the farthest land
		Dome->SetupAttachment(RootComponent);
		Dome->RegisterComponent();
	}
	if (!Dome || !DomeMaterial) return From;
	Dome->SetVisibility(CVarSkyDome.GetValueOnGameThread() != 0);
	if (PC && PC->PlayerCameraManager) Dome->SetWorldLocation(PC->PlayerCameraManager->GetCameraLocation());
	DomeMaterial->SetScalarParameterValue(TEXT("Stars"), Night.Stars * CVarSkyStars.GetValueOnGameThread());
	DomeMaterial->SetScalarParameterValue(TEXT("Turn"), float(FMath::Fmod((Day * 24.0 + Hour) / 24.0, 1.0) * UE_DOUBLE_TWO_PI));
	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(this);
	for (int32 I = 0; I < 2; ++I)
	{
		const ash::world::MoonData& M = I == 0 ? ash::world::masser() : ash::world::secunda();
		const FString Name = I == 0 ? TEXT("Masser") : TEXT("Secunda");
		if (Assets && Night.Shown[I] > 0.f && PhaseDrawn[I] != Night.Phase[I])
		{
			PhaseDrawn[I] = Night.Phase[I];
			const std::string File = std::string("tx_") + M.name + "_" + ash::world::phaseName(Night.Phase[I]) + ".tga";
			if (UTexture2D* T = Assets->Texture(File)) DomeMaterial->SetTextureParameterValue(FName(Name + TEXT("Picture")), T);
		}
		const FVector To(Moons[I].to[0], Moons[I].to[1], Moons[I].to[2]);
		// The left of its picture leads: a waxing moon is lit on the side of the sun that has gone down before it.
		const float Lean = FMath::DegreesToRadians(M.axisOffset);
		const FVector Side = FVector::CrossProduct(To, FVector(0, -FMath::Cos(Lean), FMath::Sin(Lean))).GetSafeNormal();
		DomeMaterial->SetVectorParameterValue(FName(Name + TEXT("To")), FLinearColor(To));
		DomeMaterial->SetVectorParameterValue(FName(Name + TEXT("Side")), FLinearColor(Side));
		DomeMaterial->SetScalarParameterValue(FName(Name + TEXT("Size")), CVarSkyMoonSize.GetValueOnGameThread() * M.size / 94.f);
		// By day it is a pale thing that has to hold its own against the blue.
		FLinearColor Light = FLinearColor::White * (Night.Shown[I] * FMath::Lerp(CVarSkyMoon.GetValueOnGameThread(), CVarSkyMoonByDay.GetValueOnGameThread(), SunUp));
		if (Night.Phase[I] == 0) Light = FLinearColor::Black;  // new: only the stars it covers tell
		if (I == 1 && Night.bRed) Light *= FLinearColor(3.f, 0.2f, 0.2f);  // Morrowind.ini, [Moons] Script Color 255,20,20
		DomeMaterial->SetVectorParameterValue(FName(Name + TEXT("Light")), Light);
		DomeMaterial->SetScalarParameterValue(FName(Name + TEXT("Hides")), Night.Shown[I]);
	}
	return From;
}

// Clouds move with the weather's own speed (Morrowind.ini, "Cloud Speed"), the way ash and snow are blown. In true time: "Timescale Clouds" is 0.
void AAshSky::DriftClouds(float DeltaTime)
{
	static const float Speeds[] = {1.25f, 2.f, 1.25f, 1.5f, 2.f, 3.f, 7.f, 9.f, 1.5f, 7.5f};
	const auto Of = [](int32 W) { return Speeds[FMath::Clamp(W, 0, 9)]; };
	const float Metres = CVarSkyDrift.GetValueOnGameThread() * FMath::Lerp(Of(Current), Of(Next), Blend) * DeltaTime;
	CloudsMoved += Metres;
	const FVector2D Way = FVector2D(0.92, 0.39) * (CloudsMoved / 256000.0);  // its pattern repeats every 256 km
	if (CloudMaterial) CloudMaterial->SetVectorParameterValue(TEXT("Layout_GlobalTexturePlacement"), FLinearColor(float(-FMath::Frac(Way.X)), float(-FMath::Frac(Way.Y)), 0.f, 0.f));
}

void AAshSky::Apply(float Hour)
{
	const float DayLen = SunsetHour - SunriseHour;
	const AshLook::FAir Air = AshLook::Air();
	const bool bNewLook = LookSeen != AshLook::Version();
	LookSeen = AshLook::Version();
	// Sun phase runs a little past the horizon so it sinks below it rather than stopping on it.
	const float SunPhase = (Hour - SunriseHour) / DayLen;
	const FVector SunDir = ArcDirection(SunPhase, Air.bShafts ? Air.SunElevation : MaxSunElevation);
	// Moon: the opposite arc, rising at sunset.
	float MoonHour = Hour - SunsetHour;
	if (MoonHour < 0.f) MoonHour += 24.f;
	FVector MoonDir = ArcDirection(MoonHour / (24.f - DayLen), 50.f);

	// Daylight weight from the sun's height: 0 well below the horizon, 1 a little above it.
	const float SunUp = FMath::SmoothStep(-0.12f, 0.15f, float(SunDir.Z));
	// The night's light comes from a moon that can be seen; when that is another than before, it goes over to it slowly.
	const FVector Wanted = Heavens(Hour, SunUp, MoonDir);
	const float Passed = FMath::Abs(Hour - LitAtHour);
	LitAtHour = Hour;
	const bool bAtOnce = LitFrom.IsZero() || SunUp > 0.99f || (Passed > 0.2f && Passed < 23.8f);
	LitFrom = bAtOnce ? Wanted : FMath::VInterpNormalRotationTo(LitFrom, Wanted, GetWorld()->GetDeltaSeconds(), 1.5f);
	MoonDir = LitFrom;
	const float MoonUp = FMath::SmoothStep(-0.05f, 0.1f, float(MoonDir.Z)) * (1.f - SunUp);

	// Weather: blend the looks of the current and next weather.
	const FAshWeatherLook A = LookFor(Current), B = LookFor(Next);
	const float WSun = FMath::Lerp(A.Sun, B.Sun, Blend), WSky = FMath::Lerp(A.Sky, B.Sky, Blend);
	const float WExposure = FMath::Lerp(A.Exposure, B.Exposure, Blend);
	const float Flash = FlashTime > 0.f ? 6.f * FlashTime / 0.25f : 0.f;  // lightning: a short burst of extra light
	if (UVolumetricCloudComponent* VCC = Clouds ? Clouds->FindComponentByClass<UVolumetricCloudComponent>() : nullptr)
	{
		if (!CloudMaterial)
			if (UMaterialInterface* Base = VCC->GetMaterial())
			{
				CloudMaterial = UMaterialInstanceDynamic::Create(Base, this);
				VCC->SetMaterial(CloudMaterial);
			}
		if (CloudMaterial)
		{
			CloudMaterial->SetScalarParameterValue(TEXT("Cloud_GlobalCoverage"), FMath::Lerp(A.Cover, B.Cover, Blend));
			CloudMaterial->SetScalarParameterValue(TEXT("StormClouds"), FMath::Lerp(A.Storm, B.Storm, Blend));
		}
	}
	if (AExponentialHeightFog* F = Cast<AExponentialHeightFog>(Fog))
	{
		UExponentialHeightFogComponent* FC = F->GetComponent();
		float Thick = FMath::Lerp(A.Fog, B.Fog, Blend) * Air.Fog;
		// Fog that takes real light is thinner to the eye: rain and storms get some back.
		if (Air.bShafts) Thick *= 1.f + 0.6f * FMath::SmoothStep(0.03f, 0.09f, Thick);
		const AAshPlayerCharacter* Me = Cast<AAshPlayerCharacter>(GetWorld()->GetFirstPlayerController() ? GetWorld()->GetFirstPlayerController()->GetPawn() : nullptr);
		const bool bMurk = Me && Me->IsCameraUnder();
		if (bMurk) Thick = AshLook::kMurk;
		FC->SetFogDensity(Thick);
		const float Light = FMath::Lerp(0.08f, 1.f, FMath::SmoothStep(-0.35f, 0.1f, float(SunDir.Z)));  // fog darkens at night
		if (bNewLook)
		{
			FC->SetVolumetricFog(Air.bShafts);
			FC->SetVolumetricFogDistance(9000.f);
			FC->SetVolumetricFogScatteringDistribution(0.5f);
			FExponentialHeightFogData Low;  // the mist lies at the height of the water
			Low.FogDensity = Air.Mist;
			Low.FogHeightFalloff = 0.6f;
			Low.FogHeightOffset = 0.f;
			FC->SetSecondFogData(Low);
			for (TActorIterator<ASkyAtmosphere> It(GetWorld()); It; ++It)
				if (USkyAtmosphereComponent* Sky = It->GetComponent())
					Sky->SetMieScatteringScale(GetDefault<USkyAtmosphereComponent>()->MieScatteringScale * Air.Haze);
		}
		FC->SetFogInscatteringColor(bMurk ? FLinearColor(0.1f, 0.25f, 0.28f) * Light : FLinearColor::LerpUsingHSV(A.FogColor, B.FogColor, Blend) * Light);
	}

	if (ADirectionalLight* S = Cast<ADirectionalLight>(Sun))
	{
		S->SetActorRotation((-SunDir).Rotation());
		S->GetLightComponent()->SetIntensity(SunLux * Air.Sun * SunUp * WSun + Flash * (1.f - SunUp));
		if (bNewLook) S->GetLightComponent()->SetLightColor(Air.SunColour);
		S->GetLightComponent()->SetVisibility(SunUp > 0.001f || Flash > 0.f);
	}
	// Clouds take less from the night than from the day: rain left a tenth of the moon, and nothing could be seen (D118).
	const AshLook::FNight AtNight = AshLook::Night();
	if (ADirectionalLight* M = Cast<ADirectionalLight>(Moon))
	{
		M->SetActorRotation((-MoonDir).Rotation());
		M->GetLightComponent()->SetIntensity(MoonLux * MoonUp * AtNight.Moon * (1.f + 0.35f * Night.Light) * FMath::Max(WSun, AtNight.Cloud));
		M->GetLightComponent()->SetLightColor(FMath::Lerp(MoonColour, FLinearColor(1.f, 0.45f, 0.4f), Night.bRed ? 0.45f * Night.Shown[1] : 0.f));  // under the hunt's moon
		M->GetLightComponent()->SetVisibility(MoonUp > 0.001f);
	}
	if (APostProcessVolume* PP = Cast<APostProcessVolume>(PostProcess))
	{
		if (bNewLook) AshLook::DressPicture(PP->Settings);
		PP->Settings.bOverride_AutoExposureBias = true;
		// Exposure follows a wider twilight band than the sun light, so dusk keeps the sky glow before the moon rises.
		const float Twilight = FMath::SmoothStep(-0.35f, 0.1f, float(SunDir.Z));
		PP->Settings.AutoExposureBias = FMath::Lerp(NightExposureBias, 0.f, Twilight) + WExposure + Air.Exposure;
	}
	if (ASkyLight* SL = Cast<ASkyLight>(SkyLight))
	{
		USkyLightComponent* C = SL->GetLightComponent();
		// Twilight band, as for exposure: the sky still lights the ground for a while after sunset.
		const float Twilight = FMath::SmoothStep(-0.35f, 0.1f, float(SunDir.Z));
		C->SetIntensity(FMath::Lerp(NightSkyIntensity * AtNight.Sky * FMath::Max(WSky, AtNight.Cloud), DaySkyIntensity * WSky, Twilight) * (1.f + 1.5f * (Twilight - SunUp)) * Air.Sky);
		LastSkyLight = Twilight;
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

// Ash.MatParams <material path>: list a material's scalar, vector and texture parameters (development).
static FAutoConsoleCommand GAshMatParamsCommand(
	TEXT("Ash.MatParams"), TEXT("Ash.MatParams <material path>: list its parameters"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
		if (A.Num() < 1) return;
		UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, *A[0]);
		if (!M) { UE_LOG(LogAshSky, Display, TEXT("No material %s"), *A[0]); return; }
		TArray<FMaterialParameterInfo> Infos;
		TArray<FGuid> Ids;
		M->GetAllScalarParameterInfo(Infos, Ids);
		for (const FMaterialParameterInfo& I : Infos)
		{
			float V = 0.f;
			M->GetScalarParameterValue(I, V);
			UE_LOG(LogAshSky, Display, TEXT("  scalar %s = %g"), *I.Name.ToString(), V);
		}
		M->GetAllVectorParameterInfo(Infos, Ids);
		for (const FMaterialParameterInfo& I : Infos) UE_LOG(LogAshSky, Display, TEXT("  vector %s"), *I.Name.ToString());
		M->GetAllTextureParameterInfo(Infos, Ids);
		for (const FMaterialParameterInfo& I : Infos) UE_LOG(LogAshSky, Display, TEXT("  texture %s"), *I.Name.ToString());
	}));

void AAshSky::SetMoonRed(bool bRed)
{
	if (UAshReferenceState* State = GetGameInstance() ? GetGameInstance()->GetSubsystem<UAshReferenceState>() : nullptr)
	{
		if (bRed) State->Flags.Add(GSkyRedMoon);
		else State->Flags.Remove(GSkyRedMoon);
	}
}

// Ash.SunShadow <0 plain, 1 rays> [cascades] [map size]: ways to draw the sun's shadows, side by side.
static FAutoConsoleCommandWithWorldAndArgs GAshSunShadowCmd(TEXT("Ash.SunShadow"), TEXT("Ash.SunShadow <0 maps|1 rays> [cascades] [map size]: how the sun's shadows are drawn"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
		const bool bRays = A.Num() > 0 && A[0] == TEXT("1");
		for (TObjectIterator<UDirectionalLightComponent> It; It; ++It)
		{
			if (It->GetWorld() != W) continue;
			It->SetCastRaytracedShadows(bRays ? ECastRayTracedShadow::Enabled : ECastRayTracedShadow::Disabled);
			if (A.Num() > 1) It->SetDynamicShadowCascades(FCString::Atoi(*A[1]));
		}
		if (IConsoleVariable* C = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Shadow.MaxCSMResolution")); C && A.Num() > 2) C->Set(FCString::Atoi(*A[2]), ECVF_SetByConsole);
	}));
