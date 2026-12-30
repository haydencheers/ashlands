// Stealth by light and noise (docs/plan-new-play.md, 2): how light it is where somebody stands, and who hears what. Reckoned on the processor, from
// the lamps, the sky and the place, so that it is the same with and without a picture.
#pragma once

#include "CoreMinimal.h"

namespace AshStealth
{
// 0 pitch dark, 1 bright day or beside a lamp. Of: whose body does not shade itself.
ASHRUNTIME_API float LightAt(UWorld* World, const FVector& At, const AActor* Of);
// A sound that carries so far, cm; half as far where something stands between. Whoever would mean harm comes to look. How many heard it.
ASHRUNTIME_API int32 Noise(UWorld* World, const FVector& At, float Reach);
}
