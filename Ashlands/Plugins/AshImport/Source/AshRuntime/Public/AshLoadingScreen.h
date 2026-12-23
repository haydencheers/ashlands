// The loading screen (remaster presentation, I): the destination's name and a spinner on a dark background, shown by
// the engine's movie player on its own thread while a map loads (door travel, the first map). Set up from
// UAshTravelSubsystem on PreLoadMap.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class ASHRUNTIME_API SAshLoadingScreen : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAshLoadingScreen) {}
		SLATE_ARGUMENT(FString, Title)  // "Seyda Neen, Census and Excise Office"; empty: "Vvardenfell"
	SLATE_END_ARGS()
	void Construct(const FArguments& InArgs);

	// Shows it for the next map load (no-op where the movie player is off, e.g. in the editor).
	static void SetupForNextLoad(const FString& Title);
};
