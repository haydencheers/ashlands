// Where the player's own copy of the original lies: told, remembered, found, or asked for (docs/tasks.md, R-5).
#pragma once

#include "CoreMinimal.h"

namespace AshInstall
{
	// -Data=, else ASH_MW_DATA, else what was chosen before, else what Steam, GOG or the original's own entry in Windows point to. Empty if
	// nothing was found. How: a few words for the log.
	FString Find(FString& How);
	// Says what is wrong and lets the player choose the folder. False when they would rather not (or nobody can be asked).
	bool Ask(const FString& Problem, FString& Chosen);
	void Remember(const FString& DataFiles);
}
