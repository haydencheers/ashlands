// What is left to chance in crafts and in the night. Ash.Roll fixes the dice for tests.
#pragma once

#include "CoreMinimal.h"

namespace AshChance
{
	int32 Roll();  // 0 to 99
	inline bool Comes(int32 PerCent) { return Roll() < PerCent; }
}
