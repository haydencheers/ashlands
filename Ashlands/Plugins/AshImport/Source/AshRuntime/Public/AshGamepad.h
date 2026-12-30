// Xbox-style controller support (remaster presentation, I). In the game the player pawn and the travel subsystem bind
// the buttons; in menus this subsystem moves the highlight between buttons (d-pad or left stick, A presses), turns
// B / X / bumpers into the keys the windows already understand, scrolls their text with the right stick, draws the
// highlight and the button hints, and remembers whether the player is on the pad or on keyboard and mouse.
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
// Hint: what its buttons do, along the bottom of the screen (empty: what holds everywhere).
ASHRUNTIME_API void Menu(const TSharedRef<SWidget>& Widget, int32 ZOrder, const FString& Hint = FString());
// Moves the text of the top menu, in pixels down: the panes with nothing to press, else the pane the highlight is in.
ASHRUNTIME_API void Scroll(float Pixels);
ASHRUNTIME_API float Scrolled();               // how far down that text is (tests)
// After a menu closes: the cursor and keys go to the top menu still up, or back to the game.
ASHRUNTIME_API void Restore(UGameInstance* GI);
ASHRUNTIME_API FVector2D LeftStick();          // in menus (the map): x right, y up, dead zone taken out
ASHRUNTIME_API FVector2D RightStick();
ASHRUNTIME_API FVector2D PointingStick();      // the right one, for the quick wheel, which has it to itself
ASHRUNTIME_API bool TakesNumbers();            // the window on top puts its row on a quick key
ASHRUNTIME_API void Send(const FKey& Key);     // to the window on top, as if pressed
ASHRUNTIME_API float Triggers();               // right minus left
ASHRUNTIME_API bool TriggerHeld();             // the left one
ASHRUNTIME_API FVector2D DeadZone(float X, float Y);
// The Xbox name of a button (A, LB, View, Menu ...) as it is called on the controller in hand, and the same for every button named in a
// line ("A: select    LB / RB: page", "Close  (B)"); from a keyboard, a key in brackets as the player has set it.
ASHRUNTIME_API FString Button(const FString& Xbox);
ASHRUNTIME_API FString Say(const FString& Line);
ASHRUNTIME_API void Shake(float Strength, float Seconds);  // the controller, if it is in use and the player wants it
ASHRUNTIME_API int32 Shakes();                 // how often (tests)
ASHRUNTIME_API bool ByKeys();                  // the arrows were used last in a menu: the highlight shows for the keyboard too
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
	void ToggleCredits();  // who and what made this, in the same window
	bool IsGuideOpen() const { return Guide.IsValid(); }
	const FString& GuideText() const { return Said; }  // tests
	// A button pressed in a menu; true if it has been dealt with.
	bool MenuButton(const FKey& Key);
	bool MenuArrow(const FKey& Key);  // the keyboard's
	bool InMenu() const;

private:
	TSharedPtr<FAshPadInput> Input;
	TSharedPtr<SWidget> Overlay, Guide;
	FString Said;
	void ToggleSheet(const TArray<FString>& Left, const TArray<FString>& Right);
	TWeakPtr<SWidget> LastFocus;
	float LastHealth = -1.f;  // to feel a wound
};
