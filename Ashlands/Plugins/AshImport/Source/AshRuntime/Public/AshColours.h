// The colours that mean something: the bars, the marks on the compass and the map, better and worse. Two sets (remaster
// presentation, I): the usual one, and one that people who are blind to red, green or blue can tell apart too.
#pragma once

#include "CoreMinimal.h"

namespace AshColours
{
extern ASHRUNTIME_API FLinearColor Health, Magicka, Fatigue, Enemy, Quest, Place, Good, Bad;
ASHRUNTIME_API void Choose(bool bPlain);
}
