// The player's original game files (docs/architecture.md, spec/vfs.md): the ownership check at startup and the one
// virtual file system every later system reads assets through.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include <memory>

#include "ash/vfs/FileSystem.h"
#include "ash/vfs/Ownership.h"

#include "AshData.generated.h"

UCLASS()
class ASHRUNTIME_API UAshDataSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	static UAshDataSubsystem* Get(const UObject* WorldContext);

	// The original "Data Files" folder: told, remembered or found (AshInstall.h).
	static FString DataDir();
	// The per-user cache folder (spec/vfs.md §6). -AshFreshCache empties it at startup.
	static FString CacheDir();

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	// True once the ownership check passed. Outside the editor the game quits when it fails.
	bool IsOwned() const { return bOwned; }
	static TArray<FString> Masters();  // the game files this copy has, in their order: Morrowind and what expansions there are
	const ash::vfs::OwnershipResult& Ownership() const { return OwnershipResult; }
	// Every asset lookup: remaster archives over loose files over the BSAs (spec/vfs.md §3).
	const ash::vfs::FileSystem& Files() const { return *Vfs; }
	bool ReadFile(const FString& VirtualPath, TArray<uint8>& Out, bool bOriginalOnly = false) const;

private:
	bool bOwned = false;
	ash::vfs::OwnershipResult OwnershipResult;
	std::unique_ptr<ash::vfs::FileSystem> Vfs = std::make_unique<ash::vfs::FileSystem>();
};
