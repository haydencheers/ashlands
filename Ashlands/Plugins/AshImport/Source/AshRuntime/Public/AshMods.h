// Plugins others have made for the game (docs/plugins.md): which there are, which are switched on, and the page in the main menu for them. The
// records are read once at the start, so what is changed there counts from the next one.
#pragma once

#include "CoreMinimal.h"

class SAshListWindow;
class UGameInstance;
namespace ash::esm { class WorldDatabase; }

namespace AshMods
{
struct FActive { FString Name, Path, Folder; int32 Slot = 0; int64 Size = 0; };
FString Folder();                                 // where they go: Ashlands/Mods
const TArray<FActive>& Active();                  // of this start, in the order they are laid over the game
void Failed(const FString& Name, const FString& Why);  // one of them could not be read after all
void Load(ash::esm::WorldDatabase& Db);           // over the game's own files
FString Named(const FString& PlaceId);            // which of them a thing comes from, by its key
void Fill(const TSharedRef<SAshListWindow>& Window, UGameInstance* GI, TFunction<void()> Back);  // the page
}
