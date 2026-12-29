#include "AshChance.h"

#include "HAL/IConsoleManager.h"

static TAutoConsoleVariable<int32> GAshRoll(TEXT("Ash.Roll"), -1,
	TEXT("Ash.Roll <0-99>: every throw of the dice in repairing, recharging and broken nights comes up so (low is lucky, and brings visitors); -1: chance again (tests)"));

int32 AshChance::Roll()
{
	const int32 Fixed = GAshRoll.GetValueOnGameThread();
	return Fixed >= 0 ? FMath::Min(Fixed, 99) : FMath::RandRange(0, 99);
}
