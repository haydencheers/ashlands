#include "AshOptions.h"
#include "HAL/IConsoleManager.h"
#include "AshAssets.h"
#include "AshLook.h"
#include "UObject/UObjectIterator.h"
#include "GameFramework/GameUserSettings.h"
#include "Engine/Engine.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"

namespace
{
const TCHAR* OptionSection()
{
	FString Test;
	return FParse::Value(FCommandLine::Get(), TEXT("AshSaves="), Test) ? TEXT("Ashlands.Test") : TEXT("Ashlands");
}

float Read(const TCHAR* Key, float Default)
{
	float V = Default;
	if (GConfig) GConfig->GetFloat(OptionSection(), Key, V, GGameUserSettingsIni);
	return V;
}

void Write(const TCHAR* Key, float V)
{
	if (!GConfig) return;
	GConfig->SetFloat(OptionSection(), Key, V, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

// The choice after the current one, round to the first.
void Cycle(const TCHAR* Key, float Now, std::initializer_list<float> Choices)
{
	for (float C : Choices)
		if (C > Now + 0.001f) { Write(Key, C); return; }
	Write(Key, *Choices.begin());
}
}  // namespace

float AshOptions::LookSensitivity() { return Read(TEXT("LookSensitivity"), 1.f); }
bool AshOptions::InvertY() { return Read(TEXT("InvertY"), 0.f) > 0.f; }
float AshOptions::FieldOfView() { return Read(TEXT("FieldOfView"), 90.f); }
float AshOptions::Volume() { return Read(TEXT("Volume"), 1.f); }
float AshOptions::AutosaveMinutes() { return Read(TEXT("AutosaveMinutes"), 5.f); }
int32 AshOptions::Quality() { return int32(Read(TEXT("Quality"), 3.f)); }

void AshOptions::NextLookSensitivity() { Cycle(TEXT("LookSensitivity"), LookSensitivity(), {0.25f, 0.5f, 0.75f, 1.f, 1.5f, 2.f, 3.f}); }
void AshOptions::ToggleInvertY() { Write(TEXT("InvertY"), InvertY() ? 0.f : 1.f); }
void AshOptions::NextFieldOfView() { Cycle(TEXT("FieldOfView"), FieldOfView(), {70.f, 80.f, 90.f, 100.f, 110.f}); }
void AshOptions::NextVolume() { Cycle(TEXT("Volume"), Volume(), {0.f, 0.25f, 0.5f, 0.75f, 1.f}); Apply(); }
void AshOptions::NextAutosaveMinutes() { Cycle(TEXT("AutosaveMinutes"), AutosaveMinutes(), {0.f, 2.f, 5.f, 10.f, 20.f}); }

void AshOptions::NextQuality()
{
	Cycle(TEXT("Quality"), float(Quality()), {0.f, 1.f, 2.f, 3.f});
	if (UGameUserSettings* G = GEngine ? GEngine->GetGameUserSettings() : nullptr)
	{
		G->SetOverallScalabilityLevel(Quality());
		G->ApplyNonResolutionSettings();
		G->SaveSettings();
	}
}

void AshOptions::Apply()
{
	FApp::SetVolumeMultiplier(Volume());
	if (GEngine) GEngine->DisplayGamma = Brightness();
}

float AshOptions::VoiceVolume() { return Read(TEXT("VoiceVolume"), 1.f); }
bool AshOptions::Subtitles() { return Read(TEXT("Subtitles"), 1.f) > 0.f; }
float AshOptions::Brightness() { return Read(TEXT("Brightness"), 2.2f); }
bool AshOptions::FullScreen()
{
	const UGameUserSettings* G = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	return G && G->GetFullscreenMode() != EWindowMode::Windowed;
}
void AshOptions::NextVoiceVolume() { Cycle(TEXT("VoiceVolume"), VoiceVolume(), {0.f, 0.25f, 0.5f, 0.75f, 1.f}); }
bool AshOptions::UnrealLight() { return Read(TEXT("UnrealLight"), 1.f) > 0.f; }
bool AshOptions::SmoothModels() { return Read(TEXT("SmoothModels"), 0.f) > 0.f; }
void AshOptions::ToggleSmoothModels()
{
	Write(TEXT("SmoothModels"), SmoothModels() ? 0.f : 1.f);
	for (TObjectIterator<UAshAssetSubsystem> It; It; ++It) if (!It->IsTemplate() && It->GetGameInstance()) It->SetSmooth(SmoothModels());
}
bool AshOptions::RealFire() { return Read(TEXT("RealFire"), 1.f) > 0.f; }
void AshOptions::ToggleRealFire()
{
	Write(TEXT("RealFire"), RealFire() ? 0.f : 1.f);
	for (TObjectIterator<UAshAssetSubsystem> It; It; ++It) if (!It->IsTemplate() && It->GetGameInstance()) It->SetRealFire(RealFire());
}
void AshOptions::ToggleUnrealLight() { Write(TEXT("UnrealLight"), UnrealLight() ? 0.f : 1.f); AshLook::Refresh(); }
void AshOptions::ToggleSubtitles() { Write(TEXT("Subtitles"), Subtitles() ? 0.f : 1.f); }
void AshOptions::NextBrightness() { Cycle(TEXT("Brightness"), Brightness(), {1.8f, 2.f, 2.2f, 2.5f, 2.8f}); Apply(); }
void AshOptions::ToggleFullScreen()
{
	if (UGameUserSettings* G = GEngine ? GEngine->GetGameUserSettings() : nullptr)
	{
		G->SetFullscreenMode(FullScreen() ? EWindowMode::Windowed : EWindowMode::WindowedFullscreen);
		if (!FullScreen()) G->SetScreenResolution(FIntPoint(1600, 900));
		else G->SetScreenResolution(G->GetDesktopResolution());
		G->ApplyResolutionSettings(false);
		G->SaveSettings();
	}
}

float AshOptions::MusicVolume() { return Read(TEXT("MusicVolume"), 1.f); }
float AshOptions::Difficulty() { return Read(TEXT("Difficulty"), 1.f); }
void AshOptions::NextMusicVolume() { Cycle(TEXT("MusicVolume"), MusicVolume(), {0.f, 0.25f, 0.5f, 0.75f, 1.f}); }
void AshOptions::NextDifficulty() { Cycle(TEXT("Difficulty"), Difficulty(), {0.5f, 0.75f, 1.f, 1.5f, 2.f}); }

bool AshOptions::ShowFps() { return Read(TEXT("ShowFps"), 0.f) > 0.f; }
bool AshOptions::SlowHealing() { return Read(TEXT("SlowHealing"), 1.f) > 0.f; }
float AshOptions::WalkingPace() { return Read(TEXT("WalkingPace"), 1.f); }
bool AshOptions::StarterSpells() { return Read(TEXT("StarterSpells"), 0.f) > 0.f; }
bool AshOptions::CompassEnemies() { return Read(TEXT("CompassEnemies"), 1.f) > 0.f; }
void AshOptions::ToggleShowFps() { Write(TEXT("ShowFps"), ShowFps() ? 0.f : 1.f); }
void AshOptions::ToggleSlowHealing() { Write(TEXT("SlowHealing"), SlowHealing() ? 0.f : 1.f); }
void AshOptions::NextWalkingPace() { Cycle(TEXT("WalkingPace"), WalkingPace(), {1.f, 1.1f, 1.2f, 1.3f, 1.4f, 0.8f, 0.9f}); }
void AshOptions::ToggleStarterSpells() { Write(TEXT("StarterSpells"), StarterSpells() ? 0.f : 1.f); }
void AshOptions::ToggleCompassEnemies() { Write(TEXT("CompassEnemies"), CompassEnemies() ? 0.f : 1.f); }

int32 AshOptions::MoreEnemies()
{
	static const float First = []() { float V = 0.f; FParse::Value(FCommandLine::Get(), TEXT("AshLively="), V); return V; }();  // for test runs with it on
	return FMath::Clamp(int32(Read(TEXT("MoreEnemies"), First)), 0, 2);
}
void AshOptions::NextMoreEnemies() { Cycle(TEXT("MoreEnemies"), float(MoreEnemies()), {0.f, 1.f, 2.f}); }

int32 AshOptions::GrassAndClutter()
{
	// Without graphics nobody sees it: test runs have it only where a case, or -AshScatter=, asks.
	static const float First = []() { float V = FApp::CanEverRender() ? 2.f : 0.f; FParse::Value(FCommandLine::Get(), TEXT("AshScatter="), V); return V; }();
	return FMath::Clamp(int32(Read(TEXT("GrassAndClutter"), First)), 0, 3);
}
void AshOptions::NextGrassAndClutter() { Cycle(TEXT("GrassAndClutter"), float(GrassAndClutter()), {0.f, 1.f, 2.f, 3.f}); }

void AshOptions::Set(const FString& Name, float Value) { Write(*Name, Value); }

void AshOptions::ResetTest()
{
	if (FString Test; GConfig && FParse::Value(FCommandLine::Get(), TEXT("AshSaves="), Test)) GConfig->EmptySection(TEXT("Ashlands.Test"), GGameUserSettingsIni);
}

// ---- Bindings ----

namespace
{
struct FBinding { const TCHAR* Name; FKey Default; };
const TArray<FBinding>& Bindings()
{
	static const TArray<FBinding> All = {
		{TEXT("Forward"), EKeys::W}, {TEXT("Back"), EKeys::S}, {TEXT("Left"), EKeys::A}, {TEXT("Right"), EKeys::D},
		{TEXT("Jump"), EKeys::SpaceBar}, {TEXT("Run"), EKeys::LeftShift}, {TEXT("Sneak"), EKeys::LeftControl},
		{TEXT("Attack"), EKeys::LeftMouseButton}, {TEXT("Block"), EKeys::RightMouseButton}, {TEXT("Ready weapon"), EKeys::F},
		{TEXT("Cast"), EKeys::Q}, {TEXT("Activate"), EKeys::E}, {TEXT("Rest"), EKeys::T}, {TEXT("Inventory"), EKeys::I},
		{TEXT("Character"), EKeys::C}, {TEXT("Magic"), EKeys::M}, {TEXT("Journal"), EKeys::J}, {TEXT("Map"), EKeys::N},
	};
	return All;
}
FString KeyEntry(const TCHAR* Action) { return FString(TEXT("Key_")) + FString(Action).Replace(TEXT(" "), TEXT("")); }
}

FKey AshOptions::Key(const TCHAR* Action)
{
	FString Stored;
	if (GConfig->GetString(TEXT("Ashlands"), *KeyEntry(Action), Stored, GGameUserSettingsIni) && !Stored.IsEmpty())
		if (const FKey Bound(*Stored); Bound.IsValid()) return Bound;
	for (const FBinding& B : Bindings())
		if (FCString::Stricmp(B.Name, Action) == 0) return B.Default;
	return EKeys::Invalid;
}

void AshOptions::SetKey(const TCHAR* Action, FKey To)
{
	// Whatever had the key takes the one given up, so that two actions never share one.
	const FKey Was = Key(Action);
	for (const FBinding& B : Bindings())
		if (FCString::Stricmp(B.Name, Action) != 0 && Key(B.Name) == To)
			GConfig->SetString(TEXT("Ashlands"), *KeyEntry(B.Name), *Was.ToString(), GGameUserSettingsIni);
	GConfig->SetString(TEXT("Ashlands"), *KeyEntry(Action), *To.ToString(), GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

void AshOptions::ResetKeys()
{
	for (const FBinding& B : Bindings()) GConfig->RemoveKey(TEXT("Ashlands"), *KeyEntry(B.Name), GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

TArray<const TCHAR*> AshOptions::BindingNames()
{
	TArray<const TCHAR*> Out;
	for (const FBinding& B : Bindings()) Out.Add(B.Name);
	return Out;
}

// Ash.Option <name> <value>: set an option by its name in the settings file (tests).
static FAutoConsoleCommand GAshOptionCmd(TEXT("Ash.Option"), TEXT("Ash.Option <name> <value>"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) { if (A.Num() > 1) AshOptions::Set(A[0], FCString::Atof(*A[1])); }));
