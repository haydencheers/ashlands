// The options' page for the screen: window or full screen and its size, chosen first and then applied; what is not confirmed goes back.
#pragma once

#include "CoreMinimal.h"

class SAshListWindow;

namespace AshScreenPage
{
void Fill(const TSharedRef<SAshListWindow>& Window, TFunction<void()> Back);
FString Now();       // as the options say it: "full screen, 2560 x 1440"
void Cancel();       // the page is left: an unconfirmed picture goes back
}
