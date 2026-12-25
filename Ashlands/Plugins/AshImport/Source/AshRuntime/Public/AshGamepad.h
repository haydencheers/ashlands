// Xbox-style controller support (remaster presentation, I). In the game the player pawn and the travel subsystem bind
// the buttons; in menus this subsystem moves the highlight between buttons (d-pad or left stick, A presses), turns
// B / X / bumpers / right-stick flicks into the keys the windows already understand, draws the highlight and the
// button hints, and remembers whether the player is on the pad or on keyboard and mouse.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "InputCoreTypes.h"
#include "AshGamepad.generated.h"

class SWidget;
class UGameInstance;
class FAshPadInput;

namespace AshPad
{
ASHRUNTIME_API bool Active();                  // the pad was touched last
// Every menu says so when it opens: the highlight stays inside the top one (z order) that has buttons.
ASHRUNTIME_API void Menu(const TSharedRef<SWidget>& Widget, int32 ZOrder);
// After a menu closes: the cursor and keys go to the top menu still up, or back to the game.
ASHRUNTIME_API void Restore(UGameInstance* GI);
ASHRUNTIME_API FVector2D LeftStick();          // in menus (the map): x right, y up, dead zone taken out
ASHRUNTIME_API FVector2D RightStick();
ASHRUNTIME_API float Triggers();               // right minus left
ASHRUNTIME_API FVector2D DeadZone(float X, float Y);
}

UCLASS()
class ASHRUNTIME_API UAshGamepadSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()
public:
	static UAshGamepadSubsystem* Get(const UObject* WorldContext);
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAshGamepadSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickable() const override { return !IsTemplate(); }
	virtual bool IsTickableWhenPaused() const override { return true; }

	// The list of controls, keyboard and controller side by side.
	void ToggleGuide();
	bool IsGuideOpen() const { return Guide.IsValid(); }
	// A button pressed in a menu; true if it has been dealt with.
	bool MenuButton(const FKey& Key);

private:
	bool InMenu() const;
	TSharedPtr<FAshPadInput> Input;
	TSharedPtr<SWidget> Overlay, Guide;
	TWeakPtr<SWidget> Top, LastFocus;
	int32 LastIndex = 0;
};
