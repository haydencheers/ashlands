// Script-facing messages (spec/script-runtime.md §5, UI family): MessageBox with and without buttons, and MenuMode.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "AshMessages.generated.h"

class SWidget;
class SVerticalBox;

UCLASS()
class ASHRUNTIME_API UAshMessageSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()
public:
	static UAshMessageSubsystem* Get(const UObject* WorldContext);

	// No buttons: shown for a few seconds, stacked, newest at the bottom. With buttons: modal, one at a time in
	// order, the cursor is shown and the game is in menu mode until a button is clicked.
	void Show(const FString& Text, const TArray<FString>& Buttons = {}, const FString& Asker = FString());
	// A box whose answer goes to OnAnswer (the game's own boxes: death, jail) instead of GetButtonPressed.
	// Picks the box's way out (Continue or Cancel), if it has one.
	bool Cancel();
	// Drops every box and toast: they belong to a game being left.
	void Clear();
	void ShowWithCallback(const FString& Text, const TArray<FString>& Buttons, TFunction<void(int32)> OnAnswer);
	// The button pressed in the box this script put up, once (then -1), as the script function GetButtonPressed. Not another's
	// answer: all 48 of the originals' scripts that read one ask the question themselves (D109).
	int32 TakeButtonPressed(const FString& Asker);
	bool IsMenuMode() const { return Modal.IsValid(); }
	const FString& Asked() const { return ModalText; }
	FString Told;  // the last that was shown without buttons (tests)
	const TArray<FString>& Offered() const { return ModalButtons; }  // what the open box says on its buttons
	// Answers the open box as if button Index were clicked (Ash.Button, tests).
	void Answer(int32 Index);

	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAshMessageSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickable() const override { return !IsTemplate(); }
	virtual ETickableTickType GetTickableTickType() const override { return IsTemplate() ? ETickableTickType::Never : ETickableTickType::Conditional; }

private:
	struct FPending { FString Text; TArray<FString> Buttons; TFunction<void(int32)> OnAnswer; FString Asker; };
	TFunction<void(int32)> ModalAnswer;
	int32 CancelButton = INDEX_NONE;
	struct FToast { FString Text; float Remaining; };
	void EnsureOverlay();
	void RebuildToasts();
	void OpenNextModal();

	TArray<FPending> Queue;
	TArray<FToast> Toasts;
	TSharedPtr<SWidget> Overlay;
	TSharedPtr<SVerticalBox> ToastBox;
	TSharedPtr<SWidget> Modal;
	TMap<FString, int32> Pressed;  // by who asked
	FString ModalAsker;
	TArray<FString> ModalButtons;
	FString ModalText;
	float ToastSeconds = 4.f;
};
