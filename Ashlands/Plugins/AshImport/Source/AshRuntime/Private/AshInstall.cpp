#include "AshInstall.h"

#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/MessageDialog.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

#include "ash/vfs/Install.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <shobjidl.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace
{
FString InstallFromUtf8(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
FString DataFilesOf(const FString& Folder) { return InstallFromUtf8(ash::vfs::dataFilesOf(std::string(TCHAR_TO_UTF8(*Folder)))); }
FString ChoiceFile()
{
	FString File;  // tests keep a choice of their own
	if (FParse::Value(FCommandLine::Get(), TEXT("AshInstallFile="), File)) return File;
	return FPaths::Combine(FPlatformProcess::UserSettingsDir(), TEXT("Ashlands"), TEXT("install.txt"));
}

#if PLATFORM_WINDOWS
FString PickFolder()
{
	FString Out;
	const bool bCom = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
	IFileOpenDialog* Box = nullptr;
	if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&Box))))
	{
		FILEOPENDIALOGOPTIONS Options = 0;
		Box->GetOptions(&Options);
		Box->SetOptions(Options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
		Box->SetTitle(TEXT("Choose your Morrowind folder"));
		IShellItem* Item = nullptr;
		if (SUCCEEDED(Box->Show(GetActiveWindow())) && SUCCEEDED(Box->GetResult(&Item)))
		{
			PWSTR Path = nullptr;
			if (SUCCEEDED(Item->GetDisplayName(SIGDN_FILESYSPATH, &Path))) { Out = Path; CoTaskMemFree(Path); }
			Item->Release();
		}
		Box->Release();
	}
	if (bCom) CoUninitialize();
	return Out;
}
#elif PLATFORM_LINUX
// The desktop's own window for choosing, through zenity (GNOME) or kdialog (KDE). bCan is false where neither is there.
FString PickFolder(bool& bCan)
{
	bCan = false;
	const TPair<const TCHAR*, const TCHAR*> Ways[] = {
		{TEXT("/usr/bin/zenity"), TEXT("--file-selection --directory --title=\"Choose your Morrowind folder\"")},
		{TEXT("/usr/bin/kdialog"), TEXT("--title \"Choose your Morrowind folder\" --getexistingdirectory /")}};
	for (const auto& Way : Ways)
	{
		if (!FPaths::FileExists(Way.Key)) continue;
		bCan = true;
		int32 Code = 1;
		FString Out, Err;
		if (FPlatformProcess::ExecProcess(Way.Key, Way.Value, &Code, &Out, &Err) && Code == 0) return Out.TrimStartAndEnd();
		return FString();
	}
	return FString();
}
#endif
}

FString AshInstall::Find(FString& How)
{
	// Told: taken as it is, right or wrong, so that a slip is said and not covered up by another copy.
	FString Dir;
	if (FParse::Value(FCommandLine::Get(), TEXT("Data="), Dir)) { How = TEXT("from the command line"); return Dir; }
	Dir = FPlatformMisc::GetEnvironmentVariable(TEXT("ASH_MW_DATA"));
	if (!Dir.IsEmpty()) { How = TEXT("from ASH_MW_DATA"); return Dir; }
	if (FFileHelper::LoadFileToString(Dir, *ChoiceFile()))
		if (const FString Is = DataFilesOf(Dir.TrimStartAndEnd()); !Is.IsEmpty()) { How = TEXT("chosen before"); return Is; }

	How = TEXT("found through Steam");
#if PLATFORM_WINDOWS
	FString Steam;
	if (FWindowsPlatformMisc::QueryRegKey(HKEY_CURRENT_USER, TEXT("Software\\Valve\\Steam"), TEXT("SteamPath"), Steam))
		for (const std::string& Is : ash::vfs::findInSteam(std::string(TCHAR_TO_UTF8(*Steam)))) return InstallFromUtf8(Is);
#endif
	for (const std::string& Is : ash::vfs::findInUsualPlaces()) return InstallFromUtf8(Is);
#if PLATFORM_WINDOWS
	How = TEXT("found through the original's entry in Windows");
	FString Said;
	for (const TCHAR* Key : {TEXT("SOFTWARE\\WOW6432Node\\Bethesda Softworks\\Morrowind"), TEXT("SOFTWARE\\Bethesda Softworks\\Morrowind")})
		if (FWindowsPlatformMisc::QueryRegKey(HKEY_LOCAL_MACHINE, Key, TEXT("Installed Path"), Said))
			if (const FString Is = DataFilesOf(Said); !Is.IsEmpty()) return Is;
	How = TEXT("found in GOG's usual folder");
	for (const TCHAR* Folder : {TEXT("C:/GOG Games/Morrowind"), TEXT("C:/Program Files (x86)/GOG Galaxy/Games/Morrowind"), TEXT("D:/GOG Games/Morrowind")})
		if (const FString Is = DataFilesOf(Folder); !Is.IsEmpty()) return Is;
#endif
	How = TEXT("nowhere to be found");
	return FString();
}

bool AshInstall::Ask(const FString& Problem, FString& Chosen)
{
#if PLATFORM_WINDOWS || PLATFORM_LINUX
	if (FApp::IsUnattended() || IsRunningCommandlet()) return false;
	const FText Title = FText::FromString(TEXT("Ashlands"));
	FString Say = Problem;
	for (;;)
	{
		if (FMessageDialog::Open(EAppMsgType::YesNo, FText::FromString(Say + TEXT("\n\nDo you want to choose the folder of your Morrowind? \"No\" ends the game.")), Title) != EAppReturnType::Yes) return false;
#if PLATFORM_LINUX
		bool bCan = false;
		const FString Picked = PickFolder(bCan);
		if (!bCan) return false;  // the message that follows names the other ways
#else
		const FString Picked = PickFolder();
#endif
		if (Picked.IsEmpty()) continue;  // changed their mind about the picking: asked again
		Chosen = DataFilesOf(Picked);
		if (!Chosen.IsEmpty()) return true;
		Say = FString::Printf(TEXT("There is no Morrowind.esm in\n%s\nnor in a \"Data Files\" folder inside it."), *Picked);
	}
#else
	return false;
#endif
}

void AshInstall::Remember(const FString& DataFiles)
{
	FFileHelper::SaveStringToFile(DataFiles, *ChoiceFile(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}
