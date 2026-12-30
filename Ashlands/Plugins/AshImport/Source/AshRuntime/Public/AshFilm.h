// The films in the player's own Video folder (.bik), shown full screen (spec/bink.md, D-21). FFmpeg, a program of its own,
// unpacks them while they play; nothing is converted or kept. Without it, or without the film, whatever comes after
// happens at once. The world stands still for as long as a film lasts, and any key or button ends it.
#pragma once

#include "CoreMinimal.h"

class UGameInstance;

namespace AshFilm
{
// Name: a file in the Video folder. After runs when it is over, passed by or cannot be shown. One asked for during
// another waits its turn.
ASHRUNTIME_API void Play(UGameInstance* GI, const FString& Name, TFunction<void()> After = {});
ASHRUNTIME_API void Then(TFunction<void()> Do);  // at the end of all that are playing or waiting; at once if none is
ASHRUNTIME_API bool Playing();
ASHRUNTIME_API bool HasSound();  // the one playing brings sound: the music is silent meanwhile
ASHRUNTIME_API void Skip();
ASHRUNTIME_API int32 Behind();     // the most the picture has been behind the sound, in pictures (tests)
ASHRUNTIME_API FString Status();   // for tests: "none", or its name and the picture it is at
ASHRUNTIME_API FString Program();  // where FFmpeg is; empty: nowhere we look
}
