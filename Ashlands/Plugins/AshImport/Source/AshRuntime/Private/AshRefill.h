// The wilds refill and bodies go (spec/world.md §1). Everything here goes by reference key and by what the save already holds: when
// somebody died (UAshReferenceState::DiedAt) and what a placed list came up with (Rolls). Looked at when a place is built, and by the
// dead themselves while the player stays near. Those a plugin added (AshLively) have rules of their own and are never touched here.
#pragma once

#include "CoreMinimal.h"

class UGameInstance;
class UWorld;

namespace AshRefill
{
	enum class EDue : uint8
	{
		Nothing,
		Returns,  // the same one, where the data put them
		Another,  // the list they came from is rolled anew
		Goes      // the body only
	};
	// What is to happen now to the one with this key. Nothing for the living, and for bodies that must stay.
	EDue Due(UGameInstance* GI, const FString& Key);
	// All that is remembered of them.
	void Forget(UGameInstance* GI, const FString& Key);
	// The body goes: it is not built again.
	void Clear(UGameInstance* GI, const FString& Key);
	// The key of what a placed creature list came up with, or empty.
	FString Rolled(UGameInstance* GI, const FString& Cell, int32 RefNum);
	// Before a placed creature list is read: what it held is forgotten if its time has come.
	void SettleList(UGameInstance* GI, const FString& Cell, int32 RefNum);
	void NoteEmpty(UGameInstance* GI, const FString& Cell, int32 RefNum);  // it came up with nothing: rolled again after as long
	// Before what scripts moved into a cell or made there is built.
	void SettleMoved(UGameInstance* GI, const FString& Cell);
	bool IsSummoned(const FString& Key);
	// A new world: the summoned and the visitors of the night are not in it.
	void Sweep(UGameInstance* GI);
}
