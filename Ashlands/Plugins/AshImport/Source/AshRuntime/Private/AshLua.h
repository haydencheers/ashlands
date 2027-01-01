// Mods in Lua (docs/lua.md). The layer for those made for OpenMW is in the format library (ash/lua/OpenMw.h); here the game answers what it asks,
// and tells it what happens.
#pragma once

#include "CoreMinimal.h"

class AActor;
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
	void Hit(const AActor* From, const AActor* To, float& Damage, float& Fatigue, const FString& Weapon, const FString& Missile, float Strength);  // mods may change a blow
	float Practised(int32 Skill, int32 Use, float Amount);  // how much is learnt of it
	void Risen(int32 Skill, const TCHAR* By);            // a skill went up: "usage", "book", "trainer"
	void Consumed(const FString& ItemId);                // eaten or drunk, and gone
	void Quest(const FString& Id, int32 Stage);
	FString WhyOff(const FString& Folder);               // what was switched off of a mod, and why; empty: nothing
	void Settings(const TSharedRef<SAshListWindow>& Window, TFunction<void()> Back);  // the page of their settings
}
