// The loading screen (remaster presentation, I): one of the game's own pictures from the player's files,
// the destination's name and a spinner, shown by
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
		SLATE_ARGUMENT(FString, Note)   // something to tell the player meanwhile
		SLATE_ARGUMENT(const struct FSlateBrush*, Picture)  // null: a dark background
	SLATE_END_ARGS()
	void Construct(const FArguments& InArgs);

	// Shows it for the next map load (no-op where the movie player is off, e.g. in the editor).
	static void SetupForNextLoad(const FString& Title);
	// The pictures in the player's Splash folder, and one of them read, never the same twice in a row; false if there is none.
	static TArray<FString> Pictures();
	static bool ReadPicture(FString& OutName, FIntPoint& OutSize, TArray<uint8>& OutBgra);
	// If this graphics card and driver have not run the game before: the first loading screen says what the long standstill is.
	static void SetupForFirstLight();
};
