#include "AshOptions.h"
#include "HAL/IConsoleManager.h"
#include "AshAssets.h"
#include "AshLook.h"
#include "UObject/UObjectIterator.h"
#include "GameFramework/GameUserSettings.h"
#include "AudioDeviceManager.h"
#include "Engine/Engine.h"
#include "Engine/UserInterfaceSettings.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Sound/SoundClass.h"
#include "UnrealEngine.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"

namespace
{
bool TestRun()
{
	FString Test;
	return FParse::Value(FCommandLine::Get(), TEXT("AshSaves="), Test);
}

const TCHAR* OptionSection()
{
	return TestRun() ? TEXT("Ashlands.Test") : TEXT("Ashlands");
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
	if (UGameUserSettings* G = GEngine && !TestRun() ? GEngine->GetGameUserSettings() : nullptr)
	{
		G->SetOverallScalabilityLevel(Quality());
		G->ApplyNonResolutionSettings();
		G->SaveSettings();
	}
}

float AshOptions::VoiceVolume() { return Read(TEXT("VoiceVolume"), 1.f); }
bool AshOptions::Subtitles() { return Read(TEXT("Subtitles"), 1.f) > 0.f; }
float AshOptions::Brightness() { return Read(TEXT("Brightness"), 2.2f); }
void AshOptions::NextVoiceVolume() { Cycle(TEXT("VoiceVolume"), VoiceVolume(), {0.f, 0.25f, 0.5f, 0.75f, 1.f}); Apply(); }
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

// ---- The screen ----
// What the player has chosen is kept with the other options and set again at each start; until then the screen is as the game was
// started. A test run remembers the choice and leaves the screen, and the engine's own settings, alone.

namespace
{
FIntPoint Desktop()
{
	const UGameUserSettings* G = GEngine && !TestRun() ? GEngine->GetGameUserSettings() : nullptr;
	const FIntPoint D = G ? G->GetDesktopResolution() : FIntPoint::ZeroValue;
	return D.X > 0 && D.Y > 0 ? D : FIntPoint(2560, 1440);
}

// From small to large, none larger than the desktop.
TArray<FIntPoint> ScreenSizes(bool bFull)
{
	const FIntPoint D = Desktop();
	TArray<FIntPoint> Out = {{1280, 720}, {1600, 900}, {1920, 1080}, {2560, 1080}, {2560, 1440}, {3440, 1440}, {3840, 2160}}, Card;
	Out.RemoveAll([&](const FIntPoint& S) { return S.X > D.X || S.Y > D.Y; });
	// Less than the whole desktop is the graphics card's to show.
	if (bFull && !TestRun() && UKismetSystemLibrary::GetSupportedFullscreenResolutions(Card))
		Out.RemoveAll([&](const FIntPoint& S) { return !Card.Contains(S); });
	Out.AddUnique(D);
	Out.Sort([](const FIntPoint& A, const FIntPoint& B) { return int64(A.X) * A.Y < int64(B.X) * B.Y; });
	return Out;
}

void ApplyScreen()
{
	UGameUserSettings* G = GEngine && !TestRun() && FApp::CanEverRender() ? GEngine->GetGameUserSettings() : nullptr;
	if (!G) return;
	const FIntPoint Size = AshOptions::Resolution();
	G->SetFullscreenMode(!AshOptions::FullScreen() ? EWindowMode::Windowed : Size == Desktop() ? EWindowMode::WindowedFullscreen : EWindowMode::Fullscreen);
	G->SetScreenResolution(Size);
	G->ApplyResolutionSettings(false);
	G->ConfirmVideoMode();
	G->SaveSettings();
}

void SetScreen(bool bFull, const FIntPoint& Size)
{
	Write(TEXT("FullScreen"), bFull ? 1.f : 0.f);
	Write(TEXT("ScreenWidth"), float(Size.X));
	Write(TEXT("ScreenHeight"), float(Size.Y));
	ApplyScreen();
}

bool ScreenChosen() { return Read(TEXT("ScreenWidth"), 0.f) >= 640.f && Read(TEXT("ScreenHeight"), 0.f) >= 480.f; }
}  // namespace

bool AshOptions::FullScreen()
{
	if (ScreenChosen()) return Read(TEXT("FullScreen"), 0.f) > 0.f;
	return !TestRun() && GSystemResolution.WindowMode != EWindowMode::Windowed;
}

FIntPoint AshOptions::Resolution()
{
	if (ScreenChosen()) return FIntPoint(int32(Read(TEXT("ScreenWidth"), 0.f)), int32(Read(TEXT("ScreenHeight"), 0.f)));
	return TestRun() || GSystemResolution.ResX <= 0 ? FIntPoint(1600, 900) : FIntPoint(GSystemResolution.ResX, GSystemResolution.ResY);
}

void AshOptions::ToggleFullScreen()
{
	if (!FullScreen()) { SetScreen(true, Desktop()); return; }
	const TArray<FIntPoint> Sizes = ScreenSizes(false);
	SetScreen(false, Sizes.Contains(FIntPoint(1600, 900)) ? FIntPoint(1600, 900) : Sizes[0]);
}

void AshOptions::NextResolution()
{
	const FIntPoint Now = Resolution();
	const TArray<FIntPoint> Sizes = ScreenSizes(FullScreen());
	const FIntPoint* Next = Sizes.FindByPredicate([&](const FIntPoint& S) { return int64(S.X) * S.Y > int64(Now.X) * Now.Y; });
	SetScreen(FullScreen(), Next ? *Next : Sizes[0]);
}

// The windows are up to 860 units high and the screen counts as 1080: 1.2 is as far as all of them fit.
float AshOptions::TextSize() { return FMath::Clamp(Read(TEXT("TextSize"), 1.f), 0.8f, 1.2f); }
void AshOptions::NextTextSize() { Cycle(TEXT("TextSize"), TextSize(), {0.9f, 1.f, 1.1f, 1.2f}); Apply(); }

// ---- Sounds by kind ----

float AshOptions::EffectsVolume() { return Read(TEXT("EffectsVolume"), 1.f); }
float AshOptions::FootstepsVolume() { return Read(TEXT("FootstepsVolume"), 1.f); }
void AshOptions::NextEffectsVolume() { Cycle(TEXT("EffectsVolume"), EffectsVolume(), {0.f, 0.25f, 0.5f, 0.75f, 1.f}); Apply(); }
void AshOptions::NextFootstepsVolume() { Cycle(TEXT("FootstepsVolume"), FootstepsVolume(), {0.f, 0.25f, 0.5f, 0.75f, 1.f}); Apply(); }

EAshSound AshOptions::SoundKind(const FString& SoundPath)
{
	const FString Path = SoundPath.Replace(TEXT("\\"), TEXT("/")).ToLower();
	return Path.StartsWith(TEXT("vo/")) ? EAshSound::Voice : Path.StartsWith(TEXT("fx/foot/")) ? EAshSound::Footsteps : EAshSound::Effects;
}

USoundClass* AshOptions::SoundClass(EAshSound Kind)
{
	static USoundClass* Classes[int32(EAshSound::Num)] = {};
	USoundClass*& C = Classes[int32(Kind)];
	if (!C)
	{
		static const TCHAR* const Names[] = {TEXT("AshEffects"), TEXT("AshFootsteps"), TEXT("AshVoice"), TEXT("AshMusic")};
		C = NewObject<USoundClass>(GetTransientPackage(), Names[int32(Kind)], RF_Transient);
		C->AddToRoot();
		if (FAudioDeviceManager* Devices = GEngine ? GEngine->GetAudioDeviceManager() : nullptr) Devices->RegisterSoundClass(C);
	}
	const float V = Kind == EAshSound::Voice ? VoiceVolume() : Kind == EAshSound::Music ? MusicVolume() : Kind == EAshSound::Footsteps ? FootstepsVolume() : EffectsVolume();
	C->Properties.Volume = FMath::Max(V, 0.001f);  // too quiet to hear, but a loop that is off goes on
	return C;
}

void AshOptions::Apply()
{
	FApp::SetVolumeMultiplier(Volume());
	for (int32 I = 0; I < int32(EAshSound::Num); ++I) SoundClass(EAshSound(I));
	GetMutableDefault<UUserInterfaceSettings>()->ApplicationScale = TextSize();
	// A size asked for at the start (launch-test.ps1 -Width) counts for that time.
	static bool bScreen = false;
	if (!bScreen && ScreenChosen() && !FParse::Param(FCommandLine::Get(), TEXT("AshScreen"))) ApplyScreen();
	bScreen = true;
	if (GEngine) GEngine->DisplayGamma = Brightness();
}

float AshOptions::MusicVolume() { return Read(TEXT("MusicVolume"), 1.f); }
float AshOptions::Difficulty() { return Read(TEXT("Difficulty"), 1.f); }
void AshOptions::NextMusicVolume() { Cycle(TEXT("MusicVolume"), MusicVolume(), {0.f, 0.25f, 0.5f, 0.75f, 1.f}); Apply(); }
void AshOptions::NextDifficulty() { Cycle(TEXT("Difficulty"), Difficulty(), {0.5f, 0.75f, 1.f, 1.5f, 2.f}); }

bool AshOptions::ShowFps() { return Read(TEXT("ShowFps"), 0.f) > 0.f; }
bool AshOptions::SlowHealing() { return Read(TEXT("SlowHealing"), 1.f) > 0.f; }
float AshOptions::WalkingPace() { return Read(TEXT("WalkingPace"), 1.f); }
bool AshOptions::StarterSpells() { return Read(TEXT("StarterSpells"), 0.f) > 0.f; }
bool AshOptions::CompassEnemies() { return Read(TEXT("CompassEnemies"), 1.f) > 0.f; }
void AshOptions::ToggleShowFps() { Write(TEXT("ShowFps"), ShowFps() ? 0.f : 1.f); }
bool AshOptions::Behind() { return Read(TEXT("Behind"), 0.f) > 0.f; }
void AshOptions::SetBehind(bool b) { Write(TEXT("Behind"), b ? 1.f : 0.f); }
float AshOptions::BehindAway() { return FMath::Clamp(Read(TEXT("BehindAway"), 230.f), 110.f, 480.f); }
void AshOptions::SetBehindAway(float Cm) { Write(TEXT("BehindAway"), Cm); }
bool AshOptions::MotionBlur() { return Read(TEXT("MotionBlur"), 0.f) > 0.f; }
void AshOptions::ToggleMotionBlur() { Write(TEXT("MotionBlur"), MotionBlur() ? 0.f : 1.f); }
bool AshOptions::SlowMagicka() { return Read(TEXT("SlowMagicka"), 1.f) > 0.f; }
void AshOptions::ToggleSlowMagicka() { Write(TEXT("SlowMagicka"), SlowMagicka() ? 0.f : 1.f); }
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
	if (!GConfig || !TestRun()) return;
	GConfig->EmptySection(TEXT("Ashlands.Test"), GGameUserSettingsIni);
	Apply();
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
		{TEXT("View"), EKeys::V},
	};
	return All;
}
FString KeyEntry(const TCHAR* Action) { return FString(TEXT("Key_")) + FString(Action).Replace(TEXT(" "), TEXT("")); }
}

FKey AshOptions::Key(const TCHAR* Action)
{
	FString Stored;
	if (GConfig->GetString(OptionSection(), *KeyEntry(Action), Stored, GGameUserSettingsIni) && !Stored.IsEmpty())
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
			GConfig->SetString(OptionSection(), *KeyEntry(B.Name), *Was.ToString(), GGameUserSettingsIni);
	GConfig->SetString(OptionSection(), *KeyEntry(Action), *To.ToString(), GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

void AshOptions::ResetKeys()
{
	for (const FBinding& B : Bindings()) GConfig->RemoveKey(OptionSection(), *KeyEntry(B.Name), GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

FString AshOptions::KeyName(const TCHAR* Action) { return Key(Action).GetDisplayName().ToString(); }

const TCHAR* AshOptions::KeyUser(FKey Of, const TCHAR* ButNot)
{
	for (const FBinding& B : Bindings())
		if (FCString::Stricmp(B.Name, ButNot) != 0 && Key(B.Name) == Of) return B.Name;
	return nullptr;
}

// Bound by name in AshPlayer.cpp, or the engine's.
const TCHAR* AshOptions::FixedKey(FKey Of)
{
	static const TPair<FKey, const TCHAR*> Fixed[] = {{EKeys::Escape, TEXT("opens the game menu")}, {EKeys::Tab, TEXT("opens the inventory")}, {EKeys::F5, TEXT("saves the game")},
		{EKeys::F9, TEXT("loads the last quick save")}, {EKeys::F10, TEXT("is for testing")}, {EKeys::CapsLock, TEXT("switches between running and walking")},
		{EKeys::Z, TEXT("walks on by itself")}, {EKeys::Tilde, TEXT("opens the console")}};
	for (const auto& F : Fixed) if (F.Key == Of) return F.Value;
	static const FKey Numbers[] = {EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine};
	for (const FKey& N : Numbers) if (N == Of) return TEXT("is a quick key");
	return nullptr;
}

TArray<const TCHAR*> AshOptions::BindingNames()
{
	TArray<const TCHAR*> Out;
	for (const FBinding& B : Bindings()) Out.Add(B.Name);
	return Out;
}

// Ash.Option <name> <value>: set an option by its name in the settings file (tests).
static FAutoConsoleCommand GAshOptionCmd(TEXT("Ash.Option"), TEXT("Ash.Option <name> <value>: write an option by its name in the settings file; the name is not checked, and volume, brightness, text size and screen take effect at the next start"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) { if (A.Num() > 1) AshOptions::Set(A[0], FCString::Atof(*A[1])); }));
