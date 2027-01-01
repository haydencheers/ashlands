#include "AshLook.h"
#include "EngineUtils.h"
#include "HAL/PlatformMemory.h"
#include "RenderTimer.h"
#include "RHI.h"
#include "UObject/UObjectIterator.h"
#include "AshOptions.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Containers/Ticker.h"
#include "DynamicRHI.h"
#include "Engine/Engine.h"
#include "Engine/Scene.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "RenderUtils.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshLook, Log, All);

namespace
{
int32 GForced = -1;  // Ash.Light: 0 classic, 1 unreal, over the player's option
int32 GVersion = 1;
constexpr bool kCardsByDefault = true;  // since 1 January 2027; -AshCards=0 for the other way

// The numbers of the unreal look, tuned by eye against the owner's references (mood only). Changing one shows at once.
void LookChanged(IConsoleVariable*) { AshLook::Refresh(); }
#define ASH_LOOK(Name, Value, Help) \
	TAutoConsoleVariable<float> CVar##Name(TEXT("ash.Look." #Name), Value, TEXT(Help), FConsoleVariableDelegate::CreateStatic(&LookChanged))
ASH_LOOK(SunElevation, 40.f, "Height of the noon sun in degrees");
ASH_LOOK(Sun, 1.25f, "Sunlight, on the classic");
ASH_LOOK(SunWarmth, 0.45f, "0 white, 1 very warm");
ASH_LOOK(Sky, 1.f, "Sky light, on the classic");
ASH_LOOK(Fog, 1.f, "Fog, on the classic");
ASH_LOOK(Haze, 2.5f, "Haze of the atmosphere, on the engine's");
ASH_LOOK(Mist, 0.07f, "Density of the low mist");
ASH_LOOK(Exposure, 0.f, "Exposure outdoors, EV over the classic");
ASH_LOOK(Contrast, 1.06f, "Contrast");
ASH_LOOK(Saturation, 1.f, "Saturation");
ASH_LOOK(Lamp, 1.9f, "Lamps in rooms, on the classic");
ASH_LOOK(LampOutside, 1.3f, "Lamps outdoors, on the classic");
ASH_LOOK(LampReach, 1.3f, "How far lamps outdoors shine, on the original's");
ASH_LOOK(NightMoon, 2.2f, "Moonlight, on the classic");
ASH_LOOK(NightSky, 1.8f, "Light of the night sky, on the classic");
ASH_LOOK(NightCloud, 0.6f, "How much of the night's light the worst weather leaves");
ASH_LOOK(RoomEven, 0.55f, "Even light of rooms, on the classic");
ASH_LOOK(RoomSun, 0.35f, "Shadowless light of rooms, on the classic");
ASH_LOOK(RoomLeak, 0.8f, "How much even light reaches closed rooms");
ASH_LOOK(RoomExposure, 0.5f, "Exposure of rooms, EV over the classic");
// Caves: darker, and their torches stronger. The owner chose it by pictures of Addamasartus (1 January 2027). In a cave with few lamps only in part.
ASH_LOOK(CaveEven, 0.25f, "Even light of caves, on the classic");
ASH_LOOK(CaveSun, 0.1f, "Shadowless light of caves, on the classic");
ASH_LOOK(CaveLamp, 3.f, "Lamps in caves, on the classic");
ASH_LOOK(CaveContrast, 1.12f, "Contrast in caves");
#undef ASH_LOOK

float GCave = 0.f;  // how much of a cave the place is
float Caved(float Room, float Cave) { return FMath::Lerp(Room, Cave, GCave); }

void Set(const TCHAR* Name, int32 V)
{
	if (IConsoleVariable* C = IConsoleManager::Get().FindConsoleVariable(Name)) C->Set(V, ECVF_SetByCode);
	else UE_LOG(LogAshLook, Warning, TEXT("No engine setting %s"), Name);
}
}  // namespace

bool AshLook::Supported() { return IsRayTracingEnabled(); }

bool AshLook::Unreal()
{
	const bool bWanted = GForced >= 0 ? GForced == 1 : AshOptions::UnrealLight();
	return bWanted && Supported();
}

int32 AshLook::Version() { return GVersion; }

// From the start, for models get what it needs when they are built (AshMarkRuntimeMesh).
bool AshLook::Cards()
{
	static const bool bCards = [] { int32 On = kCardsByDefault; return FParse::Value(FCommandLine::Get(), TEXT("AshCards="), On) ? On != 0 : bool(kCardsByDefault) || FParse::Param(FCommandLine::Get(), TEXT("AshCards")); }();
	return bCards && Supported();
}

void AshLook::Refresh()
{
	++GVersion;
	const bool b = Unreal();
	Set(TEXT("r.DynamicGlobalIlluminationMethod"), b ? 1 : 0);
	Set(TEXT("r.ReflectionMethod"), b ? 1 : 2);
	Set(TEXT("r.Water.SingleLayer.Reflection.Denoising"), b ? 1 : 0);  // without it, what moving water reflects is a pattern of dots; 0.25 ms at 4K
	// Not the engine's virtual shadow maps: they are made for Nanite. With thousands of plain meshes they cost more to draw, and the
	// graphics driver hung in them (D102).
	Set(TEXT("r.Shadow.Virtual.Enable"), 0);
	Set(TEXT("r.MegaLights.EnableForProject"), b ? 1 : 0);
	// Light where a ray lands is worked out there, or taken from what is kept on the surfaces, for which every model needs its cards.
	Set(TEXT("r.Lumen.HardwareRayTracing.LightingMode"), b && !Cards() ? 1 : 0);
	// One after another on the graphics card, not beside the shadows: each time the driver hung, these steps ran at the same moment (D102).
	for (const TCHAR* Name : {TEXT("r.Lumen.AsyncCompute"), TEXT("r.LumenScene.Lighting.AsyncCompute"), TEXT("r.Lumen.DiffuseIndirect.AsyncCompute"),
		TEXT("r.Lumen.Reflections.AsyncCompute"), TEXT("r.Lumen.WorldCache.AsyncCompute")}) Set(Name, b ? 0 : 1);
	if (b)
	{
		// A town's shapes need more than the engine's 400 MB; it says so in red on the screen from a fifth of it on.
		Set(TEXT("r.RayTracing.ResidentGeometryMemoryPoolSizeInMB"), 2048);  // the towns of the large plugins want 1.1 GB
		Set(TEXT("r.RayTracing.Debug.GeometryMemoryPool.AlwaysResidentWarningPercentage"), 80);
	}
	UE_LOG(LogAshLook, Display, TEXT("Light: %s%s"), b ? TEXT("unreal") : TEXT("classic"), Supported() ? TEXT("") : TEXT(" (no ray tracing here)"));
}

void AshLook::SetCave(float How) { GCave = FMath::Clamp(How, 0.f, 1.f); }
float AshLook::Cave() { return GCave; }

float AshLook::LampReach() { return CVarLampReach.GetValueOnGameThread(); }
AshLook::FNight AshLook::Night() { return {CVarNightMoon.GetValueOnGameThread(), CVarNightSky.GetValueOnGameThread(), CVarNightCloud.GetValueOnGameThread()}; }

float AshLook::LampScale(bool bOpenAir)
{
	return !Unreal() ? 1.f : bOpenAir ? CVarLampOutside.GetValueOnGameThread() : GCave > 0.f ? CVarCaveLamp.GetValueOnGameThread() : CVarLamp.GetValueOnGameThread();
}

void AshLook::DressLamp(UPointLightComponent* Lamp, float Classic, bool bOpenAir)
{
	const bool b = Unreal();
	Lamp->SetIntensity(Classic * LampScale(bOpenAir));
	Lamp->SetCastShadows(b);
	Lamp->SetSourceRadius(b ? 4.f : 0.f);
	// A lamp stands inside its own mesh: shadows start outside it.
	Lamp->SetVolumetricScatteringIntensity(b ? (bOpenAir ? 0.45f : 1.f) : 0.f);  // in the haze of a rainy noon the whole square glowed
}

void AshLook::DressPicture(FPostProcessSettings& P)
{
	const bool b = Unreal();
	P.bOverride_ColorContrast = P.bOverride_ColorSaturation = b;
	const float C = Caved(CVarContrast.GetValueOnGameThread(), CVarCaveContrast.GetValueOnGameThread()), S = CVarSaturation.GetValueOnGameThread();
	P.ColorContrast = FVector4(1, 1, 1, C);
	P.ColorSaturation = FVector4(1, 1, 1, S);
	// Shadows stay readable beside a bright sky, without greying the whole picture.
	P.bOverride_LocalExposureShadowContrastScale = P.bOverride_LocalExposureHighlightContrastScale = b;
	P.LocalExposureShadowContrastScale = 0.8f;
	P.LocalExposureHighlightContrastScale = 0.85f;
}

void AshLook::DressRoom(USkyLightComponent* Even, float ClassicEven, UDirectionalLightComponent* Sun, float ClassicSun, FPostProcessSettings& P, float ClassicExposure)
{
	const bool b = Unreal();
	if (Even) Even->SetIntensity(ClassicEven * (b ? Caved(CVarRoomEven.GetValueOnGameThread(), CVarCaveEven.GetValueOnGameThread()) : 1.f));
	if (Sun) Sun->SetIntensity(ClassicSun * (b ? Caved(CVarRoomSun.GetValueOnGameThread(), CVarCaveSun.GetValueOnGameThread()) : 1.f));
	P.AutoExposureBias = ClassicExposure + (b ? CVarRoomExposure.GetValueOnGameThread() : 0.f);
	P.bOverride_LumenSkylightLeaking = P.bOverride_LumenFullSkylightLeakingDistance = b;
	P.LumenSkylightLeaking = CVarRoomLeak.GetValueOnGameThread();
	P.LumenFullSkylightLeakingDistance = 100.f;
	DressPicture(P);
}

// Outdoors as well some daylight reaches where the sky cannot be seen: the covered ramps of Vivec were black at noon (the owner, 31 December). The
// original lights all there is outdoors evenly. It grows with the distance from what is in the way, so that corners stay dark.
static TAutoConsoleVariable<float> CVarOpenLeak(TEXT("Ash.OpenLeak"), 0.28f, TEXT("Outdoors: share of the sky's light that gets where the sky cannot be seen"));
void AshLook::DressOutdoors(FPostProcessSettings& P)
{
	const bool b = Unreal();
	P.bOverride_LumenSkylightLeaking = P.bOverride_LumenFullSkylightLeakingDistance = b;
	P.LumenSkylightLeaking = CVarOpenLeak.GetValueOnGameThread();
	P.LumenFullSkylightLeakingDistance = 250.f;
}

AshLook::FAir AshLook::Air()
{
	FAir A;
	if (!Unreal()) return A;
	A.SunElevation = CVarSunElevation.GetValueOnGameThread();
	A.Sun = CVarSun.GetValueOnGameThread();
	A.Sky = CVarSky.GetValueOnGameThread();
	A.Fog = CVarFog.GetValueOnGameThread();
	A.Exposure = CVarExposure.GetValueOnGameThread();
	A.SunColour = FMath::Lerp(FLinearColor::White, FLinearColor(1.f, 0.72f, 0.42f), CVarSunWarmth.GetValueOnGameThread());
	A.Haze = CVarHaze.GetValueOnGameThread();
	A.Mist = CVarMist.GetValueOnGameThread();
	A.bShafts = true;
	return A;
}

static FAutoConsoleCommand GAshLightCommand(
	TEXT("Ash.Light"), TEXT("Ash.Light [classic|unreal|option]: set the look of light and air for this session, or go back to the option; the log says which is on"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
		if (A.Num() > 0) GForced = A[0] == TEXT("classic") ? 0 : A[0] == TEXT("unreal") ? 1 : -1;
		AshLook::Refresh();
	}));

// Ash.Speed <seconds> [name]: the average frame over that time (tests).
static FAutoConsoleCommand GAshSpeedCommand(
	TEXT("Ash.Speed"), TEXT("Ash.Speed <seconds> [name]: log the average frame and graphics time over that long"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
		const double Until = FPlatformTime::Seconds() + (A.Num() > 0 ? FCString::Atod(*A[0]) : 3.0);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[Until, From = FPlatformTime::Seconds(), Name = A.Num() > 1 ? A[1] : FString(), Frames = 0, Gpu = 0.0, Last = FPlatformTime::Seconds(), Worst = 0.0, Over25 = 0, Over50 = 0, Over100 = 0, Game = 0.0, Draw = 0.0, Rhi = 0.0](float) mutable {
				Game += FPlatformTime::ToMilliseconds(GGameThreadTime);
				Draw += FPlatformTime::ToMilliseconds(GRenderThreadTime);
				Rhi += FPlatformTime::ToMilliseconds(GRHIThreadTime);
				++Frames;
				const double Took = FPlatformTime::Seconds() - Last;
				Last += Took;
				Worst = FMath::Max(Worst, Took);
				Over25 += Took > 0.025; Over50 += Took > 0.05; Over100 += Took > 0.1;
				Gpu += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
				const double Now = FPlatformTime::Seconds();
				if (Now < Until) return true;
				UE_LOG(LogAshLook, Display, TEXT("Speed %s: %.1f frames a second, graphics %.1f ms, longest frame %.0f ms, over 25/50/100 ms: %d/%d/%d; game %.1f, drawing %.1f, handing over %.1f ms"),
					*Name, Frames / (Now - From), Gpu / Frames, Worst * 1000.0, Over25, Over50, Over100, Game / Frames, Draw / Frames, Rhi / Frames);
				return false;
			}));
	}));

// Ash.Tally [name]: what is in the world and in memory, to see what piles up on a long walk (tests).
static void LogTally(UWorld* W, const TCHAR* Name)
{
		if (!W) return;
		TMap<FName, int32> Kinds, Awake;
		int32 Actors = 0, Components = 0, Leftover = 0;
		for (TActorIterator<AActor> It(W); It; ++It) ++Actors;
		for (TObjectIterator<UActorComponent> It; It; ++It)
		{
			if (It->GetWorld() != W) { if (!It->IsTemplate()) ++Leftover; continue; }
			++Components;
			++Kinds.FindOrAdd(It->GetClass()->GetFName());
			if (It->IsComponentTickEnabled() && It->IsRegistered()) ++Awake.FindOrAdd(It->GetClass()->GetFName());
		}
		const auto Top = [](TMap<FName, int32>& M) {
			M.ValueSort([](int32 L, int32 R) { return L > R; });
			FString S;
			int32 N = 0;
			for (const auto& [K, V] : M) if (++N <= 9) S += FString::Printf(TEXT(" %s %d"), *K.ToString(), V);
			return S;
		};
		const FPlatformMemoryStats Mem = FPlatformMemory::GetStats();
		UE_LOG(LogAshLook, Display, TEXT("Tally %s: %d actors, %d components, %d of no world, %d objects, %llu MB; components:%s; awake:%s"), Name, Actors, Components, Leftover,
			GUObjectArray.GetObjectArrayNumMinusAvailable(), Mem.UsedPhysical >> 20, *Top(Kinds), *Top(Awake));
}

static FAutoConsoleCommandWithWorldAndArgs GAshTallyCommand(
	TEXT("Ash.Tally"), TEXT("Ash.Tally [name]: log how many things of each kind are in the world, and the memory in use"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) { LogTally(W, A.Num() ? *A[0] : TEXT("")); }));

static TAutoConsoleVariable<float> CVarAshSlow(TEXT("Ash.Slow"), 45.f, TEXT("Below this many frames a second for three seconds, the log says what the game was doing"));

// A slowdown that only comes on a long play is caught where it happens.
void AshLook::WatchPace(UWorld* W, const FString& Where)
{
	static double From = 0.0, Said = -1000.0, Before = 0.0;
	static int32 Frames = 0;
	static double Game = 0.0, Draw = 0.0, Rhi = 0.0, Gpu = 0.0, Worst = 0.0;
	if (!W || !FApp::CanEverRender() || W->IsPaused()) { From = 0.0; return; }
	const double Now = FPlatformTime::Seconds();
	const double Last = Now - Before;
	Before = Now;
	// Loading, or the window was left: that says nothing about the pace.
	if (From == 0.0 || Last > 0.5) { From = Now; Frames = 0; Game = Draw = Rhi = Gpu = Worst = 0.0; return; }
	++Frames;
	Game += FPlatformTime::ToMilliseconds(GGameThreadTime);
	Draw += FPlatformTime::ToMilliseconds(GRenderThreadTime);
	Rhi += FPlatformTime::ToMilliseconds(GRHIThreadTime);
	Gpu += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
	Worst = FMath::Max(Worst, Last);
	if (Now - From < 3.0) return;
	const double Rate = Frames / (Now - From);
	if (Rate < CVarAshSlow.GetValueOnGameThread() && Now - Said > 30.0)
	{
		Said = Now;
		UE_LOG(LogAshLook, Warning, TEXT("Slow: %.1f frames a second at %s; game %.1f, drawing %.1f, handing over %.1f, graphics %.1f ms, longest frame %.0f ms"),
			Rate, *Where, Game / Frames, Draw / Frames, Rhi / Frames, Gpu / Frames, Worst * 1000.0);
		LogTally(W, TEXT("while slow"));
	}
	From = Now;
	Frames = 0;
	Game = Draw = Rhi = Gpu = Worst = 0.0;
}
