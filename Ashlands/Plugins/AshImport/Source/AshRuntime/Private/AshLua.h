// Mods in Lua (docs/lua.md). The layer for those made for OpenMW is in the format library (ash/lua/OpenMw.h); here the game answers what it asks,
// and tells it what happens.
#pragma once

#include "CoreMinimal.h"

class SAshListWindow;
class UAshReferenceComponent;
class UGameInstance;

namespace AshLua
{
	FString Said();                                      // what the last Ash.Lua printed, or what was wrong with it (tests)
	FString Log();                                       // what mods have printed lately (tests)
	bool HasMods();                                      // some script is there
	void Begin(UGameInstance* GI, const FString& Saved, bool bNew);  // a game begins, or is loaded
	void End();                                          // it is left
	FString Save();                                      // what the mods keep with a save
	void Tick(UGameInstance* GI, float DeltaTime);       // each frame, menus too
	void Here(UAshReferenceComponent* R);                // a thing has been built
	void Gone(UAshReferenceComponent* R);                // it goes
	bool MayActivate(UAshReferenceComponent* R);         // may the player use it? Handlers hear of it
	bool MayUse(const FString& ItemId);                  // an item of the player's bag
	FString WhyOff(const FString& Folder);               // what was switched off of a mod, and why; empty: nothing
	void Settings(const TSharedRef<SAshListWindow>& Window, TFunction<void()> Back);  // the page of their settings
}
