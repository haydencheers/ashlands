// The page of the options where every action gets its key (remaster presentation, I).
#pragma once

#include "CoreMinimal.h"

class SAshListWindow;

namespace AshKeyPage
{
// Applied: the keys have changed and are to be bound again. Back: to the options. Say: the line at the top, empty for how it works.
ASHRUNTIME_API void Fill(const TSharedRef<SAshListWindow>& Window, TFunction<void()> Applied, TFunction<void()> Back, const FString& Say = FString());
ASHRUNTIME_API bool Listening();  // the next key is one to be set, not one to be used
}
