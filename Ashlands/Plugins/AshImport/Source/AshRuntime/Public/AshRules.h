// New ways to play, each with the original's way beside it (docs/plan-new-play.md). Chosen on a page of the options, at any time.
#pragma once

#include "CoreMinimal.h"

class SAshListWindow;

enum class EAshRule : uint8 { Dodge, Stealth, Locks, Persuasion, Objects, Perks };

namespace AshRules
{
ASHRUNTIME_API bool IsNew(EAshRule Rule);  // false: classic
ASHRUNTIME_API void Set(EAshRule Rule, bool bNew);
void AllNew();  // each test begins so
void Fill(const TSharedRef<SAshListWindow>& Window, TFunction<void()> Back);  // the page
}
