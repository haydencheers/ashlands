// Time passing out of sight: the screen goes black, the hours go by, and it comes back (sleep, waiting, training).
#pragma once

#include "CoreMinimal.h"

class UGameInstance;

namespace AshFade
{
// AtBlack runs once nothing can be seen and returns the words to show there; After runs when the picture is back.
// Keys and clicks do nothing from the start until the picture begins to come back.
ASHRUNTIME_API void Through(UGameInstance* GI, TFunction<FString()> AtBlack, TFunction<void()> After = {});
ASHRUNTIME_API bool HoldsInput();
ASHRUNTIME_API float Darkness();  // 0 clear, 1 black
}
