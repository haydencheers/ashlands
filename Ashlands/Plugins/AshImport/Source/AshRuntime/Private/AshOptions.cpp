#include "AshOptions.h"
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

void AshOptions::Apply() { FApp::SetVolumeMultiplier(Volume()); }
