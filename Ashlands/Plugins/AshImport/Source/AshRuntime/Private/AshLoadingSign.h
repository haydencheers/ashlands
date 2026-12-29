// A small sign in the corner while the land is built under a player who was faster than it (B-105): the place's name, and that it loads.
#pragma once

#include "CoreMinimal.h"

namespace AshLoadingSign
{
void Show(const FString& Place);
void Hide();
bool IsShown();
}
