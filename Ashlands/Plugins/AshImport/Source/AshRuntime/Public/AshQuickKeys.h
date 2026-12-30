// Quick keys 1-9 (remaster presentation, I): an item to use or wear, or a spell to ready for Q.
#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

class UGameInstance;

// The number on a top-row key, 0 if it is not one of 1-9.
inline int32 AshNumberKey(const FKey& Key)
{
	static const FKey Keys[9] = {EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine};
	for (int32 I = 0; I < 9; ++I)
		if (Key == Keys[I]) return I + 1;
	return 0;
}

namespace AshQuickKeys
{
// What: an item id, or "spell:<id>" / "item:<id>" to ready.
ASHRUNTIME_API void Bind(UGameInstance* GI, int32 Number, const FString& What);
ASHRUNTIME_API void Use(UGameInstance* GI, int32 Number);
ASHRUNTIME_API void Back(UGameInstance* GI);  // to the weapon or spell in hand before the last change
ASHRUNTIME_API int32 NumberOf(const UGameInstance* GI, const FString& Id);  // of a thing or spell that is a favourite; 0: it is none
ASHRUNTIME_API void Toggle(UGameInstance* GI, const FString& What);  // a favourite on the first free key, or none any more
ASHRUNTIME_API FString NameOf(UGameInstance* GI, const FString& What);
}
