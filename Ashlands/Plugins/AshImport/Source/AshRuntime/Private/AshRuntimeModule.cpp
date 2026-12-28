#include "Misc/CoreMisc.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Modules/ModuleManager.h"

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
	}
#endif
};

IMPLEMENT_MODULE(FAshRuntimeModule, AshRuntime)
