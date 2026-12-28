// Nobody is left standing inside something solid (docs/packs-and-mods.md, "Solid shapes").
#pragma once

#include "CoreMinimal.h"

class AActor;

namespace AshFree
{
// Moves someone who stands in a pack's solid shape to the nearest free ground; true if they were moved. With bAnything also out
// of the originals' shapes, for a player whose saved place has changed (the originals do place some people in furniture).
ASHRUNTIME_API bool Free(AActor* Who, float Radius, float Height, bool bAnything);
}
