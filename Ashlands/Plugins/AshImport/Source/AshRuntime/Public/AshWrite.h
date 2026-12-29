// A line of the player's own words: a box to type in, with letters to pick for those who hold a controller (remaster
// presentation, I). The windows that need words ask here.
#pragma once

#include "CoreMinimal.h"

class UGameInstance;

namespace AshWrite
{
struct FQuestion
{
	FString Title;
	FString Text;                      // what stands there already
	int32 Max = 120;                   // letters
	FString Yes = TEXT("Save");
	FString Third;                     // another button (remove); empty: none
	TFunction<void(const FString&)> Done;  // hears the words, trimmed, never empty
	TFunction<void()> OnThird;
	TFunction<void()> Refused;
	bool bMust = false;                // there is no way out but an answer
	bool bReplace = false;             // the first letter typed takes the place of the text
};
ASHRUNTIME_API void Ask(UGameInstance* GI, FQuestion Box);
ASHRUNTIME_API bool IsOpen();
ASHRUNTIME_API FString Text();   // the words now (tests)
ASHRUNTIME_API void Close();     // without an answer
ASHRUNTIME_API void Answer(const FString& Words);  // these words, or what stands there if empty (tests)
}
