// One step of a test case at a time, in the game that is being played (AshTestCases.cpp; used by AshLink.cpp).
#pragma once

#include "CoreMinimal.h"

namespace AshCases
{
void Listen(bool bOn);                                    // to the log, for Recent and "told"
bool Ask(const FString& Query, FString& Answer);          // false: why there is no answer
enum class ELive : uint8 { Going, Done, Failed };
ELive Step(const FString& Line, bool bFirst, float Dt, FString& Said);  // call every frame until it is no longer going
void LetGo();                                             // of a key a step still holds
TArray<FString> Recent();                                 // the last lines of the game's own log, and errors
}  // namespace AshCases
