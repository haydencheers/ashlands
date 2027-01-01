#include "Misc/CommandLine.h"
#include "Misc/CoreMisc.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/Parse.h"
#include "Modules/ModuleManager.h"
#include "RHIGlobals.h"

namespace
{
// Unreal has saved, shut down and closed its log when the log's outputs are taken down; what is left is Windows unloading
// some hundred libraries, and there the program used to crash or hang (D103). So the game ends here instead.
class FAshLastWord final : public FOutputDevice
{
public:
	virtual void Serialize(const TCHAR*, ELogVerbosity::Type, const FName&) override {}
	virtual void TearDown() override { FPlatformMisc::RequestExitWithStatus(true, uint8(GIsCriticalError ? 3 : 0)); }
};
}  // namespace

class FAshRuntimeModule final : public FDefaultModuleImpl
{
#if PLATFORM_WINDOWS
	virtual void StartupModule() override
	{
		// Not in the editor, and not for the programs that write materials: those report how they ended.
		if (!GIsEditor && !IsRunningCommandlet() && GLog) GLog->AddOutputDevice(new FAshLastWord);  // never freed: it is the last to run
		// When a material's ray tracing program is new, the engine grows the pipeline it has (ID3D12Device7::AddToStateObject), on cards that can.
		// The graphics driver hangs a few frames after new things come into a world that is shown (D102), and this is the one call made just then
		// that few other games make. Not shown to be the cause (docs/gpu-hang.md): 49 starts with an art pack without a hang, against 2 hangs in 28 as it was. The pipeline
		// is linked whole instead: 0.1 to 0.2 s once for each new program, where growing took 0.1. -AshRayAdditions gives the engine's way back, for comparing.
		if (!FParse::Param(FCommandLine::Get(), TEXT("AshRayAdditions"))) GRHIGlobals.RayTracing.SupportsPSOAdditions = false;
	}
#endif
};

IMPLEMENT_MODULE(FAshRuntimeModule, AshRuntime)
