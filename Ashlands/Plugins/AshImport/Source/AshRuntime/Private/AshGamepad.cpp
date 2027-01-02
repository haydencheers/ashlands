#include "AshGamepad.h"
#include "AshFilm.h"
#include "AshDialogue.h"
#include "AshCombat.h"
#include "AshHandy.h"
#include "AshInventory.h"
#include "AshKeyPage.h"
#include "AshWrite.h"
#include "AshBag.h"
#include "AshPages.h"
#include "AshWheel.h"
#include "AshLua.h"
#include "AshPick.h"
#include "AshHold.h"
#include "AshFade.h"
#include "AshCredits.h"
#include "AshMessages.h"
#include "AshOptions.h"
#include "AshSheetWindow.h"
#include "AshTone.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/InputDeviceSubsystem.h"
#include "ash/combat/Combat.h"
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
bool bKeyMenus = false;      // the arrow keys move the highlight
int32 PadMake = 0;           // of the controller in hand: 0 Xbox, 1 PlayStation, 2 Nintendo
int32 PadShakes = 0;
bool bPadSynthetic = false;  // keys this file sends must not count as the keyboard
FVector2D PadLeft = FVector2D::ZeroVector, PadRight = FVector2D::ZeroVector;
float PadLeftTrigger = 0.f, PadRightTrigger = 0.f;
struct FPadMenu
{
	TWeakPtr<SWidget> Widget;
	int32 Z = 0;
	FString Hint;
	int32 LastIndex = 0;  // the button the highlight was on, for when a box over it goes
};
TArray<FPadMenu> PadMenus;

void SendKey(const FKey& Key, const FModifierKeysState& Held = FModifierKeysState())
{
	TGuardValue<bool> Guard(bPadSynthetic, true);
	const FKeyEvent Event(Key, Held, 0, false, 0, 0);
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
FPadMenu* TopMenu(TArray<TSharedRef<SWidget>>& Out)
{
	PadMenus.RemoveAll([](const FPadMenu& M) { const TSharedPtr<SWidget> W = M.Widget.Pin(); return !W || !W->GetParentWidget(); });
	FPadMenu* Best = nullptr;
	for (FPadMenu& M : PadMenus)
	{
		const TSharedPtr<SWidget> W = M.Widget.Pin();
		TArray<TSharedRef<SWidget>> Found;
		if ((!Best || M.Z >= Best->Z) && W) Buttons(W.ToSharedRef(), Found);
		if (Found.Num()) { Best = &M; Out = MoveTemp(Found); }
	}
	// Some buttons are for the mouse only, their keys being named on them.
	Out.RemoveAll([](const TSharedRef<SWidget>& B) { return !B->SupportsKeyboardFocus(); });
	return Best;
}

void ScrollBoxes(const TSharedRef<SWidget>& W, TArray<TSharedRef<SScrollBox>>& Out)
{
	if (!W->GetVisibility().IsVisible()) return;
	if (W->GetType() == FName(TEXT("SScrollBox"))) { Out.Add(StaticCastSharedRef<SScrollBox>(W)); return; }
	FChildren* Children = W->GetChildren();
	for (int32 I = 0; I < Children->Num(); ++I) ScrollBoxes(Children->GetChildAt(I), Out);
}

// Words are being written: every key is a letter.
bool Typing()
{
	if (AshWrite::IsOpen()) return true;
	const TSharedPtr<SWidget> W = FSlateApplication::Get().GetUserFocusedWidget(0);
	return W && (W->GetType() == FName(TEXT("SEditableText")) || W->GetType() == FName(TEXT("SMultiLineEditableText")) || W->GetType() == FName(TEXT("SEditableTextBox")));
}

// The windows that go through their rows by themselves with the arrows.
bool OwnArrows(const TSharedPtr<SWidget>& W)
{
	if (!W) return true;
	static const FName Own[] = {TEXT("SAshPagesWindow"), TEXT("SAshBagWindow"), TEXT("SAshCountWindow"), TEXT("SAshMapWindow"), TEXT("SAshChargenWindow"), TEXT("SAshBookWindow")};
	for (const FName& N : Own) if (W->GetType() == N) return true;
	return false;
}

// What the right stick moves in the top menu: text first, since the highlight moves lists by itself; without text the
// list the highlight is in; else whatever is too long to be seen whole.
TArray<TSharedRef<SScrollBox>> Panes()
{
	TArray<TSharedRef<SWidget>> Found;
	const FPadMenu* Menu = TopMenu(Found);
	const TSharedPtr<SWidget> W = Menu ? Menu->Widget.Pin() : nullptr;
	TArray<TSharedRef<SScrollBox>> All, Text, Focused;
	if (!W) return All;
	ScrollBoxes(W.ToSharedRef(), All);
	All.RemoveAll([](const TSharedRef<SScrollBox>& B) { return B->GetScrollOffsetOfEnd() <= 0.f; });
	for (const TSharedRef<SScrollBox>& B : All)
	{
		TArray<TSharedRef<SWidget>> In;
		Buttons(B, In);
		if (In.IsEmpty()) Text.Add(B);
		else if (B->HasFocusedDescendants()) Focused.Add(B);
	}
	return Text.Num() ? Text : Focused.Num() ? Focused : All;
}

// The highlight around the focused button, and what the buttons do.
// The scroll box a widget is in, and whether it can be seen there.
TSharedPtr<SWidget> ScrollBoxAround(const TSharedPtr<SWidget>& W)
{
	for (TSharedPtr<SWidget> P = W ? W->GetParentWidget() : nullptr; P; P = P->GetParentWidget())
		if (P->GetType() == FName(TEXT("SScrollBox"))) return P;
	return nullptr;
}
bool InView(const TSharedPtr<SWidget>& W)
{
	const TSharedPtr<SWidget> Box = ScrollBoxAround(W);
	if (!Box) return true;
	const FGeometry& B = Box->GetCachedGeometry(), & G = W->GetCachedGeometry();
	const double Mid = G.GetAbsolutePosition().Y + G.GetAbsoluteSize().Y * 0.5, Top = B.GetAbsolutePosition().Y;
	return Mid >= Top && Mid <= Top + B.GetAbsoluteSize().Y;
}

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
		if ((!bPadActive && !bKeyMenus) || !InMenu || !InMenu()) return Layer;
		const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");
		const FVector2D Size(G.GetLocalSize());
		const TSharedPtr<SWidget> Focus = FSlateApplication::Get().GetUserFocusedWidget(0);
		if (IsButton(Focus) && InView(Focus))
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
		if (!bPadActive) return Layer;  // the hints name the controller's buttons
		const FPadMenu* Menu = nullptr;  // the one on top, buttons or not
		for (const FPadMenu& M : PadMenus)
			if (const TSharedPtr<SWidget> W = M.Widget.Pin(); W && W->GetParentWidget() && (!Menu || M.Z >= Menu->Z)) Menu = &M;
		const FString Hint = AshPad::Say(Menu && !Menu->Hint.IsEmpty() ? Menu->Hint : FString(TEXT("D-pad: move    A: select    B: back    Right stick: scroll")));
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

	// Whose make the controller in hand is, as far as the system says: through Windows' own way every one passes for an Xbox one.
	static void KnowPad()
	{
		const UInputDeviceSubsystem* Devices = UInputDeviceSubsystem::Get();
		if (!Devices) return;
		const FHardwareDeviceIdentifier Id = Devices->GetMostRecentlyUsedHardwareDevice(FPlatformUserId::CreateFromInternalId(0));
		const FString Name = Id.HardwareDeviceIdentifier.ToString() + Id.InputClassName.ToString();
		const auto Has = [&Name](const TCHAR* Of) { return Name.Contains(Of); };
		PadMake = Has(TEXT("DualS")) || Has(TEXT("PlayStation")) || Has(TEXT("PS4")) || Has(TEXT("PS5")) ? 1 : Has(TEXT("Switch")) || Has(TEXT("Nintendo")) || Has(TEXT("JoyCon")) ? 2 : 0;
	}

	virtual bool HandleKeyDownEvent(FSlateApplication&, const FKeyEvent& E) override
	{
		if (bPadSynthetic) return false;
		bPadActive = E.GetKey().IsGamepadKey();
		if (bPadActive) { bKeyMenus = false; KnowPad(); }
		if (AshFilm::Playing())
		{
			if (!E.IsRepeat() && !E.IsAltDown() && !E.GetKey().IsModifierKey()) AshFilm::Skip();
			return true;
		}
		if (AshFade::HoldsInput()) return true;
		if (AshPick::Key(E.GetKey(), true)) return true;
		if (Owner.IsValid() && AshWheel::KeyDown(Owner->GetGameInstance(), E.GetKey())) return true;
		if (bPadActive && AshKeyPage::TakePad(E.GetKey())) return true;
		if (!bPadActive && Owner.IsValid() && Owner->InMenu() && !Typing() && !AshKeyPage::Listening())
		{
			if (Owner->MenuArrow(E.GetKey())) return true;
			// The windows know the keys they were built with; the player may have others.
			const FKey To = AshOptions::WindowKey(E.GetKey());
			if (To != E.GetKey())
			{
				if (To.IsValid() && !(To == EKeys::Escape && Owner->MenuButton(To))) SendKey(To, E.GetModifierKeys());
				return true;
			}
		}
		if ((E.GetKey() == EKeys::PageUp || E.GetKey() == EKeys::PageDown) && Owner.IsValid() && Owner->InMenu())
		{
			AshPad::Scroll(E.GetKey() == EKeys::PageDown ? 350.f : -350.f);
			return true;
		}
		return Owner.IsValid() && !E.IsRepeat() && Owner->MenuButton(E.GetKey());
	}

	// A button that is let go has been pressed: heard at the end of the frame, unless what it did has a sound of its own.
	virtual bool HandleKeyUpEvent(FSlateApplication& App, const FKeyEvent& E) override
	{
		const FKey K = E.GetKey();
		AshPick::Key(K, false);
		if (!bPadSynthetic && Owner.IsValid() && AshWheel::KeyUp(Owner->GetGameInstance(), K)) return false;  // the game hears it too, or would think it held
		if ((K == EKeys::Gamepad_FaceButton_Bottom || K == EKeys::Enter || K == EKeys::SpaceBar) && Owner.IsValid() && Owner->InMenu() && IsButton(App.GetUserFocusedWidget(0))) AshTone::Click();
		return false;
	}
	virtual bool HandleMouseButtonUpEvent(FSlateApplication& App, const FPointerEvent& E) override
	{
		AshPick::Key(E.GetEffectingButton(), false);
		if (E.GetEffectingButton() != EKeys::LeftMouseButton || !Owner.IsValid() || !Owner->InMenu()) return false;
		const FWidgetPath Under = App.LocateWindowUnderMouse(E.GetScreenSpacePosition(), App.GetInteractiveTopLevelWindows(), false, E.GetUserIndex());
		for (int32 I = 0; I < Under.Widgets.Num(); ++I)
			if (const TSharedRef<SWidget> W = Under.Widgets[I].Widget; W->GetType() == FName(TEXT("SButton")) && W->IsEnabled()) AshTone::Click();
		return false;
	}

	virtual bool HandleAnalogInputEvent(FSlateApplication&, const FAnalogInputEvent& E) override
	{
		const FKey Key = E.GetKey();
		const float V = E.GetAnalogValue();
		if (FMath::Abs(V) > 0.4f) bPadActive = true;
		if (Key == EKeys::Gamepad_LeftX) PadLeft.X = V;
		else if (Key == EKeys::Gamepad_LeftY) PadLeft.Y = V;
		else if (Key == EKeys::Gamepad_RightX) PadRight.X = V;
		else if (Key == EKeys::Gamepad_RightY) PadRight.Y = V;
		else if (Key == EKeys::Gamepad_LeftTriggerAxis) PadLeftTrigger = V;
		else if (Key == EKeys::Gamepad_RightTriggerAxis) PadRightTrigger = V;
		return AshPick::IsOpen();  // the hands are at the lock: nobody walks or looks round
	}

	virtual bool HandleMouseMoveEvent(FSlateApplication&, const FPointerEvent& E) override
	{
		if (E.GetCursorDelta().SizeSquared() > 4.0) bPadActive = bKeyMenus = false;
		if (AshPick::IsOpen()) { AshPick::MouseMoved(float(E.GetCursorDelta().X)); return true; }
		if (AshWheel::InGame()) { AshWheel::MouseMoved(FVector2D(E.GetCursorDelta())); return true; }
		return false;
	}

	virtual bool HandleMouseButtonDownEvent(FSlateApplication&, const FPointerEvent& P) override
	{
		bPadActive = bKeyMenus = false;
		if (AshFilm::Playing()) { AshFilm::Skip(); return true; }
		if (AshPick::Key(P.GetEffectingButton(), true)) return true;
		return AshFade::HoldsInput();
	}
};

bool AshPad::Active() { return bPadActive; }
bool AshPad::ByKeys() { return bKeyMenus; }
int32 AshPad::Shakes() { return PadShakes; }

FString AshPad::Button(const FString& Xbox)
{
	const int32 Make = AshOptions::PadNames() >= 0 ? AshOptions::PadNames() : PadMake;
	if (Make <= 0) return Xbox;
	// The places are the same, the names are not: what is A here is the lowest of the four everywhere.
	static const TCHAR* const Names[][3] = {{TEXT("A"), TEXT("Cross"), TEXT("B")}, {TEXT("B"), TEXT("Circle"), TEXT("A")}, {TEXT("X"), TEXT("Square"), TEXT("Y")},
		{TEXT("Y"), TEXT("Triangle"), TEXT("X")}, {TEXT("LB"), TEXT("L1"), TEXT("L")}, {TEXT("RB"), TEXT("R1"), TEXT("R")}, {TEXT("LT"), TEXT("L2"), TEXT("ZL")},
		{TEXT("RT"), TEXT("R2"), TEXT("ZR")}, {TEXT("View"), TEXT("Create"), TEXT("Minus")}, {TEXT("Menu"), TEXT("Options"), TEXT("Plus")}};
	for (const auto& N : Names) if (Xbox == N[0]) return N[Make];
	return Xbox;
}

FString AshPad::Say(const FString& Line)
{
	FString Out;
	for (int32 I = 0; I < Line.Len();)
	{
		if (!FChar::IsAlnum(Line[I])) { Out.AppendChar(Line[I++]); continue; }
		int32 End = I;
		while (End < Line.Len() && FChar::IsAlnum(Line[End])) ++End;
		const FString Word = Line.Mid(I, End - I);
		const TCHAR Before = I > 0 ? Line[I - 1] : TEXT(' '), After = End < Line.Len() ? Line[End] : TEXT(' ');
		const bool bBrackets = Before == TEXT('(') && After == TEXT(')');
		// A single letter, View or Menu is a button only where it is told what it does.
		const bool bPair = Word == TEXT("LB") || Word == TEXT("RB") || Word == TEXT("LT") || Word == TEXT("RT");
		if (bPadActive) Out += bBrackets || bPair || After == TEXT(':') ? Button(Word) : Word;
		else Out += bBrackets && Word.Len() == 1 ? AshOptions::WindowKeyName(FKey(*Word)) : Word;
		I = End;
	}
	return Out;
}

void AshPad::Shake(float Strength, float Seconds)
{
	const float Much = FMath::Clamp(Strength, 0.f, 1.f) * AshOptions::Vibration();
	if (!bPadActive || Much <= 0.f) return;
	++PadShakes;
	for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
		if (UWorld* W = Ctx.World(); W && W->IsGameWorld())
			if (APlayerController* PC = W->GetFirstPlayerController()) { PC->PlayDynamicForceFeedback(Much, Seconds, true, true, true, true); return; }
}
void AshPad::Menu(const TSharedRef<SWidget>& Widget, int32 ZOrder, const FString& Hint) { PadMenus.Add({Widget, ZOrder, Hint}); }

void AshPad::Scroll(float Pixels)
{
	for (const TSharedRef<SScrollBox>& B : Panes()) B->SetScrollOffset(FMath::Clamp(B->GetScrollOffset() + Pixels, 0.f, B->GetScrollOffsetOfEnd()));
}

float AshPad::Scrolled()
{
	float Most = 0.f;
	for (const TSharedRef<SScrollBox>& B : Panes()) Most = FMath::Max(Most, B->GetScrollOffset());
	return Most;
}

void AshPad::Restore(UGameInstance* GI)
{
	APlayerController* PC = GI ? GI->GetFirstLocalPlayerController() : nullptr;
	if (!PC) return;
	TSharedPtr<SWidget> Best;
	int32 BestZ = MIN_int32;
	for (const FPadMenu& M : PadMenus)
		if (const TSharedPtr<SWidget> W = M.Widget.Pin(); W && W->GetParentWidget() && M.Z >= BestZ) { Best = W; BestZ = M.Z; }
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
	const float Dead = AshOptions::DeadZone();
	return Size <= Dead ? FVector2D::ZeroVector : V / Size * FMath::Min(1.f, (Size - Dead) / (0.95f - Dead));  // full a little before the edge
}

FVector2D AshPad::LeftStick() { return AshWheel::IsOpen() ? FVector2D::ZeroVector : DeadZone(float(PadLeft.X), float(PadLeft.Y)); }
FVector2D AshPad::RightStick() { return AshWheel::IsOpen() ? FVector2D::ZeroVector : PointingStick(); }
FVector2D AshPad::PointingStick() { return DeadZone(float(PadRight.X), float(PadRight.Y)); }
void AshPad::Send(const FKey& Key) { SendKey(Key); }
bool AshPad::TakesNumbers()
{
	TArray<TSharedRef<SWidget>> Found;
	const FPadMenu* Menu = TopMenu(Found);
	const TSharedPtr<SWidget> W = Menu ? Menu->Widget.Pin() : nullptr;
	return W && (W->GetType() == FName(TEXT("SAshBagWindow")) || (W->GetType() == FName(TEXT("SAshPagesWindow")) && StaticCastSharedPtr<SAshPagesWindow>(W)->TakesNumbers()));
}
bool AshPad::TriggerHeld() { return PadLeftTrigger > 0.5f; }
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

// The keyboard alone: the first arrow brings the highlight, on the row in hand or the first; from there on Slate moves it, and Enter presses.
bool UAshGamepadSubsystem::MenuArrow(const FKey& Key)
{
	const bool bBack = Key == EKeys::Up || Key == EKeys::Left;
	if (!bBack && Key != EKeys::Down && Key != EKeys::Right && Key != EKeys::Tab) return false;
	TArray<TSharedRef<SWidget>> Found;
	FPadMenu* Menu = TopMenu(Found);
	const TSharedPtr<SWidget> W = Menu ? Menu->Widget.Pin() : nullptr;
	if (Key == EKeys::Tab && W && (OwnArrows(W) || W->GetType() == FName(TEXT("SAshJournalWindow")))) return false;
	bKeyMenus = true;
	if (OwnArrows(W) || Found.IsEmpty()) return false;
	const TSharedPtr<SWidget> Focus = FSlateApplication::Get().GetUserFocusedWidget(0);
	if (Focus && Found.ContainsByPredicate([&](const TSharedRef<SWidget>& B) { return B == Focus; })) return false;
	FSlateApplication::Get().SetKeyboardFocus(Found[FMath::Clamp(Menu->LastIndex, 0, Found.Num() - 1)], EFocusCause::Navigation);
	return true;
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
		// Trade and the like open over the talk, and "how many?" over those: B leaves only the one on top.
		TArray<TSharedRef<SWidget>> Found;
		const FPadMenu* Menu = TopMenu(Found);
		const TSharedPtr<SWidget> OnTop = Menu ? Menu->Widget.Pin() : nullptr;
		if (UAshDialogueSubsystem* D = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>(); D && D->IsOpen() && !(Messages && Messages->IsMenuMode())
			&& (!OnTop || OnTop->GetType() == FName(TEXT("SAshDialogueWindow"))))
		{
			if (!D->MustChoose()) D->End();
			return true;
		}
		if (Key == EKeys::Escape) return false;  // the window hears it
		SendKey(EKeys::Escape);
		return true;
	}
	if (!Key.IsGamepadKey()) return false;
	if (Key == EKeys::Gamepad_FaceButton_Left) { SendKey(EKeys::E); return true; }
	if (Key == EKeys::Gamepad_FaceButton_Top) { SendKey(Things && Things->Bag().IsValid() && Things->Bag()->HasAnyUserFocusOrFocusedDescendants() && !Things->Bag()->HasContainer() ? EKeys::H : EKeys::R); return true; }
	if (Key == EKeys::Gamepad_LeftShoulder || Key == EKeys::Gamepad_RightShoulder)
	{
		if (const UAshDialogueSubsystem* D = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>(); D && D->IsJournalOpen()) SendKey(EKeys::Tab);
		// The magic menu, the character sheet and books turn their pages with these.
		TArray<TSharedRef<SWidget>> Found;
		const FPadMenu* Menu = TopMenu(Found);
		if (const TSharedPtr<SWidget> W = Menu ? Menu->Widget.Pin() : nullptr; W && (W->GetType() == FName(TEXT("SAshPagesWindow")) || W->GetType() == FName(TEXT("SAshBookWindow")) || W->GetType() == FName(TEXT("SAshChargenWindow")) || W->GetType() == FName(TEXT("SAshListWindow")))) SendKey(Key == EKeys::Gamepad_LeftShoulder ? EKeys::Q : EKeys::F);
		return true;
	}
	// The d-pad, left stick and A are Slate's own, once a button has the focus (Tick sees to that).
	return false;
}

void UAshGamepadSubsystem::Tick(float DeltaTime)
{
	AshTone::Tick(GetGameInstance());
	AshWheel::Tick(GetGameInstance(), DeltaTime);
	AshPick::Tick(DeltaTime);
	AshLua::Tick(GetGameInstance(), DeltaTime);
	AshHold::Tick(GetGameInstance(), DeltaTime);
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
	// A wound is felt in the hands: the more of one's health it takes, the more.
	if (UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>())
	{
		const ash::combat::Stats& S = Cb->PlayerStats();
		if (LastHealth - S.health >= 1.f && !InMenu()) AshPad::Shake(0.35f + 2.f * (LastHealth - S.health) / FMath::Max(1.f, S.maxHealth), 0.22f);
		LastHealth = S.health;
	}
	if ((!bPadActive && !bKeyMenus) || !InMenu() || AshFade::HoldsInput()) return;

	TArray<TSharedRef<SWidget>> Found;
	FPadMenu* Menu = TopMenu(Found);
	if (!Menu) return;
	int32& LastIndex = Menu->LastIndex;
	// The right stick reads back and forth (a conversation does its own, to know when to stop following the talk).
	const float Stick = float(AshPad::RightStick().Y);
	if (Stick != 0.f && Menu->Widget.Pin()->GetType() != FName(TEXT("SAshDialogueWindow")))
		AshPad::Scroll(-Stick * 700.f * DeltaTime);
	const TSharedPtr<SWidget> Focus = FSlateApplication::Get().GetUserFocusedWidget(0);
	if (!bPadActive && OwnArrows(Menu->Widget.Pin())) return;
	if (Found.IsEmpty())  // a page only to be read: its window hears the keys
	{
		const TSharedPtr<SWidget> W = Menu->Widget.Pin();
		if (W && !W->HasKeyboardFocus() && !W->HasFocusedDescendants()) FSlateApplication::Get().SetKeyboardFocus(W, EFocusCause::Navigation);
		return;
	}
	const int32 At = Focus ? Found.IndexOfByPredicate([&](const TSharedRef<SWidget>& B) { return B == Focus; }) : INDEX_NONE;
	if (At == INDEX_NONE)
	{
		FSlateApplication::Get().SetKeyboardFocus(Found[FMath::Clamp(LastIndex, 0, Found.Num() - 1)], EFocusCause::Navigation);
		return;
	}
	LastIndex = At;
	// Scrolled out of sight by the stick: the highlight goes to a row that can be seen, if any there can be picked.
	if (Stick != 0.f && Focus == LastFocus.Pin() && !InView(Focus))
	{
		for (int32 I = 0; I < Found.Num(); ++I)
			if (ScrollBoxAround(Found[I]) == ScrollBoxAround(Focus) && InView(Found[I]))
			{
				LastFocus = Found[I];
				LastIndex = I;
				FSlateApplication::Get().SetKeyboardFocus(Found[I], EFocusCause::Navigation);
				break;
			}
		return;
	}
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

void UAshGamepadSubsystem::ToggleSheet(const TArray<FString>& Left, const TArray<FString>& Right)
{
	if (!GEngine || !GEngine->GameViewport) return;
	if (Guide)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Guide.ToSharedRef());
		Guide.Reset();
		Said.Reset();
		if (InMenu()) AshPad::Restore(GetGameInstance());  // the keys go to whatever opened it
		return;
	}
	TSharedRef<SAshSheetWindow> W = SNew(SAshSheetWindow).Left(Left).Right(Right)
		.OnClose(FSimpleDelegate::CreateUObject(this, &UAshGamepadSubsystem::ToggleGuide));
	Guide = W;
	Said = FString::Join(Left, TEXT("\n")) + TEXT("\n") + FString::Join(Right, TEXT("\n"));
	GEngine->GameViewport->AddViewportWidgetContent(W, 95);
	AshPad::Menu(W, 95);
	if (GetGameInstance()->GetFirstLocalPlayerController()) FSlateApplication::Get().SetKeyboardFocus(W);
}

void UAshGamepadSubsystem::ToggleCredits() { ToggleSheet(AshCredits::Left(), AshCredits::Right()); }

void UAshGamepadSubsystem::ToggleGuide()
{
	if (Guide) { ToggleSheet({}, {}); return; }
	auto K = [](const TCHAR* Action) { return AshOptions::KeyName(Action); };  // as the player has set them
	auto B = [K](const TCHAR* Action) { FString S = K(Action); if (S.Len()) S[0] = FChar::ToUpper(S[0]); return S; };
	const TArray<FString> Pad = {TEXT("# Xbox controller"), TEXT("Left stick: move (push gently to walk)"), TEXT("Right stick: look"),
		B(TEXT("Pad use")) + TEXT(": talk, open, take"), B(TEXT("Pad character menu")) + TEXT(": character menu (inventory, magic, map, journal, rest)"), B(TEXT("Pad ready weapon")) + TEXT(": draw or put away your weapon or spell"),
		B(TEXT("Pad jump")) + TEXT(": jump; back or aside with a weapon out: dodge"), B(TEXT("Pad attack")) + TEXT(": attack (hold to wind up)"), B(TEXT("Pad block")) + TEXT(": block"), B(TEXT("Pad cast")) + TEXT(": cast the readied spell"), B(TEXT("Pad journal")) + TEXT(": journal"),
		B(TEXT("Pad always run")) + TEXT(": run or walk"), B(TEXT("Pad sneak")) + TEXT(": sneak"), B(TEXT("Pad quick wheel")) + TEXT(" held: quick wheel (right stick points, letting go uses); tapped: back to the last weapon or spell"), FString::Printf(TEXT("%s: rest or wait    %s: next weapon    %s: next spell"), *B(TEXT("Pad rest")), *K(TEXT("Pad next weapon")), *K(TEXT("Pad next spell"))), B(TEXT("Pad map and view")) + TEXT(": map (held: the view from behind)"), B(TEXT("Pad game menu")) + TEXT(": pause and save"),
		TEXT("LT held, d-pad right or left: next or previous weapon; down or up: spell"), TEXT("LT held, View: hide the display; Menu: take a picture; LB: quick save; left stick click: walk on"), TEXT("LT held, right stick click: call your mount"), B(TEXT("Pad use")) + TEXT(" held by your mount: its bags"),
		TEXT("# In menus"), TEXT("D-pad or left stick: move the highlight"), TEXT("A: select    B: back"), TEXT("X: drop in the inventory; take all from a container; take the book; barter in a talk"), TEXT("Y: favourite in the inventory; drop from a container"),
		TEXT("LB / RB: journal page, or kind of thing in the inventory"), TEXT("Inventory: RT compares, left stick click shows pictures, right stick click sorts"), TEXT("Right stick: scroll the text or list"), TEXT("Hold LT on a thing or a spell, point with the right stick and let go: a place on the quick wheel"), TEXT("Map: left stick moves, right stick turns, triggers zoom; in the surroundings Y writes a note, right stick up and down changes the storey")};
	const TArray<FString> Keys = {TEXT("# Keyboard and mouse"), FString::Printf(TEXT("%s, %s, %s, %s: move    %s: run"), *K(TEXT("Forward")), *K(TEXT("Left")), *K(TEXT("Back")), *K(TEXT("Right")), *K(TEXT("Run"))),
		TEXT("Mouse: look"), K(TEXT("Activate")) + TEXT(": talk, open, take"), FString::Printf(TEXT("%s or %s: inventory    %s: drop (with Shift: the stack)"), *K(TEXT("Inventory")), *K(TEXT("Inventory, second key")), *K(TEXT("In windows, drop or note"))),
		FString::Printf(TEXT("%s: magic    %s: map    %s: journal"), *K(TEXT("Magic")), *K(TEXT("Map")), *K(TEXT("Journal"))), FString::Printf(TEXT("%s: character    %s: rest"), *K(TEXT("Character")), *K(TEXT("Rest"))),
		K(TEXT("Ready weapon")) + TEXT(": draw or put away your weapon or spell"), FString::Printf(TEXT("%s: jump    %s: sneak"), *K(TEXT("Jump")), *K(TEXT("Sneak"))), K(TEXT("Attack")) + TEXT(": attack (hold to wind up)"),
		K(TEXT("Block")) + TEXT(": block"), K(TEXT("Cast")) + TEXT(": cast the readied spell"),
		FString::Printf(TEXT("%s: run or walk    %s: walk on by itself"), *K(TEXT("Always run")), *K(TEXT("Walk on by itself"))),
		FString::Printf(TEXT("%s to %s: quick keys (press over a row to set one)"), *K(TEXT("Quick key 1")), *K(TEXT("Quick key 9"))), K(TEXT("Quick wheel")) + TEXT(" held: quick wheel (the mouse points, letting go uses); tapped: back to the last weapon or spell"),
		FString::Printf(TEXT("%s, %s: next and previous weapon    %s, %s: spell"), *K(TEXT("Next weapon")), *K(TEXT("Previous weapon")), *K(TEXT("Next spell")), *K(TEXT("Previous spell"))),
		FString::Printf(TEXT("%s: call your mount    %s held by it: its bags"), *K(TEXT("Call your mount")), *K(TEXT("Activate"))),
		FString::Printf(TEXT("%s: hide the display    %s: take a picture"), *K(TEXT("Hide the display")), *K(TEXT("Take a picture"))),
		FString::Printf(TEXT("On the map, %s: surroundings or world    %s or double click: a note there"), *K(TEXT("In windows, near or far map")), *K(TEXT("In windows, drop or note"))),
		FString::Printf(TEXT("In the inventory, %s and %s: kind of thing    %s: compare    %s: pictures    %s: sort"), *K(TEXT("In windows, page back")), *K(TEXT("In windows, page on")), *K(TEXT("In windows, compare")), *K(TEXT("In windows, pictures")), *K(TEXT("In windows, sort"))),
		FString::Printf(TEXT("%s: quick save    %s: quick load"), *K(TEXT("Quick save")), *K(TEXT("Quick load"))), K(TEXT("Game menu")) + TEXT(": pause and save"),
		TEXT("In windows, the arrows move the highlight, Enter chooses, Escape goes back"), TEXT("Page Up and Page Down: scroll the text or list")};
	TArray<FString> Named;
	{
		TGuardValue<bool> AsPad(bPadActive, true);  // the left page is about the controller, whatever is in use
		for (const FString& L : Pad) Named.Add(L.StartsWith(TEXT("# Xbox")) && AshPad::Button(TEXT("A")) != TEXT("A") ? FString(TEXT("# Controller")) : AshPad::Say(L));
	}
	ToggleSheet(Named, Keys);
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
static FAutoConsoleCommandWithWorldAndArgs GAshPadHoldCmd(TEXT("Ash.PadHold"), TEXT("Ash.PadHold <key> [0|again]: press a key and keep it down; with 0 let it go, with again as a held one repeats (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		if (!A.Num() || !FSlateApplication::IsInitialized()) return;
		const bool bAgain = A.Num() > 1 && A[1] == TEXT("again");
		const FKeyEvent Event(FKey(*A[0]), FModifierKeysState(), 0, bAgain, 0, 0);
		// The game hears keys through its window, which has no focus without a screen.
		if (APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr; PC && !bAgain && !PC->ShouldShowMouseCursor() && !AshWheel::IsOpen())
		{
			const bool bUp = A.Num() > 1 && A[1] == TEXT("0");
			PC->InputKey(FInputKeyEventArgs::CreateSimulated(FKey(*A[0]), bUp ? IE_Released : IE_Pressed, bUp ? 0.f : 1.f));
		}
		if (A.Num() > 1 && A[1] == TEXT("0")) FSlateApplication::Get().ProcessKeyUpEvent(Event);
		else FSlateApplication::Get().ProcessKeyDownEvent(Event);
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
