// "How many?": the box over a list that asks for part of a stack (remaster presentation, I), by controller, mouse or
// keyboard alike. The windows that move things ask here and do the moving themselves.
#pragma once

#include "CoreMinimal.h"

class UGameInstance;

namespace AshCount
{
// The box with its words changed (resting asks for hours with it).
struct FQuestion
{
	FString Title;
	FString Text;                            // under the title, or nothing
	int32 Max = 1, Start = 1, Big = 10;      // Big: what up and down add
	TFunction<FString(int32)> Number;        // the number in words; "3 of 5" if not set
	TFunction<FString(int32)> Detail;        // what it means (a price)
	FString Yes = TEXT("OK");
	FString Third = TEXT("All");             // the button on X and E; empty: none
	bool bThird = true;                      // whether it can be pressed
	TFunction<void()> OnThird;               // not set: moves the number to the most
	TFunction<void(int32)> Done;
	TFunction<void()> Refused;
};
ASHRUNTIME_API void Ask(UGameInstance* GI, FQuestion Box);
// Asks for 1 to Max, starting at Start. Detail says what a number means (a price), or nothing. Done hears the answer; a
// refusal is not heard.
ASHRUNTIME_API void Ask(UGameInstance* GI, const FString& Title, int32 Max, int32 Start, TFunction<FString(int32)> Detail, TFunction<void(int32)> Done);
ASHRUNTIME_API bool IsOpen();
ASHRUNTIME_API int32 Shown();   // the number now, 0 when closed
ASHRUNTIME_API int32 Most();
ASHRUNTIME_API FString Text();  // what it says above the number, and on the third button
ASHRUNTIME_API void Close();    // without an answer: the list it stood over is going
}
