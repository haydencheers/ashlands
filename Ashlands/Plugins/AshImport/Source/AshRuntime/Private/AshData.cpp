#include "AshData.h"

#include "AshInstall.h"
#include "AshLoadingScreen.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/FileHelper.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/MessageDialog.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshData, Log, All);

namespace
{
std::string DataUtf8(const FString& S) { return std::string(TCHAR_TO_UTF8(*S)); }
FString DataFromUtf8(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
FString GChosen;  // by the player, at this start
}

UAshDataSubsystem* UAshDataSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UAshDataSubsystem>() : nullptr;
}

FString UAshDataSubsystem::DataDir()
{
	static FString How;
	static const FString Dir = AshInstall::Find(How);
	static const bool bSaid = [] { UE_LOG(LogAshData, Display, TEXT("The original's data: %s (%s)"), Dir.IsEmpty() ? TEXT("-") : *Dir, *How); return true; }();
	return GChosen.IsEmpty() ? Dir : GChosen;
}

FString UAshDataSubsystem::CacheDir()
{
	return DataFromUtf8(ash::vfs::userCacheDir());
}

void UAshDataSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	const double T0 = FPlatformTime::Seconds();
	FString Data = DataDir();
	const FString Cache = CacheDir();

	// Test runs start from nothing (docs/architecture.md §3.4): the remembered hashes and, later, the asset cache.
	if (FParse::Param(FCommandLine::Get(), TEXT("AshFreshCache")) && !Cache.IsEmpty() && IFileManager::Get().DirectoryExists(*Cache))
	{
		IFileManager::Get().DeleteDirectory(*Cache, false, true);
		UE_LOG(LogAshData, Display, TEXT("Fresh cache: emptied %s"), *Cache);
	}

	// The ownership check (spec/vfs.md §5): every master and archive must match a known release.
	std::vector<std::string> Required = ash::vfs::requiredMasters();
	Required.insert(Required.end(), ash::vfs::requiredArchives().begin(), ash::vfs::requiredArchives().end());
	ash::vfs::HashMemo Memo;
	const std::string MemoPath = Cache.IsEmpty() ? std::string() : DataUtf8(Cache / TEXT("hashes.txt"));
	if (!MemoPath.empty()) Memo.load(MemoPath);
	OwnershipResult = ash::vfs::checkOwnership(DataUtf8(Data), Required, MemoPath.empty() ? nullptr : &Memo);
	// A genuine copy of another edition is turned away too. What its files are goes into a list that can be sent in, to be added.
	const auto WriteDown = [&]()
	{
		FString List;
		bool bAll = true, bUnknown = false;
		for (const ash::vfs::FileCheck& C : OwnershipResult.files)
		{
			bAll &= !C.sha256.empty();
			bUnknown |= C.status == ash::vfs::FileStatus::Unknown;
			List += FString::Printf(TEXT("%s  %llu  %s\r\n"), *DataFromUtf8(C.name), static_cast<unsigned long long>(C.size), *DataFromUtf8(C.sha256));
		}
		if (!bAll || !bUnknown || Cache.IsEmpty()) return;
		const FString To = Cache / TEXT("fingerprints.txt");
		if (FFileHelper::SaveStringToFile(List, *To))
			OwnershipResult.message += DataUtf8(TEXT("\nOnly the Steam edition is known so far. If yours is an unchanged copy from CD or GOG, please send this list to the project, so that it can be added:\n") + FPaths::ConvertRelativePathToFull(To) + TEXT("\n"));
	};
	if (!OwnershipResult.ok) WriteDown();
	while (!OwnershipResult.ok && !GIsEditor)
	{
		const FString Problem = Data.IsEmpty() ? FString(TEXT("Ashlands plays your own copy of The Elder Scrolls III: Morrowind with Tribunal and Bloodmoon, and did not find it.")) : DataFromUtf8(OwnershipResult.message);
		FString Chosen;
		if (!AshInstall::Ask(Problem, Chosen)) break;
		Data = GChosen = Chosen;
		OwnershipResult = ash::vfs::checkOwnership(DataUtf8(Data), Required, MemoPath.empty() ? nullptr : &Memo);
		if (OwnershipResult.ok) AshInstall::Remember(Data);
		else WriteDown();
	}
	bOwned = OwnershipResult.ok;
	if (bOwned && !MemoPath.empty()) Memo.save(MemoPath);
	int32 Remembered = 0;
	for (const ash::vfs::FileCheck& C : OwnershipResult.files) Remembered += C.fromMemo ? 1 : 0;
	const double T1 = FPlatformTime::Seconds();

	if (!bOwned)
	{
		const FString Message = DataFromUtf8(OwnershipResult.message);
		UE_LOG(LogAshData, Error, TEXT("Ownership check failed:\n%s"), *Message);
		// The editor keeps running (its tools must still open); the game does not start.
		if (!GIsEditor)
		{
#if !PLATFORM_WINDOWS
			if (!FApp::IsUnattended()) FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Message + TEXT("\nTo name the folder: start with -Data=<Data Files>, or set ASH_MW_DATA.")), FText::FromString(TEXT("Ashlands")));
#endif
			FPlatformMisc::RequestExit(true, TEXT("Ashlands ownership check"));  // at once: nothing has loaded, nothing to save
		}
		return;
	}
	UE_LOG(LogAshData, Display, TEXT("Ownership: %d files match %s (%d remembered) in %.2f s"), int32(OwnershipResult.files.size()),
		*DataFromUtf8(OwnershipResult.files.front().release), Remembered, T1 - T0);

	std::string Err;
	if (!Vfs->openDataFiles(DataUtf8(Data), ash::vfs::requiredArchives(), Err))
	{
		UE_LOG(LogAshData, Error, TEXT("Data files: %s"), *DataFromUtf8(Err));
		return;
	}
	UE_LOG(LogAshData, Display, TEXT("Data files: %d layers ready in %.2f s"), int32(Vfs->layerCount()), FPlatformTime::Seconds() - T1);
	SAshLoadingScreen::SetupForFirstLight();
}

bool UAshDataSubsystem::ReadFile(const FString& VirtualPath, TArray<uint8>& Out, bool bOriginalOnly) const
{
	std::vector<uint8_t> Bytes;
	std::string Err;
	if (!Vfs->read(DataUtf8(VirtualPath), Bytes, Err, bOriginalOnly))
	{
		UE_LOG(LogAshData, Warning, TEXT("%s"), *DataFromUtf8(Err));
		return false;
	}
	Out.SetNumUninitialized(int32(Bytes.size()));
	if (!Bytes.empty()) FMemory::Memcpy(Out.GetData(), Bytes.data(), Bytes.size());
	return true;
}
