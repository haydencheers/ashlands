#include "AshGamepad.h"
#include "AshDialogue.h"
#include "AshInventory.h"
#include "AshBag.h"
#include "AshMessages.h"
#include "AshSheetWindow.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "Fonts/FontMeasure.h"
#include "Rendering/SlateRenderer.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Layout/WidgetPath.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SLeafWidget.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshPad, Log, All);

namespace
{
bool bPadActive = false;
bool bPadSynthetic = false;  // keys this file sends must not count as the keyboard
FVector2D PadLeft = FVector2D::ZeroVector, PadRight = FVector2D::ZeroVector;
float PadLeftTrigger = 0.f, PadRightTrigger = 0.f;
TArray<TPair<TWeakPtr<SWidget>, int32>> PadMenus;

void SendKey(const FKey& Key)
{
	TGuardValue<bool> Guard(bPadSynthetic, true);
	const FKeyEvent Event(Key, FModifierKeysState(), 0, false, 0, 0);
	FSlateApplication::Get().ProcessKeyDownEvent(Event);
	FSlateApplication::Get().ProcessKeyUpEvent(Event);
}

bool IsButton(const TSharedPtr<SWidget>& W) { return W.IsValid() && W->GetType() == FName(TEXT("SButton")); }

void Buttons(const TSharedRef<SWidget>& W, TArray<TSharedRef<SWidget>>& Out)
{
	if (!W->GetVisibility().IsVisible() && W->GetVisibility() != EVisibility::SelfHitTestInvisible) return;
	if (W->GetType() == FName(TEXT("SButton")))
	{
		if (W->IsEnabled()) Out.Add(W);
		return;
	}
	FChildren* Children = W->GetChildren();
	for (int32 I = 0; I < Children->Num(); ++I) Buttons(Children->GetChildAt(I), Out);
}

// The highest menu with something to press.
TSharedPtr<SWidget> TopMenu(TArray<TSharedRef<SWidget>>& Out)
{
	PadMenus.RemoveAll([](const TPair<TWeakPtr<SWidget>, int32>& M) { const TSharedPtr<SWidget> W = M.Key.Pin(); return !W || !W->GetParentWidget(); });
	TSharedPtr<SWidget> Best;
	int32 BestZ = MIN_int32;
	for (const auto& [Weak, Z] : PadMenus)
	{
		const TSharedPtr<SWidget> W = Weak.Pin();
		TArray<TSharedRef<SWidget>> Found;
		if (Z >= BestZ && W) Buttons(W.ToSharedRef(), Found);
		if (Found.Num()) { Best = W; BestZ = Z; Out = MoveTemp(Found); }
	}
	return Best;
}

// The highlight around the focused button, and what the buttons do.
class SAshPadOverlay : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SAshPadOverlay) {}
		SLATE_ARGUMENT(TFunction<bool()>, InMenu)
	SLATE_END_ARGS()

	TFunction<bool()> InMenu;

	void Construct(const FArguments& A) { InMenu = A._InMenu; SetCanTick(false); }
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(1, 1); }
	virtual bool ComputeVolatility() const override { return true; }

	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle&, bool) const override
	{
		if (!bPadActive || !InMenu || !InMenu()) return Layer;
		const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");
		const FVector2D Size(G.GetLocalSize());
		const TSharedPtr<SWidget> Focus = FSlateApplication::Get().GetUserFocusedWidget(0);
		if (IsButton(Focus))
		{
			const FGeometry& B = Focus->GetPaintSpaceGeometry();
			const FVector2D Min(G.AbsoluteToLocal(B.GetAbsolutePosition())), Max(G.AbsoluteToLocal(B.GetAbsolutePosition() + B.GetAbsoluteSize()));
			auto Bar = [&](double X, double Y, double W, double H)
			{
				FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(FVector2f(float(W), float(H)), FSlateLayoutTransform(FVector2f(float(X), float(Y)))), White,
					ESlateDrawEffect::None, FLinearColor(1.f, 0.75f, 0.2f));
			};
			Bar(Min.X - 3, Min.Y - 3, Max.X - Min.X + 6, 3);
			Bar(Min.X - 3, Max.Y, Max.X - Min.X + 6, 3);
			Bar(Min.X - 3, Min.Y, 3, Max.Y - Min.Y);
			Bar(Max.X, Min.Y, 3, Max.Y - Min.Y);
		}
		const FString Hint = TEXT("D-pad: move    A: select    B: back    X: take / take all    Y: drop    LB/RB: journal page    Right stick: read / set quick key");
		const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Regular", 12);
		const double Width = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Hint, Font).X;
		FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(FVector2f(float(Width + 20), 24.f), FSlateLayoutTransform(FVector2f(float((Size.X - Width) / 2 - 10), float(Size.Y - 32)))),
			White, ESlateDrawEffect::None, FLinearColor(0.f, 0.f, 0.f, 0.75f));
		FSlateDrawElement::MakeText(Out, Layer + 1, G.ToPaintGeometry(FVector2f(float(Width), 20.f), FSlateLayoutTransform(FVector2f(float((Size.X - Width) / 2), float(Size.Y - 29)))),
			Hint, Font, ESlateDrawEffect::None, FLinearColor(0.93f, 0.86f, 0.68f));
		return Layer + 1;
	}
};
}  // namespace

class FAshPadInput : public IInputProcessor
{
public:
	TWeakObjectPtr<UAshGamepadSubsystem> Owner;

	virtual void Tick(const float, FSlateApplication&, TSharedRef<ICursor>) override {}

	virtual bool HandleKeyDownEvent(FSlateApplication&, const FKeyEvent& E) override
	{
		if (bPadSynthetic) return false;
		bPadActive = E.GetKey().IsGamepadKey();
		return Owner.IsValid() && !E.IsRepeat() && Owner->MenuButton(E.GetKey());
	}

	virtual bool HandleAnalogInputEvent(FSlateApplication&, const FAnalogInputEvent& E) override
	{
		const FKey Key = E.GetKey();
		const float V = E.GetAnalogValue();
		if (FMath::Abs(V) > 0.4f) bPadActive = true;
		const FVector2D Before = PadRight;
		if (Key == EKeys::Gamepad_LeftX) PadLeft.X = V;
		else if (Key == EKeys::Gamepad_LeftY) PadLeft.Y = V;
		else if (Key == EKeys::Gamepad_RightX) PadRight.X = V;
		else if (Key == EKeys::Gamepad_RightY) PadRight.Y = V;
		else if (Key == EKeys::Gamepad_LeftTriggerAxis) PadLeftTrigger = V;
		else if (Key == EKeys::Gamepad_RightTriggerAxis) PadRightTrigger = V;
		// A flick of the right stick over a row in a menu makes it a quick key.
		if (PadRight.Size() > 0.7f && Before.Size() <= 0.7f && Owner.IsValid())
			Owner->MenuButton(FMath::Abs(PadRight.X) > FMath::Abs(PadRight.Y) ? (PadRight.X > 0 ? EKeys::Gamepad_RightStick_Right : EKeys::Gamepad_RightStick_Left)
				: (PadRight.Y > 0 ? EKeys::Gamepad_RightStick_Up : EKeys::Gamepad_RightStick_Down));
		return false;
	}

	virtual bool HandleMouseMoveEvent(FSlateApplication&, const FPointerEvent& E) override
	{
		if (E.GetCursorDelta().SizeSquared() > 4.0) bPadActive = false;
		return false;
	}

	virtual bool HandleMouseButtonDownEvent(FSlateApplication&, const FPointerEvent&) override
	{
		bPadActive = false;
		return false;
	}
};

bool AshPad::Active() { return bPadActive; }
void AshPad::Menu(const TSharedRef<SWidget>& Widget, int32 ZOrder) { PadMenus.Emplace(Widget, ZOrder); }

void AshPad::Restore(UGameInstance* GI)
{
	APlayerController* PC = GI ? GI->GetFirstLocalPlayerController() : nullptr;
	if (!PC) return;
	TSharedPtr<SWidget> Best;
	int32 BestZ = MIN_int32;
	for (const auto& [Weak, Z] : PadMenus)
		if (const TSharedPtr<SWidget> W = Weak.Pin(); W && W->GetParentWidget() && Z >= BestZ) { Best = W; BestZ = Z; }
	PC->SetShowMouseCursor(Best.IsValid());
	if (!Best) { PC->SetInputMode(FInputModeGameOnly()); return; }
	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(Best);
	PC->SetInputMode(Mode);
	FSlateApplication::Get().SetKeyboardFocus(Best);
}

FVector2D AshPad::DeadZone(float X, float Y)
{
	const FVector2D V(X, Y);
	const float Size = float(V.Size());
	return Size < 0.2f ? FVector2D::ZeroVector : V / Size * FMath::Min(1.f, (Size - 0.2f) / 0.75f);
}

FVector2D AshPad::LeftStick() { return DeadZone(float(PadLeft.X), float(PadLeft.Y)); }
FVector2D AshPad::RightStick() { return DeadZone(float(PadRight.X), float(PadRight.Y)); }
float AshPad::Triggers() { return PadRightTrigger - PadLeftTrigger; }

UAshGamepadSubsystem* UAshGamepadSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UAshGamepadSubsystem>() : nullptr;
}

void UAshGamepadSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (!FSlateApplication::IsInitialized()) return;
	Input = MakeShared<FAshPadInput>();
	Input->Owner = this;
	FSlateApplication::Get().RegisterInputPreProcessor(Input);
}

void UAshGamepadSubsystem::Deinitialize()
{
	if (Input && FSlateApplication::IsInitialized()) FSlateApplication::Get().UnregisterInputPreProcessor(Input);
	Input.Reset();
	PadMenus.Reset();
	Super::Deinitialize();
}

bool UAshGamepadSubsystem::InMenu() const
{
	// Every menu shows the cursor; the game hides it.
	const APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController();
	return PC && PC->ShouldShowMouseCursor();
}

bool UAshGamepadSubsystem::MenuButton(const FKey& Key)
{
	if (!InMenu()) return false;
	UAshMessageSubsystem* Messages = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>();
	// The inventory has uses of its own for these.
	const UAshInventorySubsystem* Things = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	if (Things && Things->Bag().IsValid() && Things->Bag()->HasAnyUserFocusOrFocusedDescendants()
		&& (Key == EKeys::Gamepad_LeftShoulder || Key == EKeys::Gamepad_RightShoulder || (Key == EKeys::Gamepad_Special_Left && Things->BodyIsOpen()))) return false;
	if (Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right || Key == EKeys::Gamepad_Special_Right || Key == EKeys::Gamepad_Special_Left)
	{
		if (Guide) { ToggleGuide(); return true; }
		// A choice box with a way out (the pause menu, the load list), then a conversation, then whatever window is up.
		if (Messages && Messages->Cancel()) return true;
		if (Key == EKeys::Escape) return false;
		if (UAshDialogueSubsystem* D = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>(); D && D->IsOpen() && !(Messages && Messages->IsMenuMode()))
		{
			if (!D->MustChoose()) D->End();
			return true;
		}
		SendKey(EKeys::Escape);
		return true;
	}
	if (!Key.IsGamepadKey()) return false;
	if (Key == EKeys::Gamepad_FaceButton_Left) { SendKey(EKeys::E); return true; }
	if (Key == EKeys::Gamepad_FaceButton_Top) { SendKey(EKeys::R); return true; }
	if (Key == EKeys::Gamepad_LeftShoulder || Key == EKeys::Gamepad_RightShoulder)
	{
		if (const UAshDialogueSubsystem* D = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>(); D && D->IsJournalOpen()) SendKey(EKeys::Tab);
		return true;
	}
	if (Key == EKeys::Gamepad_RightStick_Up) { SendKey(EKeys::One); return true; }
	if (Key == EKeys::Gamepad_RightStick_Right) { SendKey(EKeys::Two); return true; }
	if (Key == EKeys::Gamepad_RightStick_Down) { SendKey(EKeys::Three); return true; }
	if (Key == EKeys::Gamepad_RightStick_Left) { SendKey(EKeys::Four); return true; }
	// The d-pad, left stick and A are Slate's own, once a button has the focus (Tick sees to that).
	return false;
}

void UAshGamepadSubsystem::Tick(float DeltaTime)
{
	if (!GEngine || !GEngine->GameViewport || !FSlateApplication::IsInitialized()) return;
	if (!Overlay)
	{
		Overlay = SNew(SAshPadOverlay).InMenu([Weak = TWeakObjectPtr<UAshGamepadSubsystem>(this)]() { return Weak.IsValid() && Weak->InMenu(); });
		Overlay->SetVisibility(EVisibility::HitTestInvisible);
		GEngine->GameViewport->AddViewportWidgetContent(Overlay.ToSharedRef(), 500);
	}
	APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController();
	if (!PC) return;
	PC->CurrentMouseCursor = bPadActive ? EMouseCursor::None : EMouseCursor::Default;
	if (!bPadActive || !InMenu()) return;

	TArray<TSharedRef<SWidget>> Found;
	const TSharedPtr<SWidget> Menu = TopMenu(Found);
	if (!Menu) return;
	if (Menu != Top.Pin()) { Top = Menu; LastIndex = 0; }
	const TSharedPtr<SWidget> Focus = FSlateApplication::Get().GetUserFocusedWidget(0);
	const int32 At = Focus ? Found.IndexOfByPredicate([&](const TSharedRef<SWidget>& B) { return B == Focus; }) : INDEX_NONE;
	if (At == INDEX_NONE)
	{
		FSlateApplication::Get().SetKeyboardFocus(Found[FMath::Clamp(LastIndex, 0, Found.Num() - 1)], EFocusCause::Navigation);
		return;
	}
	LastIndex = At;
	if (Focus == LastFocus.Pin()) return;
	LastFocus = Focus;
	// Keep the focused row in view.
	FWidgetPath Path;
	if (FSlateApplication::Get().FindPathToWidget(Focus.ToSharedRef(), Path))
		for (int32 I = Path.Widgets.Num() - 1; I >= 0; --I)
			if (Path.Widgets[I].Widget->GetType() == FName(TEXT("SScrollBox")))
			{
				StaticCastSharedRef<SScrollBox>(Path.Widgets[I].Widget)->ScrollDescendantIntoView(Focus, false);
				break;
			}
}

void UAshGamepadSubsystem::ToggleGuide()
{
	if (!GEngine || !GEngine->GameViewport) return;
	APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController();
	if (Guide)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Guide.ToSharedRef());
		Guide.Reset();
		return;  // whatever opened it keeps the cursor
	}
	const TArray<FString> Pad = {TEXT("# Xbox controller"), TEXT("Left stick: move (push gently to walk)"), TEXT("Right stick: look"),
		TEXT("A: talk, open, take"), TEXT("B: character menu (inventory, magic, map, journal, rest)"), TEXT("X: draw or put away your weapon or spell"),
		TEXT("Y: jump"), TEXT("RT: attack (hold to wind up)"), TEXT("LT: block"), TEXT("RB: cast the readied spell"), TEXT("LB: journal"),
		TEXT("Left stick click: run or walk"), TEXT("Right stick click: sneak"), TEXT("D-pad: quick keys 1 to 4"), TEXT("View: map"), TEXT("Menu: pause and save"),
		TEXT("# In menus"), TEXT("D-pad or left stick: move the highlight"), TEXT("A: select    B: back"), TEXT("X: take all, or take the book"), TEXT("Y: drop the highlighted item"),
		TEXT("LB / RB: journal page, or kind of thing in the inventory"), TEXT("Inventory: RT compares, left stick click shows pictures, right stick click sorts"), TEXT("Right stick flick on a row: quick key (up 1, right 2, down 3, left 4)"), TEXT("Map: left stick moves, right stick turns, triggers zoom")};
	const TArray<FString> Keys = {TEXT("# Keyboard and mouse"), TEXT("W A S D: move    Shift: run"), TEXT("Mouse: look"), TEXT("E: talk, open, take"),
		TEXT("I or Tab: inventory    R: drop (Shift+R: the stack)"), TEXT("M: magic    N: map    J: journal"), TEXT("C: character    T: rest"), TEXT("F: draw or put away your weapon or spell"),
		TEXT("Space: jump    Left Ctrl: sneak"), TEXT("Left mouse: attack (hold to wind up)"), TEXT("Right mouse: block"), TEXT("Q: cast the readied spell"),
		TEXT("1 to 9: quick keys (press over a row to set one)"), TEXT("In the inventory, Q and F: kind of thing    X: compare    G: pictures    V: sort"), TEXT("F5: quick save    F9: quick load"), TEXT("Escape: pause and save")};
	TSharedRef<SAshSheetWindow> W = SNew(SAshSheetWindow).Left(Pad).Right(Keys)
		.OnClose(FSimpleDelegate::CreateUObject(this, &UAshGamepadSubsystem::ToggleGuide));
	Guide = W;
	GEngine->GameViewport->AddViewportWidgetContent(W, 95);
	AshPad::Menu(W, 95);
	if (PC) FSlateApplication::Get().SetKeyboardFocus(W);
}

// Ash.Pad <key name>: press a controller (or any) key, as if from the device (tests). Ash.Controls: the list.
static FAutoConsoleCommand GAshPadCmd(TEXT("Ash.Pad"), TEXT("Ash.Pad <key>: press a key, e.g. Gamepad_DPad_Down"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A)
	{
		if (!A.Num() || !FSlateApplication::IsInitialized()) return;
		const FKeyEvent Event(FKey(*A[0]), FModifierKeysState(), 0, false, 0, 0);
		const bool bDown = FSlateApplication::Get().ProcessKeyDownEvent(Event);
		FSlateApplication::Get().ProcessKeyUpEvent(Event);
		const TSharedPtr<SWidget> Focus = FSlateApplication::Get().GetUserFocusedWidget(0);
		UE_LOG(LogAshPad, Display, TEXT("Pad %s (%s), focus %s"), *A[0], bDown ? TEXT("handled") : TEXT("unhandled"), Focus ? *Focus->GetTypeAsString() : TEXT("none"));
	}));
static FAutoConsoleCommandWithWorld GAshControlsCmd(TEXT("Ash.Controls"), TEXT("Ash.Controls: the list of controls"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W)
	{
		if (UAshGamepadSubsystem* G = UAshGamepadSubsystem::Get(W)) G->ToggleGuide();
	}));
static FAutoConsoleCommand GAshPadAxisCmd(TEXT("Ash.PadAxis"), TEXT("Ash.PadAxis <axis key> <value>: hold a stick or trigger (tests)"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A)
	{
		if (A.Num() < 2 || !FSlateApplication::IsInitialized()) return;
		const FAnalogInputEvent Event(FKey(*A[0]), FModifierKeysState(), 0, false, 0, 0, FCString::Atof(*A[1]));
		FSlateApplication::Get().ProcessAnalogInputEvent(Event);
		UE_LOG(LogAshPad, Display, TEXT("Axis %s = %s"), *A[0], *A[1]);
	}));
