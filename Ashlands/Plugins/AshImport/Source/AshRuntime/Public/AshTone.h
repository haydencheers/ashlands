// The sounds of menus and of things in the hand (B-051): the original's own records (SOUN), heard as if close by. One a
// frame: what a press does is heard instead of the press, and taking everything sounds once.
#pragma once

#include "CoreMinimal.h"

class UGameInstance;

namespace AshTone
{
// A SOUN record by its id. Heard at the end of the frame unless something later in it sounds instead.
ASHRUNTIME_API void Play(UGameInstance* GI, const FString& SoundId);
// The same, whatever else sounds: a skill that rises.
ASHRUNTIME_API void PlayAlways(UGameInstance* GI, const FString& SoundId);
// A thing taken up (bUp) or put down, by its kind.
ASHRUNTIME_API void Item(UGameInstance* GI, const FString& ItemId, bool bUp);
// The record for a thing's kind (tests).
ASHRUNTIME_API FString ItemSound(UGameInstance* GI, const FString& ItemId, bool bUp);
// Two fingers in the mouth: for a mount. Ours, made when first heard; the original has none.
ASHRUNTIME_API void Whistle(UGameInstance* GI);
// A button pressed. Only heard when nothing else is.
ASHRUNTIME_API void Click();
ASHRUNTIME_API void Tick(UGameInstance* GI);
// What was heard last, and how many so far (tests; also without a sound card). Only what the game's files hold counts.
ASHRUNTIME_API FString Last();
ASHRUNTIME_API int32 Heard();
// A pitch for a sound that comes again and again (steps, doors, things taken up, gathering): no two quite alike.
inline float Varied() { return FMath::FRandRange(0.93f, 1.07f); }
}
